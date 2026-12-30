#include "veil.h"
#include "calibration.h"
#include "character.h"
#include "support.h"
#include "fauna.h"
#include "player.h"
#include "ordinary.h"
#include "people.h"

static float low(float a, float b) { return a < b ? a : b; }
static float high(float a, float b) { return a > b ? a : b; }
static float clamp(float a, float b, float c) { return low(high(a, b), c); }
static float width(Rect r) { return r.right - r.left; }
static float height(Rect r) { return r.bottom - r.top; }
static float cx(Rect r) { return (r.left + r.right) * .5f; }
static float cy(Rect r) { return (r.top + r.bottom) * .5f; }
static float absf(float f) { return f < 0.f ? -f : f; }

static float iou(Rect a, Rect b)
{
    float w = low(a.right, b.right) - high(a.left, b.left);
    float h = low(a.bottom, b.bottom) - high(a.top, b.top);
    if (w <= 0 || h <= 0) return 0;
    float inter = w * h;
    return inter / (width(a) * height(a) + width(b) * height(b) - inter);
}

View sv_view(int w, int h)
{
    if (w < 1 || h < 1) return (View){0, 0, 0, 0};
    float scale = low((float)SV_WIDTH / w, (float)SV_HEIGHT / h);
    int rw = (int)high(1, w * scale + .5f);
    int rh = (int)high(1, h * scale + .5f);
    return (View){(SV_WIDTH - rw) / 2, (SV_HEIGHT - rh) / 2, rw, rh};
}

void sv_reset(Veil *v)
{
    v->track_count = v->recent_count = 0;
    v->hold = v->broad = v->inset_hold = v->observed = 0;
    v->anchor = (View){0};
}

static int scene_changed(Veil *v);

void sv_prepare(Veil *v, View view, int elapsed_ms)
{
    v->hint_count = 0;
    v->second_view.w = 0;
    v->fresh = v->clustered = v->local = v->broad = v->focused = 0;
    v->portrait = v->graphic = v->monochrome = v->strict = 0;
    v->detail_rgba = 0;
    v->risk = v->score = v->strongest = v->rating = v->supported = 0;
    v->support = v->player = -100.f;
    v->media = v->detail = (View){0};
    if (scene_changed(v) || elapsed_ms > 500 || v->view.w != view.w || v->view.h != view.h) sv_reset(v);
    if (elapsed_ms > 180) v->track_count = v->recent_count = 0;
    v->view = view;
    for (int i = 0; i < SV_PIXELS; ++i) {
        v->image[i] = v->rgba[i * 4] * (1.f / 255.f);
        v->image[SV_PIXELS + i] = v->rgba[i * 4 + 1] * (1.f / 255.f);
        v->image[2 * SV_PIXELS + i] = v->rgba[i * 4 + 2] * (1.f / 255.f);
    }
}

static int covered(int id) { return id == 3 || id == 8 || id == 10 || id == 12; }

void sv_select(Veil *v, int enabled)
{
    if (v->blocked != ~enabled) sv_reset(v);
    v->blocked = ~enabled;
}

static int category(int id)
{
    const int flags[] = {0, 0, SV_CHEST, SV_CHEST | SV_CLOTHING, SV_TORSO, 0,
                         SV_NIPPLES, SV_MALE, SV_MALE | SV_CLOTHING, SV_FEMALE,
                         SV_FEMALE | SV_CLOTHING, SV_REAR, SV_REAR | SV_CLOTHING};
    return flags[id];
}

static int anchor_rect(View q, const float *p, Rect *out)
{
    float x = p[0], y = p[SV_ANCHORS], w = p[SV_ANCHORS * 2], h = p[SV_ANCHORS * 3];
    if (!(x >= q.x && y >= q.y && x < q.x + q.w && y < q.y + q.h &&
          w > 1 && h > 1 && w <= SV_WIDTH * 2 && h <= SV_HEIGHT * 2)) return 0;
    *out = (Rect){high(q.x, x - w * .5f), high(q.y, y - h * .5f),
                  low(q.x + q.w, x + w * .5f), low(q.y + q.h, y + h * .5f)};
    return 1;
}

// Keep a bounded, score-ordered shortlist. The model emits 5,040 anchors.
static int shortlist(Veil *v, Detection *top, float threshold, int strict)
{
    const int labels[] = {2, 6, 7, 9, 11, 3, 10, 8, 12, 4};
    const View q = v->view;
    int n = 0;
    for (int a = 0; a < SV_ANCHORS; a++) {
        const float *p = v->predictions + a;
        int label = -1;
        float score = 0;
        for (int j = 0; j < 10; j++) {
            int k = labels[j];
            if ((v->blocked & category(k)) || (!strict && (k == 8 || k == 12))) continue;
            float s = p[(4 + k) * SV_ANCHORS];
            float required = covered(k) ? high(threshold, strict ? .55f : .65f) : threshold;
            if (v->track_count && (k == 2 || k == 6 || k == 9)) required *= .5f;
            // Hands and folds in clothing often produce weak detections in these classes.
            if (!strict && k == 11) required = high(threshold, low(.5f, threshold * 1.8f));
            if (!strict && k == 7) required = high(threshold, low(.42f, threshold * 1.5f));
            if (s >= required && s > score && s <= 1.f) { score = s; label = k; }
        }
        if (label < 0) continue;
        Rect r;
        if (!anchor_rect(q, p, &r)) continue;
        // A lower threshold may continue a tracked region, but never start one.
        if (score < threshold) {
            int match = 0;
            for (int j = 0; j < v->track_count; ++j) {
                Track old = v->tracks[j];
                if (old.label == label && iou(old.detection, r) > .3f) { match = 1; break; }
            }
            if (!match) continue;
        }
        // Exposed regions always have priority over clothing.
        float rank = score + !covered(label);
        int i = n;
        while (i > 0 && top[i-1].score < rank) {
            if (i < 192) top[i] = top[i-1];
            --i;
        }
        if (i < 192) {
            top[i] = (Detection){r, rank, label, -1, 0};
            if (n < 192) ++n;
        }
    }
    return n;
}

// Look for a run of mostly dark or light scan lines, such as a video player's gutters.
static int border(const Veil *v, int origin, int end, int dir, int start, int stop, int vertical)
{
    int run = 0;
    for (int i = origin; i != end; i += dir) {
        int dark = 0, light = 0;
        for (int j = start; j < stop; ++j) {
            const unsigned char *p = v->rgba + 4 * (vertical ? j * SV_WIDTH + i : i * SV_WIDTH + j);
            dark += p[0] < 53 && p[1] < 53 && p[2] < 53;
            light += p[0] > 225 && p[1] > 225 && p[2] > 225;
        }
        int limit = (stop - start) * 74;
        run = dark * 100 > limit || light * 100 > limit ? run + 1 : 0;
        if (run == 4) return i - 3 * dir + (dir < 0);
    }
    return end + (dir < 0);
}

// A square around a small landscape photo often contains more browser UI
// than image. Require a solid gutter on all four sides before tightening it.
static int gutter(const Veil *v, int origin, int end, int dir, int start, int stop, int vertical)
{
    int run = 0;
    for (int i = origin; i != end; i += dir) {
        int lo = 255, hi = 0;
        for (int j = start; j < stop; ++j) {
            const unsigned char *p = v->rgba + 4*(vertical ? j*SV_WIDTH + i : i*SV_WIDTH + j);
            int y = (p[0] + 2*p[1] + p[2]) >> 2;
            if (y < lo) lo = y;
            if (y > hi) hi = y;
            if (hi-lo > 8) break;
        }
        run = hi-lo <= 8 ? run+1 : 0;
        if (run == 3) return i - 2*dir + (dir < 0);
    }
    return -1;
}

static Crop context(const Veil *v, Rect r)
{
    View q = v->view;
    int x = (int)cx(r), y = (int)cy(r);
    float span = high(width(r), height(r));
    int side = (int)low(low(q.w, q.h), high(132.f, 3.2f * span + .5f));
    Crop square = {(int)clamp(x - side / 2, q.x, q.x + q.w - side),
                   (int)clamp(y - side / 2, q.y, q.y + q.h - side), side, side, 0, 0, 0};
    int band = (int)clamp(span * .65f + .5f, 16, 54);
    if (x < q.x || x >= q.x+q.w || y < q.y || y >= q.y+q.h) return square;
    int top = (int)high(q.y, y - band), bottom = (int)low(q.y + q.h, y + band);
    if (q.w >= 96 && q.h >= 64 && side > 0) {
        int a = (int)high(top, y-24), btm = (int)low(bottom, y+24);
        int l = gutter(v, x, q.x-1, -1, a, btm, 1);
        int rgt = gutter(v, x, q.x+q.w, 1, a, btm, 1);
        int w = rgt-l;
        if (l >= 0 && w >= 64 && w >= width(r)*.65f && w <= 2*side) {
            int t = gutter(v, y, q.y-1, -1, l+w/8, rgt-w/8, 0);
            int b = gutter(v, y, q.y+q.h, 1, l+w/8, rgt-w/8, 0);
            int h = b-t;
            if (t >= 0 && h >= 36 && h >= height(r)*.6f && w > h && w <= 3*h)
                return (Crop){l, t, w, h};
        }
    }
    int left = border(v, x, q.x - 1, -1, top, bottom, 1);
    int right = border(v, x, q.x + q.w, 1, top, bottom, 1);
    if (right - left < high(36, width(r) * .7f)) return square;
    if (q.w > q.h && (left == q.x || right == q.x + q.w)) return square;
    if (q.w <= q.h && right - left < .8f * q.w) {
        left = q.x;
        right = q.x + q.w;
    }
    int w = right - left;
    int a = left + w / 12, b = right - w / 12;
    top = border(v, y, q.y - 1, -1, a, b, 0);
    bottom = border(v, y, q.y + q.h, 1, a, b, 0);
    int h = bottom - top;
    if (h < high(32, height(r) * .75f) || h < .78f * w || h > 2.65f * w) return square;
    int inset = w / 15;
    return (Crop){left + inset, top, w - 2 * inset, h, 0, 0, 0};
}

static int assign_crop(Veil *v, Rect r)
{
    Crop c = context(v, r);
    for (int i = 0; i < v->crop_count; i++) {
        Crop prev = v->crops[i];
        if (absf(c.x - prev.x) < .18f * c.w && absf(c.y - prev.y) < .18f * c.h &&
            absf(c.w - prev.w) < .25f * c.w && absf(c.h - prev.h) < .25f * c.h) return i;
    }
    if (v->crop_count == SV_MAX_CROPS) return -1;
    v->crops[v->crop_count] = c;
    return v->crop_count++;
}

int sv_decode(Veil *v, float threshold, int strict)
{
    Detection top[192];
    int n = shortlist(v, top, threshold, strict);
    v->count = v->crop_count = v->overflow = 0;
    for (int a = 0; a < n; a++) {
        Detection d = top[a];
        d.score -= !covered(d.label);
        int duplicate = 0;
        for (int i = 0; i < v->count; i++) {
            if (iou(d.rect, v->found[i].rect) > .42f) { duplicate = 1; break; }
        }
        if (duplicate) continue;
        if (v->count == SV_MAX_BOXES) {
            if (!covered(d.label) || strict) v->overflow = 1;
            break;
        }
        // In normal mode clothing is gated by a nearby region already checked on the GPU.
        if (strict || !covered(d.label)) d.crop = assign_crop(v, d.rect);
        v->found[v->count++] = d;
    }
    // Reserve all slots for normal detections first. A weak proposal cannot cause overflow.
    for (int j = 0; j < v->hint_count && v->count < SV_MAX_BOXES; j++) {
        int label = v->hints[j].label;
        if (v->blocked & (SV_SECOND | category(label))) continue;
        const float *p = v->predictions + v->hints[j].anchor;
        Rect r;
        if (!anchor_rect(v->view, p, &r)) continue;
        int duplicate = 0;
        for (int i = 0; i < v->count; i++)
            if (iou(r, v->found[i].rect) > .42f) duplicate = 1;
        if (duplicate) continue;
        int crop = assign_crop(v, r);
        if (crop < 0) continue;
        v->found[v->count++] = (Detection){r, p[(4+label)*SV_ANCHORS], label, crop, 1};
    }
    return v->crop_count;
}

static void resize_patch(Veil *v, Crop c, int side, int raw)
{
    const float means[] = {.485f, .456f, .406f}, scales[] = {.229f, .224f, .225f};
    // The text surface already contains a larger copy of this frame without
    // letterboxing. Keep the mask itself in the coordinates of the detector.
    const unsigned char *detail = v->focused && v->monochrome ? v->detail_rgba : 0;
    if (detail) {
        View q = v->view;
        int right = ((c.x+c.w-q.x)*SV_DOC_W + q.w/2)/q.w;
        int bottom = ((c.y+c.h-q.y)*SV_DOC_H + q.h/2)/q.h;
        c.x = ((c.x-q.x)*SV_DOC_W + q.w/2)/q.w;
        c.y = ((c.y-q.y)*SV_DOC_H + q.h/2)/q.h;
        c.w = right-c.x;
        c.h = bottom-c.y;
        detail += 4*(c.y*SV_DOC_W+c.x);
    }
    for (int y = 0; y < side; y++) {
        float fy = clamp((y + .5f) * c.h / side - .5f, 0, c.h - 1);
        int y0 = (int)fy, y1 = y0 + (y0 + 1 < c.h);
        float ty = fy - y0;
        for (int x = 0; x < side; x++) {
            float fx = clamp((x + .5f) * c.w / side - .5f, 0, c.w - 1);
            int x0 = (int)fx, x1 = x0 + (x0 + 1 < c.w);
            float tx = fx - x0;
            for (int k = 0; k < 3; k++) {
                float pixel;
                if (detail) {
                    const unsigned char *a = detail + 4*y0*SV_DOC_W + k;
                    const unsigned char *b = detail + 4*y1*SV_DOC_W + k;
                    float up = a[4*x0] + tx * (a[4*x1] - a[4*x0]);
                    float down = b[4*x0] + tx * (b[4*x1] - b[4*x0]);
                    pixel = (up + ty * (down - up)) * (1.f/255.f);
                } else {
                    const float *p = v->image + k * SV_PIXELS + c.y * SV_WIDTH + c.x;
                    const float *a = p + y0 * SV_WIDTH, *b = p + y1 * SV_WIDTH;
                    float up = a[x0] + tx * (a[x1] - a[x0]);
                    float down = b[x0] + tx * (b[x1] - b[x0]);
                    pixel = up + ty * (down - up);
                }
                v->patch[k * side * side + y * side + x] =
                    raw ? pixel * 255.f : (side == SV_SIDE ? (pixel - means[k]) / scales[k] : 2.f * pixel - 1.f);
            }
        }
    }
}

void sv_crop(Veil *v, int index)
{
    resize_patch(v, v->crops[index], SV_SIDE, 0);
}

static void classify(const Veil *v, Crop *c)
{
    float food = sv_food[SV_CLASSES], garment = sv_garment[SV_CLASSES], people = sv_people[SV_CLASSES];
    for (int i = 0; i < SV_CLASSES; i++) {
        food += sv_food[i]*v->logits[i];
        garment += sv_garment[i]*v->logits[i];
        people += sv_people[i]*v->logits[i];
    }
    c->food = food*sv_food_scale;
    c->garment = garment*sv_garment_scale;
    c->people = people*sv_people_scale;
    float logits[3] = {0};
    for (int j = 0; j < 3; j++) {
        float s = sv_head[j][SV_CLASSES];
        for (int i = 0; i < SV_CLASSES; i++) s += sv_head[j][i] * v->logits[i];
        logits[j] = s * sv_unit;
    }
    float character = sv_character[SV_CLASSES];
    for (int i = 0; i < SV_CLASSES; i++) character += sv_character[i] * v->logits[i];
    c->art = high(logits[1] - high(logits[0], logits[2]), character * sv_character_unit);
    c->pig = logits[2] - high(logits[0], logits[1]);

    // MobileNet's ImageNet classes 341..343 are hog, boar and warthog.
    float hog = high(v->logits[341], high(v->logits[342], v->logits[343]));
    float object = -1000.f, pet = -1000.f;
    for (int k = 398; k < SV_CLASSES; k++) object = high(object, v->logits[k]);
    float produce = -1000.f;
    for (int k = 924; k <= 969; k++) produce = high(produce, v->logits[k]);
    c->produce = produce > 5.f && produce >= object-1.f;
    // ImageNet classes 0 through 397 cover animals.
    float species = -1000.f;
    for (int k = 0; k < 398; k++) species = high(species, v->logits[k]);
    c->species_margin = species > 5.f ? species-object : -1000.f;
    for (int k = 151; k <= 285; k++) pet = high(pet, v->logits[k]);
    // At low resolution several breeds can score just below the surrounding UI.
    int breeds = 0;
    for (int k = 151; k <= 285; k++)
        breeds += v->logits[k] > object - 1.5f;
    c->possible_pet = pet > 6.f && pet > object - 1.f && breeds >= 3 && c->art < -4.f;
    const int garments[] = {400, 411, 465, 474, 568, 578, 601, 608, 610, 614, 617,
                            652, 655, 658, 689, 697, 735, 834, 841, 869, 887};
    float fabric = -1000.f;
    for (unsigned k = 0; k < sizeof(garments) / sizeof(*garments); k++)
        fabric = high(fabric, v->logits[garments[k]]);
    c->clothing = low(fabric - 5.f, fabric - object + 1.8f);
    c->animal = high(low(hog - 3.6f, hog - object + 1.7f),
                     low(pet - 5.5f, pet - object + .5f));
    if (c->h > c->w) {
        float both = low(low(hog - 3.9f, pet - 4.4f), hog - object + 3.6f);
        c->animal = high(c->animal, both);
    }
}

// This decision belongs to a single candidate. A pet in the room must
// never disable the scene check or a separate region on the same frame.
static int wildlife(const Veil *v, const Crop *c)
{
    if (c->art >= 1.f) return 0;
    float score = sv_fauna[SV_CLASSES];
    for (int i = 0; i < SV_CLASSES; i++) score += sv_fauna[i] * v->logits[i];
    score *= sv_fauna_unit;
    if (score > 0.f) return 1;
    if (score <= sv_fauna_confirm) return 0;
    return c->species_margin > 4.f;
}

void sv_classify(Veil *v, int index)
{
    Crop *c = &v->crops[index];
    classify(v, c);
    c->wildlife = wildlife(v, c);
    float score = sv_support[SV_CLASSES];
    for (int i = 0; i < SV_CLASSES; i++) score += sv_support[i] * v->logits[i];
    c->support = score * sv_support_unit;
}

static int is_animal(Crop c, float confidence)
{
    // Require stronger evidence before suppressing a high-confidence exposure.
    float margin = confidence >= .7f ? 2.5f : (confidence < .55f ? .85f : 1.2f);
    return c.pig > margin || (c.art < 1.f && c.animal > (confidence >= .7f ? 1.f : 0.f));
}

int sv_rating_input(Veil *v, int index, int strict)
{
    Crop c = v->crops[index];
    if (strict || is_animal(c, 1.f)) return 0;
    if (c.art < -4.f && !(c.support < -2.f && c.garment > .30f)) return 0;
    for (int i = 0; i < v->count; i++) {
        Detection d = v->found[i];
        if (d.crop == index && !covered(d.label) && d.score < .7f) {
            resize_patch(v, v->crops[index], SV_RATING_SIDE, 0);
            return 1;
        }
    }
    return 0;
}

static int probabilities(const float *p)
{
    float sum = p[0] + p[1] + p[2];
    return sum > .99f && sum < 1.01f && p[0] >= 0 && p[0] <= 1 &&
           p[1] >= 0 && p[1] <= 1 && p[2] >= 0 && p[2] <= 1;
}

static int truncated(Crop c, Detection d)
{
    return c.w < width(d.rect) || c.h < height(d.rect);
}

static int ordinary_candidate(Crop c, Detection d)
{
    if (d.score < .7f && (c.rated_safe || c.wildlife)) return 0;
    if (c.art >= -.5f || d.tentative || covered(d.label) || d.label == 4) return 0;
    if (truncated(c, d))
        return d.score < .55f && c.low_rating && c.people > .35f && c.garment > .30f &&
               c.support < -3.f && c.art < -2.f;
    if (!(c.people > .10f || (c.people > -.12f && c.support < -1.5f))) return 0;
    if (d.label == 2 || d.label == 11) return d.score < .78f;
    if (d.label == 6) return d.score < .60f;
    return d.score < .50f;
}

int sv_people_input(Veil *v, int index, int strict)
{
    if (strict) return 0;
    Crop c = v->crops[index];
    for (int i = 0; i < v->count; i++) {
        Detection d = v->found[i];
        if (d.crop == index && ordinary_candidate(c, d)) {
            // Dark clothes can resemble player borders. A crop smaller than the
            // proposal needs a second view containing all of it and its surroundings.
            if (truncated(c, d)) {
                if (v->count != 1) return 0;
                View q = v->view;
                int side = (int)high(SV_SIDE, 2 * high(width(d.rect), height(d.rect)));
                c.w = (int)low(q.w, side);
                c.h = (int)low(q.h, side);
                c.x = (int)clamp(cx(d.rect) - c.w/2, q.x, q.x+q.w-c.w);
                c.y = (int)clamp(cy(d.rect) - c.h/2, q.y, q.y+q.h-c.h);
            }
            resize_patch(v, c, SV_SIDE, 1);
            return 1;
        }
    }
    return 0;
}

void sv_people_check(Veil *v, int index)
{
    if (!probabilities(v->logits)) {
        v->overflow = 1;
        return;
    }
    v->crops[index].checked = 1;
    v->crops[index].local_risk = 1.f - v->logits[2];
}

static int ordinary_region(const Veil *v, Crop c, Detection d)
{
    // A crop can be shared by several candidates. Recheck the label and
    // confidence for each one, even if a weaker candidate requested the pass.
    if (!c.checked || !ordinary_candidate(c, d)) return 0;
    if (truncated(c, d)) return v->count == 1 && c.local_risk < .25f;
    if (d.label == 7 || d.label == 9) return c.people > .1f && c.local_risk < .15f && c.support < -2.f;
    if (d.label == 2) {
        // A confirmed nipple inside the proposed chest needs the full surrounding mask.
        for (int i = 0; i < v->count; i++) {
            Detection other = v->found[i];
            if (other.label == 6 && other.score >= .60f &&
                cx(other.rect) >= d.rect.left && cx(other.rect) <= d.rect.right &&
                cy(other.rect) >= d.rect.top && cy(other.rect) <= d.rect.bottom) return 0;
        }
    }
    int clothing = c.people > .35f && c.support < -3.f && c.garment > .30f && c.art < -2.f;
    if (d.score >= .7f) return clothing && c.clothing > 0 && c.local_risk < .45f;
    if (clothing && d.label != 6) return c.local_risk < .65f;
    if (c.people > .18f && c.support < -2.f) return c.local_risk < .40f;
    if (c.people > 0 && c.garment > .50f && c.support < -3.f && c.art < -2.f)
        return c.local_risk < .25f;
    return c.local_risk < .15f;
}

void sv_rate(Veil *v, int index)
{
    // A very low R18 score may veto weak detections. It never creates a new mask.
    if (!probabilities(v->logits)) {
        v->overflow = 1;
        return;
    }
    v->crops[index].rated_safe = v->logits[2] < .04f;
    v->crops[index].low_rating = v->logits[2] < .10f;
}

static int dark_line(const Veil *v, View q, int row, int i)
{
    int bright = 0;
    for (int j = 0; j < 48; j++) {
        int x = q.x + (row ? (2 * j + 1) * q.w / 96 : i);
        int y = q.y + (row ? i : (2 * j + 1) * q.h / 96);
        const unsigned char *p = v->rgba + 4 * (y * SV_WIDTH + x);
        if (p[0] > 34 || p[1] > 34 || p[2] > 34) {
            if (++bright > 1) return 0;
        }
    }
    return 1;
}

// Symmetrical black bars from a player can distort the illustration rating.
// The scene classifier never changes the coordinates of local detections.
static int bars(const Veil *v, View q, int row)
{
    const int size = row ? q.h : q.w;
    for (int i = 0; i < size * 2 / 5; i++)
        if (!dark_line(v, q, row, i) || !dark_line(v, q, row, size - i - 1))
            return i < 4 ? 0 : i;
    return 0;
}

static Crop whole(View q)
{
    return (Crop){q.x, q.y, q.w, q.h};
}

static int cover_scene(Veil *v)
{
    v->masks[0] = (Rect){0, 0, 1, 1};
    return SV_COVER;
}

void sv_scene_input(Veil *v)
{
    View q = v->view;
    int h = bars(v, q, 1), w = bars(v, q, 0);
    v->scene_view = (View){q.x + w, q.y + h, q.w - 2 * w, q.h - 2 * h};
    if (sv_pages_enabled(v)) sv_layout(v);
    resize_patch(v, whole(v->scene_view), SV_SIDE, 1);
}

int sv_detail_input(Veil *v, int index)
{
    if (!sv_pages_enabled(v) || !v->media.w || index < 0 || index > (v->portrait || v->monochrome ? 2 : 1)) return 0;
    View q = index == 0 ? v->media : v->detail;
    if (v->monochrome && index > 0) {
        q = v->media;
        // A small panel often shares its edge rows with a window title.
        // Keep the full height on wide crops to avoid stretching the image
        // further, and on larger panels to include stacked illustrations.
        int dx = index == 1 ? q.w/8 : q.w/6;
        int dy = 0;
        if (q.w <= 2*q.h) {
            if (index == 1) dy = q.h/7;
            else if (q.w < SV_SIDE) dy = q.h/12;
        }
        q = (View){q.x+dx, q.y+dy, q.w-2*dx, q.h-2*dy};
    } else if (index == 2) {
        q.y = v->media.y;
    }
    if (!q.w || !q.h) return 0;
    v->scene_view = q;
    v->focused = 1;
    resize_patch(v, whole(q), SV_SIDE, 1);
    return 1;
}

// The scene model cannot identify which body part or type of injury it saw.
// Never let an unlocalized prediction override a disabled category.
int sv_scene_enabled(const Veil *v)
{
    return !(v->blocked & (SV_ADULT | SV_EXPOSED)) ||
           !(v->blocked & (SV_VIOLENCE | SV_BLOOD));
}

int sv_scene_needed(Veil *v, int masks)
{
    v->local = masks;
    if (masks) v->first = v->masks[0];
    return !masks ? sv_scene_enabled(v) : !(v->blocked & (SV_ADULT | SV_EXPOSED));
}

int sv_scene_check(Veil *v)
{
    // SwiftFormer output order is graphic violence, sexual content, safe.
    if (!probabilities(v->logits)) return cover_scene(v);
    v->graphic = !v->focused && !v->local && !(v->blocked & (SV_VIOLENCE | SV_BLOOD)) &&
                 v->logits[0] >= .92f;
    v->score = (v->blocked & (SV_ADULT | SV_EXPOSED)) ? 0.f : v->logits[1];
    v->risk = high(v->risk, v->score);
    if (!v->graphic && !(v->monochrome && v->focused) && v->score < .90f &&
        (!sv_pages_enabled(v) || v->score < (v->portrait && v->focused ? .08f : .18f))) return SV_CLEAR;
    resize_patch(v, whole(v->scene_view), SV_SIDE, 0);
    return SV_CONTEXT;
}

int sv_scene_confirm(Veil *v)
{
    Crop c = whole(v->scene_view);
    classify(v, &c);
    if (is_animal(c, .6f) || c.possible_pet || wildlife(v, &c)) return SV_CLEAR;
    if (v->graphic) return cover_scene(v);
    float garment_margin = (v->monochrome && v->focused && c.art < -3.f &&
                            v->score < .20f) ? -.5f : 0;
    if (!v->fresh && v->score < .95f && (c.art < -2.f || v->score < .45f) &&
        ((c.food > .60f && c.produce) || (c.garment > .60f && c.clothing > garment_margin)))
        return SV_CLEAR;
    // Let the separate detail pass check a small player before a weak
    // whole-screen prediction masks the desktop.
    if (!v->fresh && !v->monochrome && !v->portrait && v->score < .60f &&
        ((c.garment > .55f && c.clothing > 0) ||
         (!v->focused && v->media.w && c.garment > .28f))) return SV_CLEAR;
    v->supported = high(v->supported, v->score);
    if (v->monochrome && v->focused) {
        if (v->score >= .80f) return cover_scene(v);
        // A rating for a grayscale crop is weak evidence on its own when a
        // species is among the top predictions. Keep independent body masks.
        if (c.species_margin > -1.5f) return SV_CLEAR;
        resize_patch(v, c, SV_RATING_SIDE, 0);
        return SV_RATING;
    }
    if (v->monochrome && !v->fresh && v->score < .45f) return SV_CLEAR;
    if (sv_pages_enabled(v)) {
        float score = sv_player[SV_CLASSES];
        for (int i = 0; i < SV_CLASSES; i++) score += sv_player[i] * v->logits[i];
        v->support = score * sv_player_unit;
        v->player = high(v->player, v->support);
        // Strong independent evidence from a small player must survive
        // clothing and ordinary objects in the surrounding page.
        if (!v->strict && !v->fresh && !v->monochrome && c.art < -.5f && v->support < 4.f &&
            ((c.people > .25f && v->score < .88f) ||
             (c.people > .05f && (c.garment > .40f || v->focused) && v->score < .70f)))
            return SV_CLEAR;
        if (v->focused && !v->fresh && c.art < -3.f && c.clothing > 0 &&
            c.garment > .40f && v->score < .95f && v->support < 1.f) return SV_CLEAR;
        // A learned context can confirm an embedded player only with a
        // separate visual signal. Never let a layout authorize a mask.
        float margin = v->portrait && !v->fresh ? 3.5f : 1.8f;
        if (v->focused && v->support > margin && v->score >= .34f) return cover_scene(v);
        if (v->support > .4f && v->score >= .58f && v->fresh) return cover_scene(v);
        if (v->support < -1.f && c.clothing > 0 && !v->fresh && v->score < .94f) return SV_CLEAR;
    }
    if (c.art < -3.f) {
        int supported = v->score >= .9f;
        if (sv_pages_enabled(v)) {
            supported |= v->score >= .72f && v->strongest >= .32f;
            supported |= v->score >= .55f && v->clustered;
            supported |= v->score >= .83f && v->focused && c.clothing <= 0 && v->support > 0;
        }
        if (supported) return cover_scene(v);
        if (!(v->portrait && v->focused) && (v->score < .45f || c.art < -6.f)) return SV_CLEAR;
    }
    resize_patch(v, c, SV_RATING_SIDE, 0);
    return SV_RATING;
}

int sv_scene_rate(Veil *v)
{
    if (!probabilities(v->logits)) return cover_scene(v);
    v->rating = high(v->rating, v->logits[2]);
    if (v->monochrome && v->focused) return v->logits[2] >= .94f ? cover_scene(v) : SV_CLEAR;
    if (sv_pages_enabled(v) && v->score < .9f && v->support <= 0 && !v->fresh) return SV_CLEAR;
    float threshold = v->score >= .90f || !sv_pages_enabled(v) ? .4f : .90f;
    return v->logits[2] < threshold ? SV_CLEAR : cover_scene(v);
}

enum { SHIRT = 1, ANIMAL = 2 };

static Rect crop_rect(Crop c)
{
    return (Rect){c.x, c.y, c.x + c.w, c.y + c.h};
}

static unsigned char brightness(const Veil *v, Rect r, int i)
{
    int x = (int)(r.left + (i % 6 + .5f) * width(r) / 6);
    int y = (int)(r.top + (i / 6 + .5f) * height(r) / 6);
    const unsigned char *p = v->rgba + 4 * (y * SV_WIDTH + x);
    return (unsigned char)((p[0] + p[1] * 2 + p[2]) >> 2);
}

static int similar(const Veil *v, const Evidence *e, Rect r, int tolerance)
{
    int diff = 0;
    for (int i = 0; i < 36; i++) {
        int delta = brightness(v, r, i) - e->brightness[i];
        diff += delta < 0 ? -delta : delta;
    }
    return diff <= 36 * tolerance;
}

static void mark_previews(Veil *v)
{
    for (int i = 0; i < v->crop_count; i++) {
        Crop *c = &v->crops[i];
        if (c->animal > 0 || c->animal < -3.2f || c->art >= -4 || c->h < c->w * 1.3f) continue;
        View preview = {c->x, c->y, c->w, c->h};
        for (int j = 0; j < v->crop_count && !c->mirrored; j++) {
            Crop s = v->crops[j];
            if (s.art < 1.f && (s.animal > .8f || s.pig > 2.5f))
                c->mirrored = sv_preview_matches(v, (View){s.x, s.y, s.w, s.h}, preview);
        }
        for (int j = 0; j < v->recent_count && !c->mirrored; j++) {
            const Evidence *e = &v->recent[j];
            if (e->kind != ANIMAL || e->remaining < 80 || !similar(v, e, e->rect, 25)) continue;
            Rect r = e->rect;
            View source = {(int)r.left, (int)r.top, (int)width(r), (int)height(r)};
            c->mirrored = sv_preview_matches(v, source, preview);
        }
    }
}

static int excluded(const Veil *v, Detection d, int strict)
{
    if (d.crop < 0) return 0;
    Crop c = v->crops[d.crop];
    if (d.tentative && (!(c.support > 0) || c.clothing > 0 || c.possible_pet || c.mirrored)) return 1;
    if (is_animal(c, d.score) || (d.score < .7f && c.wildlife)) return 1;
    if (strict || covered(d.label)) return 0;
    if (ordinary_region(v, c, d)) return 1;
    // Require agreement between the learned score and the local ImageNet
    // class. Never veto a second region or a strong detection this way.
    if (d.score < .8f && c.support < 0 && v->count == 1) {
        if (c.food > .75f && c.produce && c.support < -2.f) return 1;
        if (c.garment > .60f && c.clothing > 0 && (d.label == 11 || d.score < .55f)) return 1;
    }
    if (d.score >= .7f) return 0;
    if (d.score < .4f && c.food > .85f && c.support < -2.f) return 1;
    if (d.score < .40f && c.support < -2.f && c.clothing > 1.f) return 1;
    if (d.score < .4f && c.art < -2.f && c.species_margin > 3.f) return 1;
    if (c.rated_safe || ((c.mirrored || c.possible_pet) && d.score < .65f)) return 1;
    for (int j = 0; j < v->recent_count; j++) {
        const Evidence *e = &v->recent[j];
        if (e->kind == ANIMAL && c.animal > -1.6f && iou(e->rect, crop_rect(c)) > .7f &&
            similar(v, e, crop_rect(c), 18)) return 1;
        if (e->kind == SHIRT && c.clothing > 0 && d.score < .5f && (d.label == 2 || d.label == 6)) {
            // Compare against a moving torso, not against its old screen position.
            for (int k = 0; k < v->count; k++) {
                Detection torso = v->found[k];
                if (torso.label != 2 || torso.score >= .5f) continue;
                Rect r = torso.rect;
                if (cx(d.rect) < r.left || cx(d.rect) > r.right ||
                    cy(d.rect) < r.top || cy(d.rect) > r.bottom) continue;
                if (iou(e->rect, r) > .2f && similar(v, e, r, 20)) return 1;
            }
        }
    }
    return 0;
}

static void remember(Veil *v, int kind, Rect r, int ms)
{
    int index = v->recent_count;
    for (int i = 0; i < v->recent_count; i++) {
        if (v->recent[i].kind == kind && iou(v->recent[i].rect, r) > .45f) {
            index = i;
            break;
        }
    }
    if (index >= SV_MAX_BOXES) return;
    if (index == v->recent_count) v->recent_count++;
    Evidence *e = &v->recent[index];
    e->rect = r;
    e->kind = kind;
    e->remaining = ms;
    for (int i = 0; i < 36; i++) e->brightness[i] = brightness(v, r, i);
}

static int allow_mask(Veil *v, Detection d, int strict)
{
    if (excluded(v, d, strict)) return 0;
    if (strict || !covered(d.label)) return 1;
    // A clothed torso alone is not evidence. Require a nearby exposed region.
    Rect a = d.rect;
    for (int i = 0; i < v->count; i++) {
        Detection b = v->found[i];
        if (covered(b.label) || excluded(v, b, strict)) continue;
        if (absf(cx(a) - cx(b.rect)) < high(width(a), width(b.rect)) * 1.3f &&
            absf(cy(a) - cy(b.rect)) < high(height(a), height(b.rect)) * 4.f) return 1;
    }
    return 0;
}

static Rect normalized(Rect a, View q, float pad)
{
    float dx = high(4.f, width(a) * pad), dy = high(4.f, height(a) * pad);
    return (Rect){clamp((a.left - q.x - dx) / q.w, 0, 1),
                  clamp((a.top - q.y - dy) / q.h, 0, 1),
                  clamp((a.right - q.x + dx) / q.w, 0, 1),
                  clamp((a.bottom - q.y + dy) / q.h, 0, 1)};
}

static int scene_changed(Veil *v)
{
    int diff = 0;
    for (int y = 0; y < 24; y++) {
        for (int x = 0; x < 40; x++) {
            int k = y * 40 + x;
            int p = 4 * ((y * 16 + 8) * SV_WIDTH + x * 16 + 8);
            int luma = (v->rgba[p] + v->rgba[p+1] * 2 + v->rgba[p+2]) >> 2;
            int delta = luma - v->previous[k];
            diff += delta < 0 ? -delta : delta;
            v->previous[k] = (unsigned char)luma;
        }
    }
    v->motion = diff / (24.f * 40.f);
    return diff > 24 * 40 * 17;
}

void sv_blood_crop(Veil *v, int i)
{
    v->stain_context = context(v, v->stains[i]);
    resize_patch(v, v->stain_context, SV_SIDE, 0);
}

int sv_blood_finish(Veil *v, int masks, int i)
{
    if (v->blocked & SV_BLOOD) return masks;
    Crop c = v->stain_context;
    classify(v, &c);
    if (is_animal(c, .6f) || c.possible_pet || wildlife(v, &c)) return masks;
    if (c.produce && c.food > .70f && c.garment < .25f && c.art < 0) return masks;
    if (c.garment > .35f && c.clothing > 1.5f && c.art < 0 && c.w > c.h) return masks;
    if (masks >= SV_MAX_BOXES) return cover_scene(v);
    v->masks[masks++] = normalized(v->stains[i], v->view, .08f);
    return masks;
}

static Track track(const Veil *v, Detection d, Rect r, int elapsed_ms)
{
    Track out = {r, d.rect, d.label, 125};
    float best = .12f;
    for (int i = 0; i < v->track_count; i++) {
        const Track *old = &v->tracks[i];
        float overlap = iou(old->rect, r);
        if (d.label != old->label || overlap <= best) continue;
        best = overlap;
        float dt = high(12.f, elapsed_ms + (125 - old->remaining));
        float dx = (cx(d.rect)-cx(old->detection)) / v->view.w;
        float dy = (cy(d.rect)-cy(old->detection)) / v->view.h;
        out.vx = dx/dt;
        out.vy = dy/dt;
    }
    return out;
}

static Rect project(Track t)
{
    // Keep the last known region and extend only along measured motion.
    // Project from the last observation, never from an already expanded mask.
    float age = 125.f-t.remaining;
    float dx = clamp(t.vx*age, -width(t.rect), width(t.rect));
    float dy = clamp(t.vy*age, -height(t.rect), height(t.rect));
    return (Rect){clamp(t.rect.left+low(dx,0),0,1), clamp(t.rect.top+low(dy,0),0,1),
                  clamp(t.rect.right+high(dx,0),0,1), clamp(t.rect.bottom+high(dy,0),0,1)};
}

int sv_finish(Veil *v, float padding, int elapsed_ms, int strict)
{
    v->strict = strict;
    v->fresh = v->clustered = 0;
    v->strongest = 0;
    if (v->overflow) {
        sv_reset(v);
        v->masks[0] = (Rect){0, 0, 1, 1};
        return 1;
    }
    int kept = 0;
    for (int i = 0; i < v->recent_count; i++) {
        Evidence *e = &v->recent[i];
        e->remaining -= elapsed_ms > 0 ? elapsed_ms : 1;
        if (e->remaining > 0) v->recent[kept++] = *e;
    }
    v->recent_count = kept;
    if (!strict) mark_previews(v);
    int n = 0;
    Track next[SV_MAX_BOXES];
    for (int i = 0; i < v->count; i++) {
        Detection d = v->found[i];
        if (!allow_mask(v, d, strict)) continue;
        Rect r = normalized(d.rect, v->view, padding);
        if (!covered(d.label) && d.label != 4) {
            if (v->fresh && (absf(cx(next[0].rect) - cx(r)) > .14f ||
                             absf(cy(next[0].rect) - cy(r)) > .20f)) v->clustered = 1;
            v->strongest = high(v->strongest, d.score);
            ++v->fresh;
        }
        next[n++] = track(v, d, r, elapsed_ms);
    }

    // Only bridge brief misses. A repeated mask must never renew its own TTL.
    int fresh = n;
    for (int i = 0; i < v->track_count && n < SV_MAX_BOXES; i++) {
        Track old = v->tracks[i];
        old.remaining -= elapsed_ms > 0 ? elapsed_ms : 1;
        if (old.remaining <= 0) continue;
        int replace = 0;
        for (int j = 0; j < fresh; j++)
            if (iou(old.rect, next[j].rect) > .3f) replace = 1;
        for (int j = 0; j < v->count; j++) {
            Detection d = v->found[j];
            if (d.crop >= 0 && is_animal(v->crops[d.crop], d.score) &&
                iou(old.rect, normalized(d.rect, v->view, padding)) > .1f) replace = 1;
        }
        if (!replace) next[n++] = old;
    }
    for (int i = 0; i < n; i++) {
        v->tracks[i] = next[i];
        v->masks[i] = project(next[i]);
    }
    v->track_count = n;
    // Only direct evidence renews a veto, never a match to previous evidence.
    for (int i = 0; i < v->count; i++) {
        Detection d = v->found[i];
        if (d.label == 3 && !strict) remember(v, SHIRT, d.rect, 100);
        if (d.crop >= 0 && is_animal(v->crops[d.crop], d.score))
            remember(v, ANIMAL, crop_rect(v->crops[d.crop]), 250);
    }
    return n;
}
