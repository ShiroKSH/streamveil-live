#include "veil.h"
#include "exposure.h"

static float low(float a, float b) { return a < b ? a : b; }
static float high(float a, float b) { return a > b ? a : b; }
static float dist(float a, float b) { return a < b ? b - a : a - b; }

// A small player on a flat light/dark page wastes most of the square detector
// input on margins. Keep the primary detector and all output coordinates intact.
static int inset(Veil *v)
{
    View q = v->view;
    if (q.w < 96 || q.h < 96) return 0;
    const unsigned char *bg = v->rgba + (q.y * SV_WIDTH + q.x) * 4;
    if ((bg[0] > 54 && bg[0] < 208) || dist(bg[0], bg[1]) > 14 || dist(bg[0], bg[2]) > 14)
        return 0;
    int l = SV_WIDTH, t = SV_HEIGHT, r = 0, b = 0;
    for (int y = q.y; y < q.y + q.h; y += 4) {
        for (int x = q.x; x < q.x + q.w; x += 4) {
            const unsigned char *p = v->rgba + (y * SV_WIDTH + x) * 4;
            if (dist(p[0], bg[0]) <= 10 && dist(p[1], bg[1]) <= 10 && dist(p[2], bg[2]) <= 10) continue;
            if (x < l) l = x;
            if (x > r) r = x;
            if (y < t) t = y;
            if (y > b) b = y;
        }
        if (b - t > q.h * .87f || r - l > SV_WIDTH * .85f) return 0;
    }
    if (r-l < 64 || b-t < 64) return 0;
    l = (int)high(q.x, l-6);
    t = (int)high(q.y, t-6);
    r = (int)low(q.x+q.w, r+10);
    b = (int)low(q.y+q.h, b+10);
    int side = (int)high(240, high(r-l, b-t));
    View roi = {(l+r-side)/2, (t+b-side)/2, side, side};
    v->second_view = roi;
    float step = (float)side / SV_HOT_SIDE;
    int first = (int)((l - roi.x) / step + .5f), last = (int)((r - roi.x) / step + .5f);
    int x0[SV_HOT_SIDE], x1[SV_HOT_SIDE];
    float mix[SV_HOT_SIDE];
    for (int x = first; x < last; ++x) {
        float u = low(r-1, high(l, roi.x + (x+.5f)*step - .5f));
        x0[x] = (int)u;
        x1[x] = x0[x] + (x0[x]+1 < r);
        mix[x] = u - x0[x];
    }
    for (int i = 0; i < SV_HOT_N * 3; ++i) v->second[i] = 114.f/255.f;
    for (int y = 0; y < SV_HOT_SIDE; ++y) {
        float a = roi.y + (y+.5f)*step;
        if (a < t || a >= b) continue;
        a = low(b-1, high(t, a-.5f));
        int top = (int)a, bottom = top + (top+1 < b);
        float fy = a - top;
        for (int c = 0; c < 3; ++c) {
            const float *up = v->image + c*SV_PIXELS + top*SV_WIDTH;
            const float *down = v->image + c*SV_PIXELS + bottom*SV_WIDTH;
            float *out = v->second + c*SV_HOT_N + y*SV_HOT_SIDE;
            for (int x = first; x < last; ++x) {
                float p = up[x0[x]] + mix[x]*(up[x1[x]] - up[x0[x]]);
                float s = down[x0[x]] + mix[x]*(down[x1[x]] - down[x0[x]]);
                out[x] = p + fy*(s-p);
            }
        }
    }
    return 1;
}

void sv_second_input(Veil *v)
{
    v->second_view.w = 0;
    if (inset(v)) return;
    const int padding = (SV_HOT_N - SV_PIXELS) / 2;
    for (int c = 0; c < 3; c++) {
        float *plane = v->second + c * SV_HOT_N;
        for (int i = 0; i < padding; i++) plane[i] = plane[SV_HOT_N - 1 - i] = 114.f / 255.f;
        for (int i = 0; i < SV_PIXELS; i++) plane[padding + i] = v->image[c * SV_PIXELS + i];
    }
}

static float agreement(const float *a, const float *b, View q)
{
    float w = a[2 * SV_ANCHORS], h = a[3 * SV_ANCHORS];
    float scale = (float)q.w / SV_HOT_SIDE;
    float u = b[2 * SV_HOT_ANCHORS] * scale, v = b[3 * SV_HOT_ANCHORS] * scale;
    float dx = dist(a[0], b[0]*scale + q.x);
    float dy = dist(a[SV_ANCHORS], b[SV_HOT_ANCHORS]*scale + q.y);
    float x = low(low(w, u), (w + u) * .5f - dx);
    float y = low(low(h, v), (h + v) * .5f - dy);
    if (x <= 0 || y <= 0) return 0;
    return x * y / high(1.f, w * h + u * v - x * y);
}

static float evidence(const Veil *v, const float *a, int clothing, float p, float q, float overlap)
{
    float person = 0, fabric = 0;
    for (int j = 0; j < SV_ANCHORS; j++) {
        const float *b = v->predictions + j;
        if (dist(a[0], b[0]) > .6f * high(1, b[2 * SV_ANCHORS]) ||
            dist(a[SV_ANCHORS], b[SV_ANCHORS]) > .6f * high(1, b[3 * SV_ANCHORS])) continue;
        person = high(person, b[4 * SV_ANCHORS]);
        fabric = high(fabric, b[(4 + clothing) * SV_ANCHORS]);
    }
    const float features[] = {p, q, overlap, low(p, q), q * overlap, person, -fabric, 1};
    float logit = 0;
    for (int j = 0; j < 8; j++) logit += features[j] * sv_exposure[j];
    return logit;
}

void sv_fuse(Veil *v, float threshold)
{
    v->hint_count = 0;
    if (v->blocked & SV_SECOND) return;
    View field = v->second_view;
    if (!field.w) field = (View){0, (SV_HEIGHT - SV_HOT_SIDE)/2, SV_HOT_SIDE, SV_HOT_SIDE};
    const int labels[][3] = {{2, 7, SV_CHEST}, {7, 11, SV_MALE}, {9, 3, SV_FEMALE},
                             {11, 5, SV_REAR}, {11, 12, SV_REAR}};
    for (int k = 0; k < 5; k++) {
        if (v->blocked & labels[k][2]) continue;
        int label = labels[k][0];
        float *p = v->predictions + (label + 4) * SV_ANCHORS;
        const float *q = v->auxiliary + (labels[k][1] + 4) * SV_HOT_ANCHORS;
        int candidates[96], count = 0;
        for (int j = 0; j < SV_HOT_ANCHORS && count < 96; j++)
            if (q[j] >= .10f && q[j] <= 1.f) candidates[count++] = j;
        if (!count) continue;
        int index = -1;
        float best = 0, confidence = 0, overlap = 0;
        for (int j = 0; j < SV_ANCHORS; j++) {
            if (p[j] < .03f || p[j] > 1.f) continue;
            for (int t = 0; t < count; t++) {
                int i = candidates[t];
                float shared = agreement(v->predictions + j, v->auxiliary + i, field);
                float support = shared * p[j] * q[i];
                if (shared >= .25f && support > best) {
                    index = j;
                    best = support;
                    confidence = q[i];
                    overlap = shared;
                }
            }
        }
        // The second detector never invents coordinates. Boost only the strongest
        // spatially corroborated proposal and keep the normal context veto.
        if (index < 0 || p[index] >= high(threshold, .55f)) continue;
        float base = p[index];
        float score = evidence(v, v->predictions + index, label + 1, base, confidence, overlap);
        if (score >= .2f && base >= .10f && base < .67f)
            p[index] = low(.67f, base + (1.f - base) * (.11f + .16f * confidence));
        // Keep a weak pair separate from confirmed detections until its crop is classified.
        if (p[index] < threshold && base + .23f + .14f * confidence >= threshold &&
            overlap >= .30f && score >= -1.5f) {
            v->hints[v->hint_count].anchor = index;
            v->hints[v->hint_count++].label = label;
        }
    }
}
