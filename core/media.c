#include "veil.h"

static int min_i(int a, int b) { return a < b ? a : b; }
static int max_i(int a, int b) { return a > b ? a : b; }

int sv_pages_enabled(const Veil *v)
{
    return !(v->blocked & (SV_PAGES | SV_ADULT | SV_EXPOSED));
}

// Search for runs of populated rows and columns. A toolbar icon or single
// coloured pixel should not move the boundaries of an inset video.
static int extent(const int *hist, int n, int limit, int *start, int *end)
{
    int first = n, last = 0, streak = 0;
    for (int i = 0; i < n; i++) {
        streak = hist[i] >= limit ? streak + 1 : 0;
        if (streak >= 5) {
            first = min_i(first, i - 4);
            last = i + 1;
        }
    }
    *start = first;
    *end = last;
    return last - first;
}

static View window(View q, int l, int t, int r, int b)
{
    l = max_i(l - 2, 0);
    t = max_i(t - 2, 0);
    r = min_i(r + 2, q.w);
    b = min_i(b + 2, q.h);
    return (View){q.x + l, q.y + t, r - l, b - t};
}

static int longest(const int *hist, int n, int threshold, int *first, int *last)
{
    int start = -1, gap = 0;
    *first = *last = 0;
    for (int i = 0; i <= n; i++) {
        if (i < n && hist[i] >= threshold) {
            if (start < 0) start = i;
            gap = 0;
        } else if (start >= 0 && (++gap >= 3 || i == n)) {
            int end = i+1-gap;
            if (end-start > *last-*first) { *first = start; *last = end; }
            start = -1;
        }
    }
    return *last-*first;
}

static int portrait(Veil *v, View q)
{
    int cols[SV_WIDTH] = {0}, rows[SV_HEIGHT] = {0};
    int l, r, t, b, ink = 0;
    for (int y = 0; y < q.h; y++) {
        const unsigned char *p = v->rgba + 4*((q.y+y)*SV_WIDTH+q.x);
        for (int x = 0; x < q.w; x++, p+=4) {
            int dark = min_i(p[0], min_i(p[1], p[2])) < 224;
            cols[x] += dark;
            ink += dark;
        }
    }
    if (ink*2 > q.w*q.h) return 0;
    int w = longest(cols, q.w, 42*q.h/100, &l, &r);
    if (w < 36 || w*2 > q.w || l < 5 || r+5 > q.w) return 0;
    for (int y = 0; y < q.h; y++) {
        const unsigned char *p = v->rgba + 4*((q.y+y)*SV_WIDTH+q.x+l);
        for (int x = 0; x < w; x++, p+=4)
            rows[y] += min_i(p[0], min_i(p[1], p[2])) < 224;
    }
    int h = longest(rows, q.h, w/2, &t, &b);
    if (h*4 < 5*w || h > 3*w || h < 60) return 0;
    v->media = (View){q.x + l, q.y + t, w, h};
    int side = min_i(h, (w*9+5)/10);
    v->detail = (View){q.x + l, q.y + b - side, w, side};
    v->portrait = 1;
    return 1;
}

static int luma(const unsigned char *p)
{
    return (p[0] + 2*p[1] + p[2]) >> 2;
}

static int gray(const unsigned char *p)
{
    return max_i(p[0],max_i(p[1],p[2])) - min_i(p[0],min_i(p[1],p[2])) < 14;
}

static int contour(const unsigned char *p)
{
    if (!gray(p)) return 0;
    int a = luma(p), dx = a-luma(p-4), dy = a-luma(p-4*SV_WIDTH);
    return max_i(dx,-dx) + max_i(dy,-dy) >= 35;
}

// Monochrome panels lack the colour variation of a typical video. Use
// connected runs of edge-rich scanlines only to propose a classification crop.
static int illustrated_panel(Veil *v, View q)
{
    int rows[SV_HEIGHT] = {0}, columns[SV_WIDTH] = {0};
    int t, b, l, r;
    for (int y = 1; y < q.h; ++y) {
        const unsigned char *p = v->rgba + 4*((q.y+y)*SV_WIDTH+q.x+1);
        for (int x = 1; x < q.w; ++x, p+=4) rows[y] += contour(p);
    }
    int h = longest(rows, q.h, max_i(9,q.w/42), &t, &b);
    if (h < 28) return 0;
    for (int y = t; y < b; ++y) {
        const unsigned char *p = v->rgba + 4*((q.y+y)*SV_WIDTH+q.x+1);
        for (int x = 1; x < q.w; ++x, p+=4) columns[x] += contour(p);
    }
    int w = longest(columns, q.w, max_i(3,h/15), &l, &r);
    if (w < 42 || w*2 < h || w > h*4) return 0;
    int edges = 0, neutral = 0, tones = 0, pale = 0;
    for (int x = l; x < r; ++x) edges += columns[x];
    if (edges*7 < w*h) return 0;
    for (int y = t; y < b; ++y) {
        const unsigned char *p = v->rgba + 4*((q.y+y)*SV_WIDTH+q.x+l);
        for (int x = 0; x < w; ++x, p+=4) {
            int value = luma(p);
            neutral += gray(p);
            tones += value >= 60 && value <= 225;
            pale += value > 232;
        }
    }
    if (neutral*10 < 9*w*h || tones*4 < w*h || pale*12 < w*h) return 0;
    v->monochrome = 1;
    v->media = (View){q.x + l, q.y + t, w, h};
    return 1;
}

void sv_layout(Veil *v)
{
    View q = v->view;
    if (q.w < 96 || q.h < 72) return;
    if (illustrated_panel(v, q)) return;
    if (portrait(v, v->scene_view)) return;
    int rows[SV_HEIGHT] = {0}, columns[SV_WIDTH] = {0};
    for (int y = 0; y < q.h; y++) {
        const unsigned char *p = v->rgba + 4*((q.y+y)*SV_WIDTH+q.x);
        for (int x = 0; x < q.w; x++, p+=4) {
            int hi = max_i(max_i(p[0],p[1]),p[2]);
            int lo = min_i(min_i(p[0],p[1]),p[2]);
            // This signal only proposes a crop. It never authorizes a mask.
            int detail = hi - lo >= 15 && hi >= 36;
            rows[y] += detail;
            columns[x] += detail;
        }
    }
    int l, t, r, b;
    int w = extent(columns, q.w, max_i(10, q.h/9), &l, &r);
    int h = extent(rows, q.h, max_i(12, q.w/11), &t, &b);
    if (w < max_i(60,q.w/5) || h < max_i(42,q.h/6)) return;
    if (w * 100 >= 94 * q.w && h * 100 >= 94 * q.h) return;
    v->media = window(q, l, t, r, b);

    // In a player with a column of recommendations, find the widest block
    // separated from its neighbours by gutters. Ignore sparse page captions.
    int first, last;
    int span = longest(columns+l, w, h/6, &first, &last);
    first += l;
    last += l;
    if (span < 72 || span*10 < w*4 || span*10 > w*9) return;
    int top, bottom;
    for (int y = t; y < b; y++) {
        rows[y] = 0;
        const unsigned char *p = v->rgba + 4*((q.y+y)*SV_WIDTH+q.x+first);
        for (int x = 0; x < span; x++,p+=4) {
            int hi = max_i(max_i(p[0],p[1]),p[2]);
            int lo = min_i(min_i(p[0],p[1]),p[2]);
            rows[y] += hi >= 40 && (hi - lo >= 10 || hi <= 220);
        }
    }
    if (extent(rows+t, h, span/3, &top, &bottom) < 40) return;
    int height = min_i(bottom - top, (span * 9 + 15)/16);
    v->detail = window(q, first, t+top, last, t+top+height);
}

static int close_to(int a, int b, int tolerance)
{
    return a-b <= tolerance && b-a <= tolerance;
}

static int same_player(View a, View b)
{
    return a.w && b.w && close_to(a.x,b.x,a.w/10) && close_to(a.y,b.y,a.h/10) &&
           close_to(a.w,b.w,a.w/8) && close_to(a.h,b.h,a.h/8);
}

static int moving_panel(View a, View b)
{
    int overlap_x = min_i(a.x+a.w,b.x+b.w) - max_i(a.x,b.x);
    int overlap_y = min_i(a.y+a.h,b.y+b.h) - max_i(a.y,b.y);
    return a.w && b.w && overlap_x*2 >= min_i(a.w,b.w) && overlap_y*2 >= min_i(a.h,b.h) &&
           max_i(a.w,b.w) <= 2*min_i(a.w,b.w) && max_i(a.h,b.h) <= 2*min_i(a.h,b.h);
}

int sv_combine(Veil *v, int masks, int decision, int elapsed_ms, int cues)
{
    int pages = sv_pages_enabled(v);
    if (!pages) {
        v->hold = 0;
        return decision == SV_COVER ? 1 : masks;
    }
    // A site cue requires a consistent layout and either a second independent
    // title or visual evidence. A word in chat cannot cover a stream on its own.
    int panel = v->media.w && (cues >= 3 || (cues >= 2 && (v->risk > .28f || v->fresh)));
    int confirmed = panel || (decision == SV_COVER && !v->graphic);
    int stable = same_player(v->anchor, v->media);
    int moving = v->inset_hold && v->monochrome && moving_panel(v->anchor, v->media);
    int dt = min_i(1000, max_i(1, elapsed_ms));
    if (confirmed) {
        v->observed = stable || moving ? min_i(500, v->observed + dt) : 0;
        v->anchor = v->media;
        v->hold = v->observed >= 180 ? 1500 : 650;
        v->inset_hold = (v->portrait || v->monochrome) && v->focused && !panel;
    } else {
        if (!stable && !moving) v->hold = min_i(v->hold, 650);
        v->hold = max_i(0, v->hold - dt);
        // Follow the current bounds through a short miss without extending
        // the timeout or counting movement as another confirmation.
        if (moving) v->anchor = v->media;
        if (!v->hold) {
            v->observed = 0;
            v->anchor = (View){0};
        }
    }
    if (!confirmed && !v->hold) return decision == SV_COVER ? 1 : masks;
    v->broad = 1;
    if (v->inset_hold && (v->portrait || v->monochrome) && (confirmed || stable || moving) &&
        masks < SV_MAX_BOXES && !v->graphic) {
        View a = v->media, q = v->view;
        int dx = max_i(6, a.w/10), dy = max_i(6, a.h/12);
        if (v->monochrome) dy = max_i(dy, a.h/4);
        Rect inset = (Rect){(float)max_i(0,a.x-q.x-dx)/q.w, (float)max_i(0,a.y-q.y-dy)/q.h,
                          (float)min_i(q.w,a.x-q.x+a.w+dx)/q.w, (float)min_i(q.h,a.y-q.y+a.h+dy)/q.h};
        if (masks) v->masks[0] = v->first;
        v->masks[masks] = inset;
        return masks+1;
    }
    v->masks[0] = (Rect){0.f, 0.f, 1.f, 1.f};
    return 1;
}
