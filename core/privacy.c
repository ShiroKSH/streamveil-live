#include "privacy.h"
#include "alphabet.h"
#ifndef __wasm__
#include <string.h>
#endif

static int min_i(int a, int b) { return a < b ? a : b; }
static int max_i(int a, int b) { return a > b ? a : b; }
static float unit(float a) { return a < 0 ? 0 : (a > 1 ? 1 : a); }

enum { ADDRESS_ONLY = 4 };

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

// A changed pixel anywhere can introduce a new line. Never sample or hash this comparison.
int sv_private_match(const Privacy *p, int mode)
{
    if (!mode || mode != p->mode || !p->valid) return -1;
#ifdef __wasm__
    for (int i = 0; i < SV_DOC_N * 4; i += 8) {
        unsigned long long a, b;
        __builtin_memcpy(&a, p->rgba + i, 8);
        __builtin_memcpy(&b, p->previous + i, 8);
        if (a != b) return -1;
    }
#else
    if (memcmp(p->rgba, p->previous, sizeof(p->rgba))) return -1;
#endif
    return p->locks.count;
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

static int unchanged(const Privacy *p, View c, int row_width, int *cue)
{
    for (int i = 0; i < p->cached_count; i++) {
        const Line *last = &p->cached[i];
        View a = last->crop;
        if (a.x != c.x || a.y != c.y || a.w != c.w || a.h != c.h || last->flag < 0 ||
            (last->link != 0) != (row_width == 0)) continue;
        // The very same pixels can be a number in isolation or one part
        // of a long toolbar. The enclosing row is part of the decision.
        if (row_width) {
            int end = i;
            while (end+1 < p->cached_count && p->cached[end+1].group == last->group) ++end;
            View final = p->cached[end].crop;
            if (final.x + final.w - p->cached[last->group].crop.x != row_width) continue;
        }
        for (int y = c.y; y < c.y + c.h; y++) {
            int base = (y * SV_DOC_W + c.x) * 4;
            for (int k = base; k < base + c.w * 4; k++)
                if (p->rgba[k] != p->previous[k]) return -1;
        }
        *cue = last->cue;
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
        int cue = 0;
        int check_site = (p->mode & SV_WEB) && ((p->mode & SV_HEADER) || t < SV_DOC_H/3);
        int flag = ((p->mode & SV_ALL_TEXT) && !check_site) ? SV_HIDE :
                   (p->mode & SV_PRIVATE) || check_site ? unchanged(p, crop, r-l, &cue) : 0;
        p->current[p->count++] = (Line){crop, flag, group, cue};
        if (x + crop.w >= r) break;
        x += crop.w - overlap;
    }
}

static int code_pattern(const Locks *codes, int x0, int y0, int x1, int y1)
{
    // OCR sometimes reports a tall column of QR modules as a single word.
    // Keep actual text lines and anything extending outside the code.
    for (int i = 0; i < codes->count; i++) {
        Rect r = codes->boxes[i];
        if (x1 - x0 > (y1 - y0) * 3 / 2 && x1 - x0 > .08f * (r.right - r.left) * SV_DOC_W) continue;
        if (x0 >= r.left * SV_DOC_W && y0 >= r.top * SV_DOC_H &&
            x1 < r.right * SV_DOC_W && y1 < r.bottom * SV_DOC_H) return 1;
    }
    return 0;
}

// A suggestion title and its address can be fused into a single long word.
// Read the link prefix on its own, before the path crowds out the port.
static View blue_ink(const Privacy *p, View c)
{
    int start = -1, last = -1, columns = 0, total = 0, t = c.h, b = 0;
    View best = {0};
    for (int x = 0; x <= c.w; ++x) {
        int ink = 0;
        if (x < c.w) for (int y = 0; y < c.h; ++y) {
            const unsigned char *rgb = p->rgba + 4*((c.y+y)*SV_DOC_W + c.x+x);
            if (rgb[2]-rgb[0] > 37 && rgb[2]-rgb[1] > 10) {
                ++ink;
                t = min_i(t, y);
                b = max_i(b, y);
            }
        }
        if (ink) {
            if (start < 0) start = x;
            last = x;
            ++columns;
            total += ink;
        } else if (start >= 0 && (x == c.w || 2*(x-last) > c.h)) {
            int span = last-start+1;
            if (span > best.w && span >= c.h*2 && columns*2 >= span &&
                total*24 >= span*c.h && total*2 <= span*c.h)
                best = (View){c.x+start,c.y+t,span,b-t+1};
            start = -1;
            columns = total = b = 0;
            t = c.h;
        }
    }
    return best;
}

static void link_prefixes(Privacy *p)
{
    int total = p->count, limit = min_i(SV_LINES, total+2*SV_BATCH);
    for (int i = 0; i < total && p->count < limit;) {
        int parent = i;
        View c = p->current[i++].crop;
        while (i < total && p->current[i].group == parent) {
            View end = p->current[i++].crop;
            c.w = end.x + end.w - c.x;
        }
        if (c.w < c.h*3 || c.h > 56) continue;
        View ink = blue_ink(p, c);
        if (ink.h < 3 || ink.h*5 > c.h*4 || ink.w < 4*ink.h) continue;
        int edge = max_i(2, ink.h/2);
        int x = max_i(0, ink.x-edge), y = max_i(0, ink.y-edge);
        int r = min_i(SV_DOC_W, ink.x+min_i(ink.w,ink.h*10)+edge);
        int b = min_i(SV_DOC_H, ink.y+ink.h+edge);
        View crop = {x,y,r-x,b-y};
        int cue = 0, group = p->count;
        int flag = unchanged(p, crop, 0, &cue);
        p->current[p->count++] = (Line){crop, flag, group, 0, parent+1};
    }
}

void sv_lines(Privacy *p, int mode)
{
    // Keep only this frame when switching from OCR to QR scanning alone.
    if (mode == SV_QR && (p->mode & (SV_PRIVATE | SV_ALL_TEXT | SV_WEB)))
        for (unsigned i = sizeof(p->rgba); i < sizeof(*p); i++) ((unsigned char *)p)[i] = 0;
    p->valid = 0;
    if (p->mode != mode) p->cached_count = 0;
    p->mode = mode;
    p->cursor = p->count = p->locks.count = p->cues = 0;
    p->scheduled = p->processed = 0;
    if (!(mode & (SV_PRIVATE | SV_ALL_TEXT | SV_WEB))) return;
    Locks codes;
    codes.count = 0;
    if (mode & SV_ALL_TEXT) sv_qr(p, &codes);
    View boxes[SV_LINES];
    int total = 0;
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
        if (codes.count && code_pattern(&codes, x0, y0, x1, y1)) continue;
        int margin = max_i(3, (h * 7 + 5) / 10);
        int l = max_i(x0 - margin, 0), t = max_i(y0 - margin, 0);
        int r = min_i(x1 + margin + 1, SV_DOC_W), b = min_i(y1 + margin + 1, SV_DOC_H);
        // A country code, the opening parenthesis or part of a card can
        // arrive as a separate detection. Read touching words as one line.
        for (int k = 0; k < total;) {
            View c = boxes[k];
            int height = min_i(b - t, c.h);
            int dy = b + t - (c.y * 2 + c.h);
            int gap = max_i(l - c.x - c.w, c.x - r);
            int width = max_i(r, c.x + c.w) - min_i(l, c.x);
            // Combining long chat messages can splice a handle onto a name.
            // Keep the original groups if the joined row would need splitting.
            int prefix = min_i(r - l, c.w) <= 2 * height;
            if ((!prefix && width >= 10 * max_i(b - t, c.h)) || gap > height / 2 ||
                dy * 2 > height || dy * 2 < -height) {
                k++;
                continue;
            }
            l = min_i(l, c.x);
            r = max_i(r, c.x + c.w);
            t = min_i(t, c.y);
            b = max_i(b, c.y + c.h);
            boxes[k] = boxes[--total];
        }
        if (total == SV_LINES) {
            sv_lock(&p->locks, (Rect){0, 0, 1, 1});
            return;
        }
        boxes[total++] = (View){l, t, r - l, b - t};
    }
    for (int i = 0; i < total; i++) {
        View c = boxes[i];
        region(p, c.x, c.y, c.x + c.w, c.y + c.h);
        if (p->locks.count) break;
    }
    if ((mode & SV_IP) && !(mode & SV_ALL_TEXT) && !p->locks.count)
        link_prefixes(p);
    if (mode & SV_QR)
        for (int i = 0; i < codes.count; ++i) sv_lock(&p->locks, codes.boxes[i]);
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
    // At most eight ambiguous numbers per frame. Use spare slots first.
    while (p->processed < p->scheduled && p->size < SV_BATCH)
        p->batch[p->size++] = -1-p->retries[p->processed++];
    if (!p->size) return 0;
    for (int i = 0; i < SV_BATCH * SV_WORD_N * 3; i++) p->words[i] = 0;
    for (int i = 0; i < p->size; i++) {
        int index = p->batch[i];
        View crop = p->current[index < 0 ? -1-index : index].crop;
        if (index < 0) {
            int margin = (crop.h+2)/5;
            crop.y += margin;
            crop.h -= 2*margin;
        }
        resize_word(p, crop, p->words + i * SV_WORD_N * 3);
    }
    return p->size;
}

// CTC can collapse a row of identical digits. In that case check the number of
// strokes at several contrasts. Do not apply a numeric rule to ordinary prose.
static int repeated_number(const Privacy *p, View c, const char *text, int length)
{
    if (!(p->mode & SV_NUMBERS) || c.w < c.h * 4) return 0;
    int digits = 0;
    char first = 0;
    for (int i = 0; i < length; i++) {
        char ch = text[i];
        if (ch == ' ') continue;
        if (ch < '0' || ch > '9' || (first && ch != first)) return 0;
        first = ch;
        digits++;
    }
    if (digits < 3 || digits > 8) return 0;
    unsigned char contrast[SV_DOC_W];
    int peak = 0;
    for (int x = 0; x < c.w; x++) {
        int lo = 255, hi = 0;
        for (int y = c.y; y < c.y + c.h; y++) {
            const unsigned char *src = p->rgba + 4 * (y * SV_DOC_W + x + c.x);
            int gray = (src[0] + 2 * src[1] + src[2]) >> 2;
            lo = min_i(lo, gray);
            hi = max_i(hi, gray);
        }
        contrast[x] = (unsigned char)(hi - lo);
        peak = max_i(peak, contrast[x]);
    }
    if (peak < 35) return 0;
    int supported = 0;
    for (int level = 40; level <= 70; level += 15) {
        int count = 0, last = 0;
        for (int x = 0; x < c.w; x++) {
            int active = contrast[x] * 100 > level * peak;
            if (active && !last) ++count;
            last = active;
        }
        // A low-contrast count agreeing with OCR can double as glyphs split at higher contrasts.
        if (level == 40 && count == digits) return 0;
        if (count >= 12 && count * c.h * 3 <= c.w * 10) ++supported;
    }
    return supported >= 2;
}

// At low resolution a row of favicons may decode as repeated digits. Check
// the spacing of the ink, without exempting any fixed area of the desktop.
static int icon_strip(const Privacy *p, const Line *line, const char *s, int length)
{
    View c = line->crop;
    if (c.w < c.h * 4) return 0;
    int digits = 0, punctuation = 0, plus = 0, stars = 0;
    for (int j = 0; j < length; j++) {
        if (s[j] == ' ') continue;
        if (s[j] == '*') { ++stars; continue; }
        if (s[j] == '+') { ++plus; continue; }
        if (s[j] == '(' || s[j] == ')') { ++punctuation; continue; }
        if (s[j] < '0' || s[j] > '9') return 0;
        ++digits;
    }
    if ((!digits && stars < 3) || plus + punctuation > 2) return 0;
    int first = line->group, end = first+1;
    while (end < p->count && p->current[end].group == first) ++end;
    int strip = end-first >= 3;
    if (!strip && (digits > 11 || punctuation || plus)) return 0;
    int rows = 0, top = c.y+c.h, bottom = c.y;
    for (int y = c.y; y < c.y+c.h; ++y) {
        int lo = 255, hi = 0;
        const unsigned char *src = p->rgba + 4*(y*SV_DOC_W+c.x);
        for (int x = 0; x < c.w; ++x, src += 4) {
            int gray = (src[0]+2*src[1]+src[2]) >> 2;
            lo = min_i(lo,gray);
            hi = max_i(hi,gray);
        }
        rows += hi-lo >= 46;
        if (hi > 30) {
            top = min_i(top, y);
            bottom = y+1;
        }
    }
    if (rows*5 < c.h || bottom <= top) return 0;
    int gap = 0, spaces = 0, wide = 0, colored = 0, last = -1;
    int start = -1, step = 0, repeated = 0, intervals = 0;
    for (int x = 0; x < c.w; ++x) {
        int lo = 255, hi = 0, color = 0;
        // A black tile gutter in the fine pass must not join every icon.
        for (int y = top; y < bottom; ++y) {
            const unsigned char *rgb = p->rgba + 4*(y*SV_DOC_W + x+c.x);
            int gray = (rgb[0]+2*rgb[1]+rgb[2]) >> 2;
            lo = min_i(lo,gray);
            hi = max_i(hi,gray);
            color += max_i(rgb[0],max_i(rgb[1],rgb[2])) - min_i(rgb[0],min_i(rgb[1],rgb[2])) > (stars ? 28 : 55);
        }
        colored += color*6 > c.h;
        if (hi-lo < 46) { gap++; continue; }
        if (gap || last < 0) {
            if (start >= 0) {
                int distance = x-start;
                if (step && distance >= step-3 && distance <= step+3) ++repeated;
                ++intervals;
                step = distance;
            }
            start = x;
        }
        if (last >= 0 && gap*6 >= c.h) spaces++;
        if (last >= 0 && gap*4 >= c.h) wide++;
        last = x;
        gap = 0;
    }
    // Extension buttons can decode as password bullets. Require regularly
    // spaced, coloured shapes with empty gutters much wider than text gaps.
    if (stars) return stars >= 3 && digits <= 2 && colored*50 >= c.w &&
        wide >= 5 && wide*4 >= intervals*3 && repeated*2 >= intervals-1 &&
        rows*4 <= c.h*3;
    if (plus == 1) {
        int first_digit = 0;
        while (first_digit < length && s[first_digit] == ' ') ++first_digit;
        if (first_digit == length || s[first_digit] == '+') return 0;
    }
    if (end-first >= 2 && digits <= 11 && !punctuation && wide >= 5 &&
        wide*4 >= intervals*3 && repeated*3 >= (intervals-1)*2 &&
        rows*5 >= c.h*2 && rows*4 <= c.h*3 && c.w*10 >= digits*c.h*9) return 1;
    if (plus == 1) return 0;
    // At near-native scale, each monochrome icon can become one digit.
    // Demand a much longer group and an almost exact repeating pitch.
    if (end-first >= 5 && !plus && !punctuation && wide >= 10 && wide == intervals &&
        repeated >= intervals-2 && rows*4 <= c.h*3 && intervals+2 >= digits) return 1;
    // A long tab bar is split across several OCR crops. A single spurious
    // number would otherwise hide the entire group, including neighbouring tabs.
    if (strip && spaces >= 7 && rows*5 <= c.h*3 && spaces*4 >= intervals*3 &&
        repeated*3 >= (intervals-1)*2 && intervals*5 >= digits*6) return 1;
    if (digits > 11 || punctuation || plus) return 0;
    // Narrow, evenly spaced monochrome glyphs also occur on account numbers.
    return (spaces >= 5 && colored*20 >= c.w) || (wide >= 5 && c.w >= digits*c.h);
}

// Low resolution can erase all of an endpoint's dots and its port separator.
// Check the numeric run and the shape of the link ink, never the colour alone.
static int numeric_link(const Privacy *p, View c, const char *s, int length)
{
    int digits = 0, best = 0, marks = 0, punctuated = 0, uncertain = 0;
    for (int i = 0; i < length; ++i) {
        char ch = s[i];
        if (ch >= '0' && ch <= '9') ++digits;
        else if (digits && (ch == '.' || ch == ',' || ch == ':')) ++marks;
        else if (digits && !uncertain && (ch == 'l' || ch == 'i' || ch == 'o' || ch == 's' || ch == 'b'))
            uncertain = 1;
        else if (ch != ' ') digits = marks = uncertain = 0;
        if (marks >= 2 && digits >= 6) punctuated = 1;
        best = max_i(best, digits);
    }
    if (best < 5) return 0;
    View ink = blue_ink(p, c);
    if (!ink.w) return 0;
    int tiny = ink.h <= 5 && ink.w >= c.h*3;
    return best >= 8 || punctuated || tiny;
}

static int single_endpoint(const char *text, int length)
{
    int digits = 0, ended = 0, dots = 0;
    for (int i = 0; i < length; ++i) {
        char ch = text[i];
        if (ch >= '0' && ch <= '9') {
            if (ended) return 0;
            ++digits;
        } else if (digits && (ch == '.' || ch == ',')) {
            if (++dots > 3) return 0;
        } else if (digits && ch != ':') ended = 1;
    }
    return digits >= 5;
}

static int retry_digits(const Line *line, const char *s, int n, int mode)
{
    View c = line->crop;
    if (!(mode & SV_PHONE) || (mode & SV_ALL_TEXT) || c.h < 9 || c.h > 23 ||
        c.w < 3*c.h || c.w > 12*c.h || (line->flag && mode != SV_PHONE)) return 0;
    int digits = 0, letters = 0, suspect = 0;
    for (int i = 0; i < n; ++i) {
        char ch = s[i];
        if (ch >= '0' && ch <= '9') ++digits;
        else if (ch == ' ') suspect |= !i || s[i-1] == ' ';
        else if (ch == '*' || ch == '?') suspect = 1;
        else if (ch != '+' && ch != '-' && ch != '(' && ch != ')') {
            if (ch < 'a' || ch > 'z') return 0;
            ++letters;
        }
    }
    if (digits >= 14 && !suspect && s[0] != '+') return 0;
    return digits >= 4 && digits <= 15 && letters <= 1 &&
           (suspect || (!line->flag && digits >= 6));
}

void sv_recognize(Privacy *p)
{
    int at = 0;
    if (p->mode & SV_EMAIL)
        for (int j = 1; j < SV_SYMBOLS; j++) if (sv_characters[j] == '@') { at = j; break; }
    for (int i = 0; i < p->size; i++) {
        char text[SV_STEPS];
        int length = 0, last = -1;
        int alternate = -1;
        float confidence = .06f;
        for (int t = 0; t < SV_STEPS; t++) {
            float *scores = p->values + (i * SV_STEPS + t) * SV_SYMBOLS;
            int best = 0;
            for (int j = 1; j < SV_SYMBOLS; j++) if (scores[j] > scores[best]) best = j;
            if (best && best != last) {
                if (at && scores[at] > confidence) {
                    alternate = length;
                    confidence = scores[at];
                }
                text[length++] = (char)sv_characters[best];
            }
            last = best;
        }
        int index = p->batch[i];
        if (index < 0) {
            Line *line = &p->current[-1-index];
            if (sv_sensitive(text, length, SV_PHONE) && !icon_strip(p, line, text, length)) {
                if (!line->flag) line->flag = SV_HIDE;
                line->cue |= sv_cue(text, length, SV_PHONE);
            } else if (p->mode == SV_PHONE && sv_sensitive(text, length, SV_NUMBERS)) {
                // A card with several lost zeros can look like a short phone number.
                int count = 0;
                for (int j = 0; j < length; j++) count += text[j] >= '0' && text[j] <= '9';
                if (count < 12) continue;
                line->flag = 0;
            }
            continue;
        }
        Line *line = &p->current[index];
        if (line->link) {
            line->flag = sv_sensitive(text, length, SV_IP) || numeric_link(p, line->crop, text, length);
            continue;
        }
        line->cue = sv_cue(text, length, p->mode);
        line->flag = sv_sensitive(text, length, p->mode);
        // On small text the top character can be a letter. Test one alternative
        // only if the resulting string also passes the email syntax check.
        if (!line->flag && alternate > 0 && text[alternate] != '@') {
            char saved = text[alternate];
            text[alternate] = '@';
            line->flag = sv_sensitive(text, length, SV_EMAIL);
            text[alternate] = saved;
        }
        // A long domain can cross the edge between overlapping OCR crops.
        // Cover the whole group only for an attached at-sign inside a full segment.
        if (!line->flag && (p->mode & SV_EMAIL) && line->crop.w == line->crop.h * 10) {
            for (int k = 1; k + 1 < length; k++)
                if (text[k] == '@' && text[k-1] != ' ' && text[k+1] != ' ') line->flag = SV_HIDE;
        }
        if (!line->flag && repeated_number(p, line->crop, text, length)) line->flag = SV_HIDE;
        if ((p->mode & SV_IP) && !(p->mode & SV_ALL_TEXT)) {
            if (!line->flag && numeric_link(p, line->crop, text, length))
                line->flag = ADDRESS_ONLY;
            else if (line->flag == SV_HIDE && sv_sensitive(text, length, SV_IP) &&
                     !sv_sensitive(text, length, p->mode & ~SV_IP))
                line->flag = ADDRESS_ONLY;
            if (line->flag == ADDRESS_ONLY && !single_endpoint(text, length)) line->flag = SV_HIDE;
        }
        if (line->flag == SV_HIDE && !(p->mode & SV_ALL_TEXT) &&
            icon_strip(p, line, text, length)) {
            line->flag = line->cue = 0;
            continue;
        }
        if (p->scheduled < SV_BATCH && retry_digits(line, text, length, p->mode))
            p->retries[p->scheduled++] = index;
    }
}

// A field can be on the same row or directly below. Choose the closest value,
// then include its adjacent fragments, without crossing into the next column.
static void value_group(const Privacy *p, Line title, const int *order, unsigned char *hide)
{
    View label = title.crop;
    int right = -1, below = -1, gap = 16 * label.h, offset = 3 * label.h;
    for (int j = 0; j < p->count; j++) {
        Line part = p->current[j];
        if (part.link || part.group == title.group) continue;
        View c = part.crop;
        int center = c.y + c.h / 2, dx = c.x - label.x - label.w;
        if (center >= label.y && center < label.y + label.h &&
            c.x > label.x && dx < gap) {
            gap = dx;
            right = j;
        }
        int dy = center - label.y;
        if (dy >= label.h && dy < offset && c.x >= label.x - label.h * 2 &&
            c.x < label.x + label.w + label.h * 2) {
            offset = dy;
            below = j;
        }
    }
    int index = right;
    if (below >= 0 && (right < 0 || (gap > 4 * label.h && offset < 2 * label.h))) index = below;
    if (index < 0) return;
    View value = p->current[index].crop;
    int edge = value.x + value.w;
    for (int j = 0; j < p->count; j++) {
        Line part = p->current[order[j]];
        if (part.link) continue;
        View c = part.crop;
        if (c.x > edge + value.h * 2) break;
        int center = c.y + c.h / 2;
        if (center >= value.y && center < value.y + value.h && c.x >= value.x) {
            hide[part.group] = 1;
            edge = max_i(edge, c.x + c.w);
        }
    }
}

void sv_redact(Privacy *p)
{
    unsigned char groups[SV_LINES] = {0};
    unsigned char sites[SV_LINES] = {0};
    int start[SV_LINES] = {0}, address_end[SV_LINES] = {0};
    int order[SV_LINES], labels = 0;
    for (int i = 0; i < p->count; i++) {
        Line line = p->current[i];
        if (line.flag) {
            if (line.flag == ADDRESS_ONLY && !groups[line.group]) {
                groups[line.group] = ADDRESS_ONLY;
                address_end[line.group] = line.crop.x + line.crop.w;
            } else groups[line.group] = SV_HIDE;
        }
        if (line.link && line.flag == SV_HIDE && groups[line.link-1] == ADDRESS_ONLY) {
            int parent = line.link-1;
            if (line.crop.x < address_end[parent]) start[parent] = line.crop.x;
        }
        if (line.flag > 0 && (line.flag & SV_LABEL)) labels++;
        if ((p->mode & SV_HEADER) || line.crop.y < SV_DOC_H/3) {
            int cue = (line.cue & SV_SITE_HOST) ? 4 : (line.cue & SV_SITE_BRAND) ? 2 :
                      (line.cue & SV_SITE_WORD) ? 1 : 0;
            sites[line.group] = (unsigned char)max_i(sites[line.group], cue);
        }
        if (i && (line.cue & SV_IP_TAIL) && line.group == p->current[i-1].group &&
            (p->current[i-1].cue & SV_IP_HEAD)) groups[line.group] = 1;
        // A wide space can split the final group of a phone number into
        // another OCR box. Its top edge can sort before the prefix.
        if ((line.cue & SV_DIAL_HEAD) && line.flag == SV_HIDE) {
            View c = line.crop;
            for (int k = 0; k < p->count; k++) {
                Line tail = p->current[k];
                if (!(tail.cue & SV_DIAL_TAIL) || tail.group == line.group) continue;
                View a = tail.crop;
                int gap = a.x - c.x - c.w, mid = a.y + a.h/2;
                if (gap >= -c.h/4 && gap <= c.h && mid >= c.y && mid < c.y+c.h &&
                    a.h*2 >= c.h && a.h <= c.h*2) groups[tail.group] = SV_HIDE;
            }
        }
        // During scrolling a 16-digit field can split in two, with a
        // partial glyph at the seam. Neither half suffices on its own.
        if (line.cue & SV_QUARTETS) {
            View c = line.crop;
            for (int k = 0; k < p->count; k++) {
                Line other = p->current[k];
                if (line.group == other.group || !(other.cue & (SV_QUARTET | SV_QUARTETS))) continue;
                View a = other.crop;
                int gap = max_i(a.x-c.x-c.w, c.x-a.x-a.w);
                int dy = 2*(a.y-c.y)+a.h-c.h;
                int height = min_i(a.h, c.h);
                if (gap >= -height && gap <= height && dy*2 >= -height && dy*2 <= height &&
                    max_i(a.h,c.h)*2 <= 3*height)
                    groups[line.group] = groups[other.group] = SV_HIDE;
            }
        }
        if (line.cue & SV_QUERY) {
            View c = line.crop;
            for (int k = 0; k < p->count; k++) {
                Line a = p->current[k];
                int gap = c.x - a.crop.x - a.crop.w;
                int mid = a.crop.y + a.crop.h/2;
                if ((a.cue & SV_DIGITS) && gap >= -c.h && gap <= c.h && mid >= c.y && mid < c.y+c.h)
                    groups[a.group] = 1;
            }
        }
    }
    for (int i = 0; i < p->count; i++) p->cues += sites[i];
    if (p->cues >= 3) sv_lock(&p->locks, (Rect){0,0,1,1});
    if (labels) {
        // Detector traversal is by the top pixel. A trailing fragment can arrive first.
        for (int i = 0; i < p->count; i++) {
            int j = i;
            while (j > 0 && p->current[order[j-1]].crop.x > p->current[i].crop.x) {
                order[j] = order[j-1];
                --j;
            }
            order[j] = i;
        }
        for (int i = 0; i < p->count; i++) {
            Line line = p->current[i];
            if (line.flag > 0 && (line.flag & SV_LABEL)) value_group(p, line, order, groups);
        }
    }
    // Keep a suggestion title visible only when the independent prefix read
    // also found an address. Other secrets and labelled fields keep priority.
    for (int i = 0; i < p->count; i++) {
        Line line = p->current[i];
        if (groups[line.group]) {
            View c = line.crop;
            float dx = max_i(3, c.h / 4), dy = max_i(2, c.h / 8);
            float left = c.x-dx;
            if (line.link) left = c.x-1;
            if (groups[line.group] == ADDRESS_ONLY && start[line.group] > 0 && start[line.group] > left)
                left = start[line.group]-1;
            sv_lock(&p->locks, (Rect){left / SV_DOC_W, (c.y - dy) / SV_DOC_H,
                                      (c.x + c.w + dx) / SV_DOC_W, (c.y + c.h + dy) / SV_DOC_H});
        }
        p->cached[i] = line;
    }
    // Only exact, unchanged crops can reuse a decision. Drop previous pixels
    // when the feature is switched off. No recognized string leaves this call path.
    if ((p->mode & SV_QR) && !(p->mode & SV_ALL_TEXT)) sv_qr(p, &p->locks);
    p->cached_count = (p->mode & SV_ALL_TEXT) ? 0 : p->count;
    if (p->mode) {
        for (int i = 0; i < SV_DOC_N * 4; ++i) p->previous[i] = p->rgba[i];
        p->valid = 1;
    }
}
