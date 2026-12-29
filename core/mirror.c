#include "veil.h"

enum { GRID = 8, CELL = 4, CHANNELS = GRID * GRID * 3 };

// A stream preview can show the same video at a much smaller scale. Compare
// spatial color averages, so a nearby animal cannot exempt an unrelated panel.
static void sample(const Veil *v, View area, unsigned char *out)
{
    int xs[GRID * CELL], ys[GRID * CELL];
    for (int i = 0; i < GRID * CELL; i++) {
        xs[i] = area.x + (2 * i + 1) * area.w / (2 * GRID * CELL);
        ys[i] = area.y + (2 * i + 1) * area.h / (2 * GRID * CELL);
    }
    for (int y = 0; y < GRID; y++) {
        for (int x = 0; x < GRID; x++) {
            int sum[3] = {0};
            for (int j = 0; j < CELL; j++) {
                const unsigned char *row = v->rgba + 4 * SV_WIDTH * ys[y * CELL + j];
                for (int i = 0; i < CELL; i++) {
                    const unsigned char *p = row + 4 * xs[x * CELL + i];
                    for (int k = 0; k < 3; k++) sum[k] += p[k];
                }
            }
            for (int k = 0; k < 3; k++) *out++ = (unsigned char)(sum[k] / (CELL * CELL));
        }
    }
}

static int matches(const unsigned char *a, const unsigned char *b)
{
    int error = 0, rows[GRID] = {0}, columns[GRID] = {0};
    for (int i = 0; i < CHANNELS; i++) {
        int d = a[i] - b[i];
        if (d < 0) d = -d;
        error += d;
        rows[i / (3 * GRID)] += d;
        columns[i / 3 % GRID] += d;
    }
    if (error > CHANNELS * 18) return 0;
    for (int i = 0; i < GRID; i++)
        if (rows[i] > GRID * 3 * 55 || columns[i] > GRID * 3 * 55) return 0;
    float aa = 0, bb = 0, ab = 0;
    for (int k = 0; k < 3; k++) {
        int sa = 0, sb = 0;
        for (int i = k; i < CHANNELS; i += 3) { sa += a[i]; sb += b[i]; }
        for (int i = k; i < CHANNELS; i += 3) {
            float x = a[i] - sa / (float)(GRID * GRID);
            float y = b[i] - sb / (float)(GRID * GRID);
            aa += x * x;
            bb += y * y;
            ab += x * y;
        }
    }
    // Reject low-contrast matches and require positive spatial correlation.
    return aa > CHANNELS * 625 && bb > CHANNELS * 625 && ab > 0 && ab * ab > .85f * .85f * aa * bb;
}

int sv_preview_matches(const Veil *v, View source, View preview)
{
    if (source.x < 0 || source.y < 0 || source.w < 1 || source.h < 1 ||
        source.x + source.w > SV_WIDTH || source.y + source.h > SV_HEIGHT) return 0;
    if (preview.w < 32 || preview.h < 48 || preview.w * 3 > source.w * 2 ||
        preview.h * 3 > source.h * 2 || preview.h < preview.w * 1.25f) return 0;
    if (source.x < preview.x + preview.w && preview.x < source.x + source.w &&
        source.y < preview.y + preview.h && preview.y < source.y + source.h) return 0;
    unsigned char a[CHANNELS], b[CHANNELS];
    sample(v, source, a);
    for (int scale = 80; scale <= 112; scale += 4) {
        int w = (preview.w * scale + 50) / 100;
        int h = (source.h * w + source.w / 2) / source.w;
        for (int off_y = -3; off_y <= 3; off_y++) {
            int y = preview.y + (preview.h - h) / 2 + off_y * preview.h / 20;
            if (y < 0 || y + h > SV_HEIGHT) continue;
            for (int off_x = -2; off_x <= 2; off_x++) {
                int x = preview.x + (preview.w - w) / 2 + off_x * preview.w / 14;
                if (x < 0 || x + w > SV_WIDTH) continue;
                sample(v, (View){x, y, w, h}, b);
                if (matches(a, b)) return 1;
            }
        }
    }
    return 0;
}
