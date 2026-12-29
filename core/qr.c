#include "privacy.h"

// Only the three fixed corner patterns are checked. No payload is decoded.
enum { W = SV_DOC_W, H = SV_DOC_H, LIMIT = 48 };
typedef struct { float x, y, width, height; int dark, count; } Finder;

static float magnitude(float x) { return x < 0.f ? -x : x; }
static float lesser(float x, float y) { return x < y ? x : y; }
static float greater(float x, float y) { return x < y ? y : x; }

static int ratio(const int *w)
{
    int sum = w[0] + w[1] + w[2] + w[3] + w[4];
    if (sum < 8 || sum > 448 || 7*w[2] < sum*2 || 7*w[2] > sum*4) return 0;
    for (int i = 0; i < 5; i++) {
        if (i == 2) continue;
        if (w[i]*16 < sum || w[i]*4 > sum) return 0;
    }
    return sum;
}

// Recenter on the middle square and check for the same 1:1:3:1:1 run on the other axis.
static int cross(const unsigned char *map, int x, int y, int vertical, int size, float *center)
{
    int step = vertical ? W : 1, limit = vertical ? H : W;
    int pos = vertical ? y : x;
    const unsigned char *base = map + (vertical ? x : y*W);
    int w[5] = {0}, bound[2];
    for (int side = 0; side < 2; side++) {
        int dir = side ? 1 : -1;
        int i = pos + side;
        for (int j = 0; j < 3; j++) {
            int before = i;
            unsigned char ink = base[pos*step] ^ (j & 1);
            while (i >= 0 && i < limit && base[i*step] == ink) {
                i += dir;
                if ((i-before)*dir > size*2) return 0;
            }
            if (i < 0 || i >= limit) return 0;
            if (!j) bound[side] = i - dir;
            w[2+j*dir] += (i-before)*dir;
        }
    }
    *center = (bound[0]+bound[1]+1)*.5f;
    return ratio(w);
}

static int scan(const unsigned char *map, Finder *list)
{
    int count = 0;
    for (int y = 0; y < H; y += 2) {
        const unsigned char *row = map + y*W;
        int w[5] = {0}, start = 0;
        for (int x = 1; x < W; x++) {
            if (row[x] == row[x-1]) continue;
            for (int k = 0; k < 4; k++) w[k] = w[k+1];
            w[4] = x-start;
            start = x;
            int span = ratio(w);
            if (!span) continue;
            int mid = x - w[4] - w[3] - (w[2]+1)/2;
            float cx, cy;
            int h = cross(map, mid, y, 1, span, &cy);
            if (4*h < span || h > 4*span) continue;
            int width = cross(map, mid, (int)cy, 0, h, &cx);
            if (10*width < 7*span || 7*width > 10*span) continue;
            float unit_x = width/7.f, unit_y = h/7.f;
            int i = 0;
            while (i < count && (list[i].dark != row[mid] || magnitude(list[i].x-cx) > unit_x ||
                                 magnitude(list[i].y-cy) > unit_y)) ++i;
            if (i < count) {
                Finder *f = &list[i];
                float weight = 1.f / ++f->count;
                f->x += weight*(cx-f->x);
                f->y += weight*(cy-f->y);
                f->width += weight*(unit_x-f->width);
                f->height += weight*(unit_y-f->height);
            } else if (count < LIMIT) {
                list[count++] = (Finder){cx, cy, unit_x, unit_y, row[mid], 1};
            }
        }
    }
    return count;
}

static int matches(const unsigned char *map, Finder o, float ux, float uy, float vx, float vy)
{
    int score = 0;
    for (int i = -3; i <= 3; ++i) {
        for (int j = -3; j <= 3; ++j) {
            float x = o.x+i*ux+j*vx, y = o.y+i*uy+j*vy;
            if (x < 0 || x >= W || y < 0 || y >= H) return 0;
            int ring = greater(magnitude((float)i), magnitude((float)j)) == 2;
            score += map[(int)y*W+(int)x] == (o.dark ^ ring);
        }
    }
    return score;
}

static int triangle(const unsigned char *map, Finder a, Finder b, Finder c, Rect *bounds)
{
    if (a.dark != b.dark || b.dark != c.dark) return 0;
    float ux = b.x-a.x, uy = b.y-a.y, vx = c.x-a.x, vy = c.y-a.y;
    if (greater(a.width, greater(b.width,c.width)) > 1.5f*lesser(a.width, lesser(b.width,c.width)) ||
        greater(a.height, greater(b.height,c.height)) > 1.5f*lesser(a.height, lesser(b.height,c.height))) return 0;
    // The text preview stretches portrait and wide sources to the same canvas.
    // Measure both axes in modules before checking for a right angle.
    float sx = 3.f/(a.width+b.width+c.width), sy = 3.f/(a.height+b.height+c.height);
    float w = ux*ux*sx*sx + uy*uy*sy*sy, h = vx*vx*sx*sx + vy*vy*sy*sy;
    if (w < 92 || w > 45000 || w < .70f*h || h < .70f*w ||
        magnitude(ux*vx*sx*sx+uy*vy*sy*sy) > .09f*(w+h)) return 0;
    // The distance between finder centers grows by four modules per QR version.
    for (int d = 14; d <= 170; d += 4) {
        float sq = (float)(d*d);
        if (w > 1.46f*sq) continue;
        if (w < .48f*sq) break;
        if (matches(map, a, ux/d, uy/d, vx/d, vy/d) < 42 ||
            matches(map, b, ux/d, uy/d, vx/d, vy/d) < 42 ||
            matches(map, c, ux/d, uy/d, vx/d, vy/d) < 42) continue;
        float px = (magnitude(ux)+magnitude(vx))*(.5f+5.f/d);
        float py = (magnitude(uy)+magnitude(vy))*(.5f+5.f/d);
        float x = (b.x+c.x)*.5f, y = (b.y+c.y)*.5f;
        *bounds = (Rect){(x-px)/W, (y-py)/H, (x+px)/W, (y+py)/H};
        return 1;
    }
    return 0;
}

void sv_qr(Privacy *p, Locks *out)
{
    // The queue is scratch space between connected-component passes.
    unsigned char *map = (unsigned char *)p->queue;
    for (int i = 0; i < W*H; ++i) {
        const unsigned char *pixel = p->rgba + i*4;
        map[i] = pixel[0] + 2*pixel[1] + pixel[2] < 512;
    }
    Finder list[LIMIT];
    int count = scan(map, list);
    for (int i = 0; i < count; ++i) {
        Rect best = {0};
        float area = 2;
        for (int j = 0; j < count; ++j) {
            if (j == i) continue;
            for (int k = j+1; k < count; ++k) {
                Rect r;
                if (k == i || !triangle(map, list[i], list[j], list[k], &r)) continue;
                float size = (r.right-r.left)*(r.bottom-r.top);
                if (size < area) { area = size; best = r; }
            }
        }
        if (area < 2) sv_lock(out, best);
    }
}
