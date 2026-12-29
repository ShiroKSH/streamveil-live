#include <stdio.h>
#include <string.h>
#include <math.h>
#include "veil.h"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)
static Veil v;
static void box(int i, int label, float score, float cx, float cy, float w, float h)
{
    float *p = v.predictions + i;
    p[0] = cx;
    p[SV_ANCHORS] = cy;
    p[2 * SV_ANCHORS] = w;
    p[3 * SV_ANCHORS] = h;
    p[(4 + label) * SV_ANCHORS] = score;
}

static void checker(View p, int reverse)
{
    for (int y = 0; y < p.h; y++) {
        for (int x = 0; x < p.w; x++) {
            int white = (x * 8 / p.w + y * 8 / p.h + reverse) & 1;
            memset(&v.rgba[((p.y + y) * SV_WIDTH + p.x + x) * 4], white ? 233 : 20, 3);
        }
    }
}

int main(void)
{
    View q = sv_view(1920, 1080);
    CHECK(q.x == 0 && q.y == 12 && q.w == 640 && q.h == 360);
    CHECK(sv_view(0, 1).w == 0 && sv_view(1, 15000).w == 1);
    sv_prepare(&v, q, 16);
    box(0, 2, .8f, 160, 192, 64, 36);
    box(1, 2, .7f, 161, 192, 64, 36);
    box(2, 1, .99f, 300, 300, 55, 55);
    box(3, 7, .9f, 100, 4, 20, 20);
    box(4, 9, .88f, 521, 171, 40, 35);
    box(5, 6, .95f, NAN, 70, 32, 32);
    CHECK(sv_decode(&v, .28f, 0) == 2 && v.count == 2);
    v.crops[v.found[0].crop].pig = 6.f;
    CHECK(sv_finish(&v, .25f, 16, 0) == 1);
    CHECK(fabsf(v.masks[0].left - .175f) < .001f);
    CHECK(fabsf(v.masks[0].bottom - .575f) < .001f);
    memset(v.predictions, 0, sizeof(v.predictions));
    CHECK(sv_decode(&v, .28f, 0) == 0);
    CHECK(sv_finish(&v, .25f, 60, 0) == 1);
    CHECK(sv_finish(&v, .25f, 70, 0) == 0);

    box(0, 2, .45f, 300, 150, 100, 40);
    box(0, 3, .5f, 300, 150, 100, 40);
    CHECK(sv_decode(&v, .28f, 0) == 1 && v.found[0].label == 2);
    memset(v.predictions, 0, sizeof(v.predictions));
    box(0, 3, .92f, 300, 150, 100, 40);
    sv_decode(&v, .28f, 0);
    CHECK(sv_finish(&v, .3f, 16, 0) == 0);
    sv_decode(&v, .28f, 1);
    CHECK(sv_finish(&v, .3f, 16, 1) == 1);
    memset(v.rgba, 200, sizeof(v.rgba));
    sv_prepare(&v, q, 16);
    sv_decode(&v, .28f, 0);
    CHECK(sv_finish(&v, .3f, 16, 0) == 0);

    memset(v.predictions, 0, sizeof(v.predictions));
    sv_prepare(&v, sv_view(1080, 1920), 16);
    box(0, 11, .8f, 215, 8, 40, 35);
    CHECK(sv_decode(&v, .25f, 0) == 1);
    sv_crop(&v, 0);
    CHECK(fabsf(v.patch[0] - (200.f/255.f - .485f) / .229f) < .001f);
    CHECK(sv_finish(&v, .3f, 16, 0) == 1);
    CHECK(v.masks[0].top == 0.f && v.masks[0].left == 0.f);
    v.crops[0].animal = 2.f;
    CHECK(sv_finish(&v, .3f, 16, 0) == 0);

    memset(v.predictions, 0, sizeof(v.predictions));
    sv_prepare(&v, q, 16);
    for (int i = 0; i < 30; i++) box(i, 2, .95f, 15 + i * 19, 85, 10, 10);
    CHECK(sv_decode(&v, .25f, 0) == SV_MAX_CROPS);
    CHECK(sv_finish(&v, .3f, 16, 0) == 1);
    CHECK(v.masks[0].right == 1.f && v.masks[0].bottom == 1.f);
    memset(&v, 0, sizeof(v));
    sv_prepare(&v, q, 16);
    box(0, 9, .18f, 130, 170, 35, 40);
    CHECK(sv_decode(&v, .28f, 0) == 0);
    box(0, 9, .75f, 130, 170, 35, 40);
    CHECK(sv_decode(&v, .28f, 0) == 1);
    CHECK(sv_finish(&v, .3f, 16, 0) == 1);
    sv_prepare(&v, q, 16);
    box(0, 9, .18f, 133, 171, 35, 40);
    box(1, 9, .18f, 385, 171, 35, 40);
    CHECK(sv_decode(&v, .28f, 0) == 1 && v.count == 1);
    CHECK(sv_finish(&v, .3f, 16, 0) == 1);
    sv_prepare(&v, q, 350);
    CHECK(sv_decode(&v, .28f, 0) == 0);
    CHECK(sv_finish(&v, .3f, 350, 0) == 0);

    memset(&v, 0, sizeof(v));
    sv_prepare(&v, q, 16);
    box(0, 3, .8f, 120, 115, 40, 45);
    CHECK(sv_decode(&v, .28f, 0) == 0);
    CHECK(sv_finish(&v, .3f, 16, 0) == 0);
    memset(v.predictions, 0, sizeof(v.predictions));
    box(0, 2, .4f, 126, 116, 40, 45);
    box(1, 6, .3f, 128, 115, 13, 12);
    CHECK(sv_decode(&v, .28f, 0) == 1);
    v.crops[0].clothing = 2.f;
    CHECK(sv_finish(&v, .3f, 16, 0) == 0);
    CHECK(sv_finish(&v, .3f, 110, 0) == 2);
    sv_reset(&v);
    CHECK(sv_rating_input(&v, 0, 1) == 0);
    CHECK(sv_rating_input(&v, 0, 0) == 1);
    v.logits[0] = .99f;
    v.logits[2] = .01f;
    sv_rate(&v, 0);
    CHECK(sv_finish(&v, .3f, 16, 0) == 0);
    box(0, 2, .82f, 126, 116, 40, 45);
    sv_decode(&v, .28f, 0);
    v.crops[0].pig = 1.8f;
    sv_rate(&v, 0);
    CHECK(sv_finish(&v, .3f, 16, 0) == 1);
    v.logits[0] = -1.f;
    sv_rate(&v, 0);
    CHECK(sv_finish(&v, .3f, 16, 0) == 1 && v.masks[0].right == 1.f);
    memset(&v, 0, sizeof(v));
    View original = {32, 50, 128, 224}, preview = {400, 96, 64, 112};
    CHECK(!sv_preview_matches(&v, original, preview));
    checker(original, 0);
    checker(preview, 0);
    CHECK(sv_preview_matches(&v, original, preview));
    CHECK(!sv_preview_matches(&v, preview, original));
    v.view = q;
    v.crop_count = 2;
    v.crops[0] = (Crop){32, 50, 128, 224, 3.f, -5.f, 2.f};
    v.crops[1] = (Crop){400, 96, 64, 112, -5.f, -5.f, -1.5f};
    v.count = 1;
    v.found[0] = (Detection){{411, 100, 430, 135}, .48f, 2, 1};
    CHECK(sv_finish(&v, .3f, 16, 0) == 0);
    CHECK(sv_finish(&v, .3f, 16, 1) == 1);
    v.found[0].score = .89f;
    CHECK(sv_finish(&v, .3f, 16, 0) == 1);
    checker(preview, 1);
    CHECK(!sv_preview_matches(&v, original, preview));
    sv_reset(&v);
    v.crops[1].mirrored = 0;
    v.crops[1].possible_pet = 1;
    v.found[0].score = .5f;
    CHECK(sv_finish(&v, .3f, 16, 0) == 0);
    v.found[0].score = .8f;
    v.crops[1].animal = .5f;
    CHECK(sv_finish(&v, .3f, 16, 0) == 1);
    memset(&v, 0, sizeof(v));
    memset(v.rgba, 200, sizeof(v.rgba));
    sv_prepare(&v, q, 16);
    sv_scene_input(&v);
    CHECK(fabsf(v.patch[0] - 200.f) < .001f);
    v.logits[1] = .83f;
    v.logits[2] = .17f;
    CHECK(sv_scene_check(&v) == SV_CLEAR);
    v.logits[1] = .91f;
    v.logits[2] = .09f;
    CHECK(sv_scene_check(&v) == SV_CONTEXT);
    CHECK(fabsf(v.patch[0] - (200.f/255.f - .485f) / .229f) < .001f);
    memset(v.logits, 0, sizeof(v.logits));
    v.logits[341] = 15.f;
    CHECK(sv_scene_confirm(&v) == SV_CLEAR);
    v.logits[0] = .94f;
    v.logits[1] = v.logits[2] = .03f;
    CHECK(sv_scene_check(&v) == SV_CONTEXT);
    memset(v.logits, 0, sizeof(v.logits));
    v.logits[620] = 12.f;
    CHECK(sv_scene_confirm(&v) == SV_COVER);
    v.logits[0] = .97f;
    v.logits[1] = .02f;
    v.logits[2] = .01f;
    CHECK(sv_scene_rate(&v) == SV_CLEAR);
    v.logits[0] = .05f;
    v.logits[2] = .93f;
    CHECK(sv_scene_rate(&v) == SV_COVER && v.masks[0].right == 1.f && v.masks[0].bottom == 1.f);
    v.logits[1] = -1.f;
    CHECK(sv_scene_check(&v) == SV_COVER);
    memset(v.rgba, 20, sizeof(v.rgba));
    for (int y = q.y; y < q.y + q.h; y++)
        memset(&v.rgba[(SV_WIDTH * y + 200) * 4], 133, 240 * 4);
    sv_prepare(&v, q, 16);
    sv_scene_input(&v);
    CHECK(v.scene_view.x == 200 && v.scene_view.w == 240 && v.scene_view.h == 360);
    CHECK(v.view.x == 0 && v.view.w == 640 && fabsf(v.patch[0] - 133.f) < .001f);
    puts("mask tests passed");
    return 0;
}
