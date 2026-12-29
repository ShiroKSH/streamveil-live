#include "privacy.h"

static int min_i(int a, int b) { return a < b ? a : b; }
static int max_i(int a, int b) { return a > b ? a : b; }

// Fit the browser bar and suggestions into one additional OCR pass. Keep
// the outside tiles at native horizontal scale on displays up to 4K.
Header sv_header(int w, int h, int mode)
{
    Header a = {0};
    if (w <= 1366 || h < 360 || w > 8192 || h > 8192 ||
        !(mode & (SV_IP | SV_PHONE | SV_WEB | SV_ALL_TEXT))) return a;
    a.w = w;
    a.h = h;
    a.count = w <= 2400 ? 2 : 3;
    int step = SV_DOC_H / a.count;
    int edge = max_i(SV_DOC_W, (w+2)/3);
    for (int i = 0; i < a.count; i++) {
        int width = edge;
        if (a.count == 3 && i == 1) width = max_i(edge, w - 2*edge + 256);
        int height = min_i(h, max_i(324, step-12) * edge / SV_DOC_W);
        int x = i == 0 ? 0 : i+1 == a.count ? w-width : (w-width)/2;
        a.tiles[i].src = (View){x, 0, width, height};
        a.tiles[i].dst = (View){0, step*i + 6, SV_DOC_W, step-12};
    }
    return a;
}

void sv_header_locks(const Header *a, const Locks *crop, Locks *out)
{
    if (!a->count) return;
    for (int i = 0; i < crop->count; i++) {
        Rect r = crop->boxes[i];
        if (r.left <= 0 && r.right >= 1 && r.top <= 0 && r.bottom >= 1) {
            sv_lock(out, r);
            return;
        }
        for (int j = 0; j < a->count; j++) {
            View s = a->tiles[j].src, d = a->tiles[j].dst;
            float top = r.top*SV_DOC_H-d.y, bottom = r.bottom*SV_DOC_H-d.y;
            if (top >= d.h || bottom <= 0) continue;
            if (top < 0) top = 0;
            if (bottom > d.h) bottom = (float)d.h;
            Rect target = {(s.x + r.left*s.w - 2)/a->w, (top*s.h/d.h - 2)/a->h,
                           (s.x + r.right*s.w + 2)/a->w, (bottom*s.h/d.h + 2)/a->h};
            sv_lock(out, target);
        }
    }
}
