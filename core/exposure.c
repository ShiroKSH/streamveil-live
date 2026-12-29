#include "veil.h"
#include "exposure.h"

static float low(float a, float b) { return a < b ? a : b; }
static float high(float a, float b) { return a > b ? a : b; }
static float dist(float a, float b) { return a < b ? b - a : a - b; }

void sv_second_input(Veil *v)
{
    const int padding = (SV_HOT_N - SV_PIXELS) / 2;
    for (int c = 0; c < 3; c++) {
        float *plane = v->second + c * SV_HOT_N;
        for (int i = 0; i < padding; i++) plane[i] = plane[SV_HOT_N - 1 - i] = 114.f / 255.f;
        for (int i = 0; i < SV_PIXELS; i++) plane[padding + i] = v->image[c * SV_PIXELS + i];
    }
}

static float agreement(const float *a, const float *b)
{
    float w = a[2 * SV_ANCHORS], h = a[3 * SV_ANCHORS];
    float u = b[2 * SV_HOT_ANCHORS], v = b[3 * SV_HOT_ANCHORS];
    float dx = dist(a[0], b[0]);
    float dy = dist(a[SV_ANCHORS], b[SV_HOT_ANCHORS] - (SV_HOT_SIDE - SV_HEIGHT) * .5f);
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
                float shared = agreement(v->predictions + j, v->auxiliary + i);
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
