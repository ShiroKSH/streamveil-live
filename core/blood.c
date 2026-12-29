#include "veil.h"

void sv_blood_input(Veil *v)
{
    float *out = v->patch;
    for (int c = 0; c < 3; c++) {
        for (int y = 0; y < SV_HEIGHT; y += 2) {
            const float *row = v->image + c * SV_PIXELS + y * SV_WIDTH;
            for (int x = 0; x < SV_WIDTH; x += 2)
                *out++ = (row[x] + row[x + 1] + row[x + SV_WIDTH] + row[x + SV_WIDTH + 1]) * .25f;
        }
    }
}

static float smaller(float x, float y) { return x < y ? x : y; }
static float larger(float x, float y) { return x > y ? x : y; }

int sv_blood_detect(Veil *v)
{
    if (v->blocked & SV_BLOOD) return 0;
    float *heat = v->logits + 1;
    float peak = 0;
    for (int i = 0; i < SV_HEAT; ++i) peak = larger(peak, heat[i]);
    // The validation controls include ordinary photos and unrelated artwork.
    const float minimum = .99f;
    if (peak * v->logits[0] < minimum * minimum) return 0;

    // A connected component spans 16-pixel cells in the letterboxed preview.
    int n = 0, queue[SV_HEAT];
    View q = v->view;
    for (int i = 0; i < SV_HEAT; i++) {
        if (heat[i] < .28f) continue;
        int left = 40, top = 24, right = 0, bottom = 0, size = 1;
        queue[0] = i;
        heat[i] = 0;
        for (int j = 0; j < size; j++) {
            int x = queue[j] % 40, y = queue[j] / 40;
            if (x < left) left = x;
            if (x > right) right = x;
            if (y < top) top = y;
            if (y > bottom) bottom = y;
            for (int row = y - 1; row <= y + 1; row++) {
                if (row < 0 || row >= 24) continue;
                for (int col = x - 1; col <= x + 1; col++) {
                    if (col < 0 || col >= 40) continue;
                    int k = row * 40 + col;
                    if (heat[k] >= .28f) {
                        queue[size++] = k;
                        heat[k] = 0;
                    }
                }
            }
        }
        Rect r = {larger(q.x, 16 * left - 12), larger(q.y, 16 * top - 12),
                  smaller(q.x + q.w, 16 * right + 28), smaller(q.y + q.h, 16 * bottom + 28)};
        if (r.right <= r.left || r.bottom <= r.top) continue;
        if (n < SV_MAX_CROPS) {
            v->stains[n++] = r;
        } else {
            Rect *last = &v->stains[n-1];
            last->left = smaller(last->left, r.left);
            last->top = smaller(last->top, r.top);
            last->right = larger(last->right, r.right);
            last->bottom = larger(last->bottom, r.bottom);
        }
    }
    return n;
}
