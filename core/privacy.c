#include "privacy.h"
#include "alphabet.h"

static int min_i(int a, int b) { return a < b ? a : b; }
static int max_i(int a, int b) { return a > b ? a : b; }
static float unit(float a) { return a < 0 ? 0 : (a > 1 ? 1 : a); }

void sv_private_reset(Privacy *p)
{
    for (unsigned i = 0; i < sizeof(*p); i++) ((unsigned char *)p)[i] = 0;
}

void sv_lock(Locks *locks, Rect r)
{
    if (r.right <= r.left || r.bottom <= r.top) return;
    if (locks->count == SV_SECRETS) {
        locks->boxes[0] = (Rect){0, 0, 1, 1};
        return;
    }
    locks->boxes[locks->count++] = (Rect){unit(r.left), unit(r.top), unit(r.right), unit(r.bottom)};
}

void sv_private_input(Privacy *p)
{
    for (int i = 0; i < SV_DOC_N; i++) {
        const unsigned char *src = p->rgba + i * 4;
        p->image[i] = (src[2] * (1.f / 255.f) - .485f) * (1.f / .229f);
        p->image[i + SV_DOC_N] = (src[1] * (1.f / 255.f) - .456f) * (1.f / .224f);
        p->image[i + SV_DOC_N * 2] = (src[0] * (1.f / 255.f) - .406f) * (1.f / .225f);
    }
}

static int unchanged(const Privacy *p, View c)
{
    for (int i = 0; i < p->cached_count; i++) {
        const Line *last = &p->cached[i];
        View a = last->crop;
        if (a.x != c.x || a.y != c.y || a.w != c.w || a.h != c.h || last->flag < 0) continue;
        for (int y = c.y; y < c.y + c.h; y++) {
            int base = (y * SV_DOC_W + c.x) * 4;
            for (int k = base; k < base + c.w * 4; k++)
                if (p->rgba[k] != p->previous[k]) return -1;
        }
        return last->flag;
    }
    return -1;
}

static void region(Privacy *p, int l, int t, int r, int b)
{
    View crop = {l, t, r - l, b - t};
    int overlap = max_i(3, crop.h * 2);
    int segment = crop.h * 10;
    int group = p->count;
    for (int x = l; x < r;) {
        if (p->count >= SV_LINES) {
            sv_lock(&p->locks, (Rect){0, 0, 1, 1});
            return;
        }
        crop.x = x;
        crop.w = min_i(segment, r - x);
        int flag = p->mode == SV_ALL_TEXT ? SV_HIDE : unchanged(p, crop);
        p->current[p->count++] = (Line){crop, flag, group};
        if (x + crop.w >= r) break;
        x += crop.w - overlap;
    }
}

void sv_lines(Privacy *p, int mode)
{
    if (p->mode != mode) p->cached_count = 0;
    p->mode = mode;
    p->cursor = p->count = p->locks.count = 0;
    for (int i = 0; i < SV_DOC_N; i++) {
        if (!(p->scores[i] > .27f)) continue;
        int n = 1, x0 = SV_DOC_W, y0 = SV_DOC_H, x1 = 0, y1 = 0;
        p->queue[0] = i;
        float sum = p->scores[i];
        p->scores[i] = 0;
        for (int j = 0; j < n; j++) {
            int a = p->queue[j], x = a % SV_DOC_W, y = a / SV_DOC_W;
            x0 = min_i(x0, x);
            x1 = max_i(x1, x);
            y0 = min_i(y0, y);
            y1 = max_i(y1, y);
            for (int row = max_i(0, y - 1); row <= min_i(SV_DOC_H - 1, y + 1); row++) {
                for (int k = max_i(0, x - 1); k <= min_i(SV_DOC_W - 1, x + 1); k++) {
                    int next = row * SV_DOC_W + k;
                    if (p->scores[next] > .27f) {
                        p->queue[n++] = next;
                        sum += p->scores[next];
                        p->scores[next] = 0;
                    }
                }
            }
        }
        int h = y1 - y0 + 1, w = x1 - x0 + 1;
        if (n < 10 || h < 3 || w < 4 || sum < .51f * n) continue;
        int margin = max_i(3, (h * 7 + 5) / 10);
        region(p, max_i(x0 - margin, 0), max_i(y0 - margin, 0),
               min_i(x1 + margin + 1, SV_DOC_W), min_i(y1 + margin + 1, SV_DOC_H));
        if (p->locks.count) break;
    }
}

static void resize_word(const Privacy *p, View c, float *out)
{
    int w = min_i(SV_WORD_W, max_i(1, (c.w * SV_WORD_H + c.h / 2) / c.h));
    for (int y = 0; y < SV_WORD_H; y++) {
        float fy = (y + .5f) * c.h / SV_WORD_H - .5f;
        int a = max_i(0, (int)fy);
        int b = min_i(c.h - 1, a + 1);
        float ty = unit(fy - a);
        for (int x = 0; x < w; x++) {
            float fx = (x + .5f) * c.w / w - .5f;
            int l = max_i(0, (int)fx);
            int r = min_i(c.w - 1, l + 1);
            float tx = unit(fx - l);
            const unsigned char *top = p->rgba + 4 * (SV_DOC_W * (a + c.y) + c.x);
            const unsigned char *bottom = p->rgba + 4 * (SV_DOC_W * (b + c.y) + c.x);
            for (int k = 0; k < 3; k++) {
                float u = top[4 * l + k] * (1.f - tx) + top[4 * r + k] * tx;
                float d = bottom[4 * l + k] * (1.f - tx) + bottom[4 * r + k] * tx;
                out[(2 - k) * SV_WORD_N + y * SV_WORD_W + x] = (u + ty * (d - u)) / 127.5f - 1.f;
            }
        }
    }
}

int sv_batch(Privacy *p)
{
    p->size = 0;
    while (p->cursor < p->count && p->size < SV_BATCH) {
        int i = p->cursor++;
        if (p->current[i].flag < 0) p->batch[p->size++] = i;
    }
    if (!p->size) return 0;
    for (int i = 0; i < SV_BATCH * SV_WORD_N * 3; i++) p->words[i] = 0;
    for (int i = 0; i < p->size; i++)
        resize_word(p, p->current[p->batch[i]].crop, p->words + i * SV_WORD_N * 3);
    return p->size;
}

void sv_recognize(Privacy *p)
{
    for (int i = 0; i < p->size; i++) {
        char text[SV_STEPS];
        int length = 0, last = -1;
        for (int t = 0; t < SV_STEPS; t++) {
            float *scores = p->values + (i * SV_STEPS + t) * SV_SYMBOLS;
            int best = 0;
            for (int j = 1; j < SV_SYMBOLS; j++) if (scores[j] > scores[best]) best = j;
            if (best && best != last) text[length++] = (char)sv_characters[best];
            last = best;
        }
        p->current[p->batch[i]].flag = sv_sensitive(text, length, p->mode);
    }
}

static int nearby(View label, View value)
{
    int center = value.y + value.h / 2;
    int row = center >= label.y && center < label.y + label.h &&
              value.x >= label.x && value.x < label.x + label.w + label.h * 16;
    int below = center >= label.y + label.h && center < label.y + label.h * 3 &&
                value.x >= label.x - label.h * 2 && value.x < label.x + label.w + label.h * 2;
    return row || below;
}

void sv_redact(Privacy *p)
{
    for (int i = 0; i < p->count; i++) {
        Line line = p->current[i];
        int hide = line.flag != 0;
        for (int j = 0; !hide && j < p->count; j++) {
            Line label = p->current[j];
            if (label.flag && label.group == line.group) hide = 1;
            if (label.flag > 0 && (label.flag & SV_LABEL) && nearby(label.crop, line.crop)) hide = 1;
        }
        if (hide) {
            View c = line.crop;
            float dx = max_i(3, c.h / 4), dy = max_i(2, c.h / 8);
            sv_lock(&p->locks, (Rect){(c.x - dx) / SV_DOC_W, (c.y - dy) / SV_DOC_H,
                                      (c.x + c.w + dx) / SV_DOC_W, (c.y + c.h + dy) / SV_DOC_H});
        }
        p->cached[i] = line;
    }
    // Only exact, unchanged crops can reuse a decision. Drop previous pixels
    // when the feature is switched off. No recognized string leaves this call path.
    p->cached_count = p->mode == SV_ALL_TEXT ? 0 : p->count;
    if (p->cached_count)
        for (int i = 0; i < SV_DOC_N * 4; ++i) p->previous[i] = p->rgba[i];
}
