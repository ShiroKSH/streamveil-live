#include <stdio.h>
#include <string.h>
#include <math.h>
#include "privacy.h"
#include "calling_codes.h"
#include "alphabet.h"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)
static Veil v;
static Privacy page;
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

static int read_word(const char *text, int i)
{
    memset(page.values, 0, SV_STEPS*SV_SYMBOLS*sizeof(float));
    for (int j = 0; text[j]; ++j) {
        int k = 1;
        while (k < SV_SYMBOLS && sv_characters[k] != text[j]) ++k;
        CHECK(k < SV_SYMBOLS && j*2 < SV_STEPS);
        page.values[2*j*SV_SYMBOLS+k] = 1.f;
    }
    page.batch[0] = i;
    page.size = 1;
    sv_recognize(&page);
    return 0;
}

static int toolbar(void)
{
    sv_private_reset(&page);
    memset(page.rgba, 235, sizeof(page.rgba));
    page.mode = SV_PRIVATE;
    page.count = 3;
    for (int i = 0; i < 3; ++i)
        page.current[i] = (Line){{240*i, 0, 300, 30}, 0, 0};
    for (int y = 8; y < 23; ++y)
        for (int x = 242; x < 540; ++x)
            if ((x-242)%17 < 8) memset(page.rgba + 4*(y*SV_DOC_W+x), 165, 3);
    CHECK(!read_word("12345678901234",1) && !page.current[1].flag);
    CHECK(!read_word("+70000000000",1) && page.current[1].flag == SV_HIDE);
    page.mode = SV_ALL_TEXT;
    CHECK(!read_word("12345678901234",1) && page.current[1].flag == SV_HIDE);
    page.mode = SV_PRIVATE;
    page.count = 1;
    page.current[0].crop = (View){0,0,240,26};
    for (int y = 6; y < 20; ++y)
        for (int x = 8; x < 238; ++x)
            if ((x-8)%28 < 12) page.rgba[4*(y*SV_DOC_W+x)+1] = 22;
    CHECK(!read_word("***",0) && !page.current[0].flag);
    memset(page.rgba, 235, sizeof(page.rgba));
    for (int y = 7; y < 19; ++y)
        for (int x = 10; x < 205; ++x)
            if (x%14 < 10) memset(page.rgba+4*(y*SV_DOC_W+x),20,3);
    CHECK(!read_word("***",0) && page.current[0].flag == SV_HIDE);
    CHECK(!read_word("12345678901234",0) && page.current[0].flag == SV_HIDE);
    // Reusing an unchanged piece from a longer row would skip a new number.
    sv_private_reset(&page);
    page.mode = SV_PHONE;
    page.cached_count = 2;
    page.cached[0] = (Line){{23,35,180,24},0,0};
    page.cached[1] = (Line){{155,35,108,24},0,0};
    for (int y = 42; y < 52; ++y)
        for (int x = 30; x < 196; ++x) page.scores[y*SV_DOC_W+x] = .98f;
    sv_lines(&page, SV_PHONE);
    CHECK(page.count == 1 && page.current[0].crop.w == 180 && sv_batch(&page) == 1);
    return 0;
}

static int link_prefix(void)
{
    sv_private_reset(&page);
    memset(page.rgba, 246, sizeof(page.rgba));
    for (int y = 42; y < 52; ++y) {
        for (int x = 30; x < 204; ++x) page.scores[y*SV_DOC_W+x] = .98f;
        for (int x = 109; x < 204; ++x)
            if (x%6 < 4) memset(page.rgba+4*(y*SV_DOC_W+x), 32, 2);
    }
    sv_lines(&page, SV_IP);
    CHECK(page.count == 2 && page.current[1].link && page.current[1].crop.x > 90);
    CHECK(!read_word("search",0) && !page.current[0].flag);
    CHECK(!read_word("192.0.2.1:8080",1) && page.current[1].flag == SV_HIDE);
    sv_redact(&page);
    CHECK(page.locks.count == 1 && page.locks.boxes[0].left*SV_DOC_W > 90);
    CHECK(page.locks.boxes[0].right*SV_DOC_W >= 204);
    page.locks.count = 0;
    CHECK(!read_word("page 192.0.2.1:8080",0));
    sv_redact(&page);
    CHECK(page.locks.count == 2 && page.locks.boxes[0].left*SV_DOC_W > 90);
    page.locks.count = 0;
    CHECK(!read_word("192.0.2.1 192.0.2.2",0));
    sv_redact(&page);
    CHECK(page.locks.count == 2 && page.locks.boxes[0].left*SV_DOC_W < 30);
    page.locks.count = 0;
    page.mode = SV_PRIVATE;
    CHECK(!read_word("*** 192.0.2.1",0));
    sv_redact(&page);
    CHECK(page.locks.count == 2 && page.locks.boxes[0].left*SV_DOC_W < 30);
    CHECK(sv_private_match(&page, SV_PHONE) == -1);
    for (int y = 42; y < 52; ++y)
        for (int x = 30; x < 204; ++x) page.scores[y*SV_DOC_W+x] = .98f;
    sv_lines(&page, SV_PHONE);
    CHECK(page.count == 1 && !page.current[0].link);
    return 0;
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

    // A missed frame extends forward from the last real measurement.
    box(0, 2, .92f, 160, 192, 64, 36);
    CHECK(sv_decode(&v, .28f, 0) == 1 && sv_finish(&v, .25f, 16, 0) == 1);
    box(0, 2, .92f, 176, 192, 64, 36);
    CHECK(sv_decode(&v, .28f, 0) == 1 && sv_finish(&v, .25f, 16, 0) == 1);
    Rect last = v.masks[0];
    memset(v.predictions, 0, sizeof(v.predictions));
    CHECK(!sv_decode(&v, .28f, 0) && sv_finish(&v, .25f, 32, 0) == 1);
    CHECK(v.masks[0].left == last.left && fabsf(v.masks[0].right - last.right - .05f) < .001f);
    CHECK(!sv_finish(&v, .25f, 93, 0));
    sv_select(&v, SV_DEFAULT);
    v.media = (View){110,40,320,180};
    CHECK(sv_combine(&v, 0, SV_COVER, 20, 0) == 1 && v.hold == 650);
    CHECK(sv_combine(&v, 0, SV_COVER, 180, 0) == 1 && v.hold == 1500);
    for (int i = 0; i < 14; ++i) CHECK(sv_combine(&v, 0, SV_CLEAR, 100, 0) == 1);
    CHECK(!sv_combine(&v, 0, SV_CLEAR, 100, 0));
    CHECK(sv_combine(&v, 0, SV_COVER, 20, 0) == 1);
    sv_select(&v, SV_DEFAULT & ~SV_PAGES);
    CHECK(!sv_combine(&v, 0, SV_CLEAR, 10, 3) && !v.hold);
    memset(&v, 0, sizeof(v));
    sv_prepare(&v, q, 16);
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
    sv_select(&v, SV_DEFAULT & ~SV_PAGES);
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
    sv_select(&v, SV_DEFAULT);
    // Keep an independently confirmed small player covered even when
    // the surrounding photo scores highly for ordinary clothing.
    sv_prepare(&v, q, 16);
    v.media = (View){100, 120, 120, 150};
    CHECK(sv_detail_input(&v, 0));
    v.score = .61f;
    memset(v.logits, 0, sizeof(v.logits));
    v.logits[398] = 18.f;
    v.logits[435] = v.logits[548] = v.logits[500] = v.logits[657] = v.logits[578] = 25.f;
    CHECK(sv_scene_confirm(&v) == SV_CLEAR && v.support > 1.8f && v.support < 4.f);
    v.strict = 1;
    CHECK(sv_scene_confirm(&v) == SV_COVER);
    v.strict = 0;
    v.logits[435] = v.logits[548] = v.logits[500] = v.logits[657] = v.logits[578] = 28.f;
    CHECK(sv_scene_confirm(&v) == SV_COVER && v.support > 4.f);
    sv_prepare(&v, q, 16);
    v.monochrome = 1;
    v.media = (View){100, 120, 144, 48};
    memset(page.rgba, 77, sizeof(page.rgba));
    v.detail_rgba = page.rgba;
    for (int i = 1; i <= 2; ++i) {
        CHECK(sv_detail_input(&v, i));
        CHECK(v.scene_view.y == v.media.y && v.scene_view.h == v.media.h);
        CHECK(v.scene_view.w < v.media.w && fabsf(v.patch[0] - 77.f) < .001f);
    }
    v.media.h = 86;
    CHECK(sv_detail_input(&v, 1) && v.scene_view.h < v.media.h);
    memset(v.rgba, 20, sizeof(v.rgba));
    for (int y = q.y; y < q.y + q.h; y++)
        memset(&v.rgba[(SV_WIDTH * y + 200) * 4], 133, 240 * 4);
    sv_prepare(&v, q, 16);
    sv_scene_input(&v);
    CHECK(v.scene_view.x == 200 && v.scene_view.w == 240 && v.scene_view.h == 360);
    CHECK(v.view.x == 0 && v.view.w == 640 && fabsf(v.patch[0] - 133.f) < .001f);
    const int labels[] = {2, 6, 9, 7, 11, 4, 3, 8, 10, 12};
    const int flags[] = {SV_CHEST, SV_NIPPLES, SV_FEMALE, SV_MALE, SV_REAR, SV_TORSO,
                         SV_CLOTHING, SV_CLOTHING, SV_CLOTHING, SV_CLOTHING};
    for (int i = 0; i < 10; i++) {
        memset(v.predictions, 0, sizeof(v.predictions));
        sv_select(&v, SV_DEFAULT | SV_TORSO);
        box(0, labels[i], .94f, 160, 192, 64, 36);
        CHECK(sv_decode(&v, .28f, 1) == 1);
        CHECK(sv_finish(&v, .25f, 16, 1) == 1);
        sv_select(&v, (SV_DEFAULT | SV_TORSO) & ~flags[i]);
        CHECK(sv_decode(&v, .28f, 1) == 0);
        CHECK(sv_finish(&v, .25f, 16, 1) == 0);
    }
    sv_select(&v, SV_DEFAULT & ~SV_BLOOD);
    v.logits[0] = .99f; v.logits[1] = .01f; v.logits[2] = 0;
    CHECK(sv_scene_check(&v) == SV_CLEAR);
    sv_select(&v, SV_DEFAULT & ~SV_CHEST);
    v.logits[0] = .01f; v.logits[1] = .99f;
    CHECK(sv_scene_check(&v) == SV_CLEAR);
    sv_select(&v, SV_DEFAULT & ~(SV_CHEST | SV_BLOOD));
    CHECK(!sv_scene_enabled(&v));
    memset(v.logits, 0, sizeof(v.logits));
    v.logits[0] = v.logits[1 + 6*40 + 10] = v.logits[1 + 6*40 + 11] = 1.f;
    v.logits[1 + 12*40 + 19] = .73f;
    CHECK(!sv_blood_detect(&v));
    sv_select(&v, SV_DEFAULT);
    CHECK(sv_blood_detect(&v) == 2);
    CHECK(v.stains[0].left <= 160 && v.stains[0].right >= 192 && v.stains[0].right < 224);
    sv_blood_crop(&v, 0);
    memset(v.logits, 0, sizeof(v.logits));
    v.logits[341] = 15;
    CHECK(sv_blood_finish(&v, 0, 0) == 0);
    memset(v.logits, 0, sizeof(v.logits));
    CHECK(sv_blood_finish(&v, 0, 0) == 1);

    sv_reset(&v);
    v.count = 1;
    v.found[0] = (Detection){.rect = {120, 110, 200, 190}, .label = 9, .score = .51f, .crop = 0};
    v.crops[0] = (Crop){.food = .95f, .support = -6.f, .produce = 1};
    CHECK(sv_finish(&v, .3f, 16, 0) == 0);
    CHECK(sv_finish(&v, .3f, 16, 1) == 1);
    sv_reset(&v);
    v.count = 1;
    v.crops[0] = (Crop){.garment = .9f, .support = -5.f, .clothing = 2.f};
    CHECK(sv_finish(&v, .3f, 16, 0) == 0);
    v.found[0].score = .91f;
    CHECK(sv_finish(&v, .3f, 16, 0) == 1);
    sv_reset(&v);

    // Two candidates can share a crop. Only the uncertain one can be cleared.
    v.count = 2;
    v.crop_count = 1;
    v.found[0] = (Detection){.rect = {120, 110, 200, 190}, .label = 2, .score = .56f, .crop = 0};
    v.found[1] = (Detection){.rect = {150, 140, 160, 150}, .label = 6, .score = .92f, .crop = 0};
    v.crops[0] = (Crop){.x = 100, .y = 90, .w = 132, .h = 132, .people = .83f, .art = -5.f};
    CHECK(!sv_people_input(&v, 0, 1));
    CHECK(sv_people_input(&v, 0, 0));
    CHECK(sv_finish(&v, .3f, 16, 0) == 2);
    sv_reset(&v);
    v.logits[0] = .05f;
    v.logits[1] = .05f;
    v.logits[2] = .90f;
    sv_people_check(&v, 0);
    CHECK(sv_finish(&v, .3f, 16, 0) == 2);
    sv_reset(&v);
    v.found[1].rect = (Rect){210, 140, 220, 150};
    CHECK(sv_finish(&v, .3f, 16, 0) == 1 && v.strongest > .9f);
    sv_reset(&v);
    CHECK(sv_finish(&v, .3f, 16, 1) == 2);
    sv_reset(&v);
    v.logits[1] = .91f;
    v.logits[2] = .04f;
    sv_people_check(&v, 0);
    CHECK(sv_finish(&v, .3f, 16, 0) == 2);
    sv_reset(&v);
    v.logits[1] = 4;
    sv_people_check(&v, 0);
    CHECK(sv_finish(&v, .3f, 16, 0) == 1 && v.masks[0].right == 1 && v.masks[0].left == 0);
    sv_reset(&v);

    // Narrow, dark trousers may be mistaken for player borders. A weak
    // local rating alone must not veto an area outside the original crop.
    memset(v.rgba, 117, sizeof(v.rgba));
    sv_prepare(&v, q, 16);
    v.overflow = 0;
    v.count = v.crop_count = 1;
    v.found[0] = (Detection){.rect = {310, 260, 360, 365}, .label = 7, .score = .51f, .crop = 0};
    v.crops[0] = (Crop){.x = 320, .y = 270, .w = 36, .h = 92, .people = .6f, .garment = .5f,
                        .art = -5.f, .support = -5.f};
    CHECK(!sv_people_input(&v, 0, 0));
    v.logits[0] = .90f;
    v.logits[1] = .03f;
    v.logits[2] = .07f;
    sv_rate(&v, 0);
    CHECK(!v.crops[0].rated_safe && !sv_people_input(&v, 0, 1));
    CHECK(sv_people_input(&v, 0, 0) && v.crops[0].w == 36);
    CHECK(sv_finish(&v, .3f, 16, 0) == 1);
    sv_reset(&v);
    v.logits[0] = .05f;
    v.logits[1] = .12f;
    v.logits[2] = .83f;
    sv_people_check(&v, 0);
    CHECK(sv_finish(&v, .3f, 16, 0) == 0);
    v.found[0].score = .7f;
    CHECK(sv_finish(&v, .3f, 16, 0) == 1);
    sv_reset(&v);

    sv_select(&v, SV_DEFAULT);
    sv_prepare(&v, q, 250);
    memset(v.predictions, 0, sizeof(v.predictions));
    memset(v.auxiliary, 0, sizeof(v.auxiliary));
    box(0, 2, .08f, 280, 160, 48, 64);
    v.predictions[4 * SV_ANCHORS] = .91f;
    v.auxiliary[0] = 280;
    v.auxiliary[SV_HOT_ANCHORS] = 160 + 128;
    v.auxiliary[2 * SV_HOT_ANCHORS] = 48;
    v.auxiliary[3 * SV_HOT_ANCHORS] = 64;
    v.auxiliary[(4 + 7) * SV_HOT_ANCHORS] = .62f;
    sv_fuse(&v, .28f);
    CHECK(v.hint_count == 1 && sv_decode(&v, .28f, 0) == 1);
    CHECK(sv_finish(&v, .3f, 16, 0) == 0);
    v.crops[0].support = 2.f;
    CHECK(sv_finish(&v, .3f, 16, 0) == 1);
    sv_reset(&v);
    v.crops[0].pig = 6.f;
    CHECK(sv_finish(&v, .3f, 16, 0) == 0);
    sv_select(&v, SV_DEFAULT & ~SV_SECOND);
    CHECK(sv_decode(&v, .28f, 0) == 0);
    sv_select(&v, SV_DEFAULT & ~SV_CHEST);
    sv_fuse(&v, .28f);
    CHECK(v.hint_count == 0 && sv_decode(&v, .28f, 0) == 0);
    sv_select(&v, SV_DEFAULT);
    sv_fuse(&v, .75f);
    CHECK(v.hint_count == 0);
    sv_fuse(&v, .28f);
    sv_prepare(&v, q, 16);
    CHECK(!v.hint_count);

    // An animal can reject a weak candidate on its own side only.
    memset(&v, 0, sizeof(v));
    sv_prepare(&v, q, 16);
    box(0, 2, .58f, 130, 176, 56, 42);
    box(1, 2, .53f, 515, 176, 56, 42);
    CHECK(sv_decode(&v, .28f, 0) == 2);
    v.crops[v.found[0].crop].wildlife = 1;
    CHECK(sv_finish(&v, 0, 16, 0) == 1 && v.masks[0].left > .6f);
    v.crops[v.found[0].crop].wildlife = 0;
    v.crops[v.found[0].crop].species_margin = 3.5f;
    v.crops[v.found[0].crop].art = -3.f;
    v.found[0].score = .32f;
    CHECK(sv_finish(&v, 0, 16, 0) == 1 && v.masks[0].left > .6f);
    v.found[0].score = .82f;
    CHECK(sv_finish(&v, 0, 16, 0) == 2);

    // The second detector sees a zoomed inset, while the output stays on the original screen.
    memset(&v, 0, sizeof(v));
    checker((View){373, 102, 144, 180}, 0);
    sv_prepare(&v, q, 250);
    sv_second_input(&v);
    View zoom = v.second_view;
    CHECK(zoom.w == 240 && zoom.h == 240);
    box(0, 2, .08f, 450, 160, 48, 64);
    v.predictions[4 * SV_ANCHORS] = .91f;
    float scale = (float)SV_HOT_SIDE / zoom.w;
    v.auxiliary[0] = (450 - zoom.x) * scale;
    v.auxiliary[SV_HOT_ANCHORS] = (160 - zoom.y) * scale;
    v.auxiliary[2 * SV_HOT_ANCHORS] = 48 * scale;
    v.auxiliary[3 * SV_HOT_ANCHORS] = 64 * scale;
    v.auxiliary[(4 + 7) * SV_HOT_ANCHORS] = .62f;
    sv_fuse(&v, .28f);
    CHECK(v.hint_count == 1 && sv_decode(&v, .28f, 0) == 1);
    v.crops[0].support = 2.f;
    CHECK(sv_finish(&v, 0, 16, 0) == 1);
    CHECK(fabsf((v.masks[0].left + v.masks[0].right) * .5f - 450.f / 640) < .001f);
    CHECK(fabsf((v.masks[0].top + v.masks[0].bottom) * .5f - 148.f / 360) < .001f);
    checker(q, 0);
    sv_prepare(&v, q, 250);
    sv_second_input(&v);
    CHECK(!v.second_view.w);
    CHECK(v.second[128 * SV_WIDTH] == v.image[0]);
    CHECK(fabsf(v.second[0] - 114.f/255.f) < .001f);

    const struct { const char *line; int kind; } samples[] = {
        {"Password", SV_PASSWORD}, {"parol", SV_PASSWORD}, {"pin-kod", SV_PASSWORD},
        {"***", SV_PASSWORD}, {"API key", SV_KEYS}, {"apl key", SV_KEYS}, {"kluc translacii", SV_KEYS},
        {"vremennyi kod", SV_PASSWORD}, {"adres seti", SV_IP}, {"kluc vesania", SV_KEYS},
        {"odnorazovyi kod", SV_PASSWORD}, {"kluc strima", SV_KEYS}, {"token bota", SV_KEYS},
        {"Client secret", SV_KEYS}, {"el. pocta", SV_EMAIL}, {"adres registracii", SV_IDENTITY},
        {"nomer pasporta", SV_IDENTITY}, {"Account number", SV_NUMBERS},
        {"strean key", SV_KEYS}, {"hone address", SV_IDENTITY}, {"mail(@example.org", SV_EMAIL},
        {"primary strean key", SV_KEYS}, {"access oken", SV_KEYS}, {"full nane", SV_IDENTITY},
        {"[2001:db8:1]:8080", SV_IP}, {"[2001:db8::1]:8080", SV_IP},
        {"2001:db8:8a2e:370:7334:0:0:1", SV_IP}, {"REC 00:01:14:23", 0},
        {"Hello @channel. Welcome!", 0}, {"Hello @channel / hello.org", 0},
        {"demo.user+test@example.com", SV_EMAIL}, {"Name @ example.org", SV_EMAIL},
        {"car number", 0}, {"press key", 0}, {"channel name", 0}, {"stream info", 0},
        {"203.0.113.42:8080", SV_IP}, {"2001:db8:0:1::42", SV_IP},
        {"mail@example.org", SV_EMAIL}, {"+1 (202) 555-0142", SV_PHONE},
        {"+7 (000) 123-45-67", SV_PHONE}, {"8 (000) 123-45-67", SV_PHONE},
        {"8 000 123 45 67", SV_PHONE}, {"80001234567", SV_PHONE},
        {"(000) 123-45-67", SV_PHONE}, {"+7.000.123.45.67", SV_PHONE},
        {"+0001234", SV_PHONE}, {"+44 (0) 0000 123 456", SV_PHONE},
        {"+358 00 123 4567", SV_PHONE}, {"00 44 0000 123 456", SV_PHONE},
        {"00440000123456", SV_PHONE}, {"+000123456789012", SV_PHONE},
        {"123-45-67", SV_PHONE}, {"555-0142", SV_PHONE}, {"000-123-456", SV_PHONE},
        {"0000 1234", SV_PHONE}, {"5550142", SV_PHONE}, {"00001234", SV_PHONE},
        {"nomer telefona", SV_PHONE}, {"+100 XP", 0}, {"Tel.", SV_PHONE},
        {"Phone", SV_PHONE}, {"Mobile game", 0}, {"hotel", 0}, {"smartphone", 0},
        {"+49 (0) 00/0001234", SV_PHONE}, {"000123456", SV_PHONE},
        {"+49 (o) 000 123456", SV_PHONE}, {"(000123-45", SV_PHONE},
        {"8 (000) 123-45=67", SV_PHONE}, {"7-000-123-45=67", SV_PHONE},
        {"123-456=789", 0}, {"(2030-07-14)", 0}, {"sort(000123-45", 0},
        {"14-07-2030", 0}, {"2026.01.01   20:05", 0}, {"14.07.2030 20:05", 0},
        {"2026.01.0120:05", 0}, {"14.07.203020:05", 0},
        {"chat:123456789(", 0}, {"1234567x", 0}, {"12345678abc", 0},
        {"123 4567- live", 0}, {"1 ms  02 34.567890", 0},
        {"guest2025communityplayer", 0}, {"stream2025_monthly_example", SV_KEYS},
        {"demo20stream25placeholder", SV_KEYS},
        {"203.113.100.220", SV_IP}, {"ABC1234567890", 0}, {"1 234 567", 0},
        {"0000 0000 0000 0000", SV_NUMBERS}, {"00 0000 0000 0000", SV_NUMBERS},
        {"0000 0 0000", SV_NUMBERS},
        {"ima polzovatela", SV_IDENTITY},
        {"CPU 37% GPU 40%", 0}, {"LIVE 18:45", 0}, {"2030-07-14", 0},
        {"1280 x 720", 0}, {"1920 x 1080 60 FPS", 0}, {"FPS 60", 0}, {"Scenes and sources", 0},
        {"@channel", 0}, {"hello @streamer thanks", 0}, {"abc1234567890", 0},
        {"fps 6.4 38.12/70.21ms", 0}, {"999.33.12.1", 0}
    };
    for (size_t i = 0; i < sizeof(samples) / sizeof(*samples); i++) {
        const char *line = samples[i].line;
        int length = (int)strlen(line), kind = samples[i].kind;
        if (!!sv_sensitive(line, length, SV_PRIVATE) != !!kind || sv_sensitive(line, length, SV_PRIVATE & ~kind))
            fprintf(stderr, "Unexpected category at sample %zu (%s)\n", i, line);
        CHECK(!!sv_sensitive(line, length, SV_PRIVATE) == !!kind);
        CHECK(!sv_sensitive(line, length, SV_PRIVATE & ~kind));
        CHECK(!!sv_sensitive(line, length, kind) == !!kind);
        CHECK(sv_sensitive(line, length, SV_ALL_TEXT));
    }
    int total_codes = 0;
    for (int prefix = 1; prefix <= 999; prefix++) {
        if (sv_lengths[prefix]) {
            ++total_codes;
            for (int len = 0; len <= 20; len++) {
                if (len && !(sv_lengths[prefix] & (1u << len))) continue;
                char value[32];
                int n = snprintf(value, sizeof(value), "+%d", prefix);
                for (int k = 0; k < len; k++) value[n++] = '0' + k % 10;
                CHECK(sv_sensitive(value, n, SV_PHONE) == SV_HIDE);
                CHECK(!sv_sensitive(value, n, SV_PRIVATE & ~SV_PHONE));
            }
        }
        const char *formats[] = {"+%d0001234", "+%d (000) 123-45-67", "+%d.000.123.45.67",
                                 "+%d-000-123-45-67", "+ %d 00 0000 1234"};
        for (size_t j = 0; j < sizeof(formats) / sizeof(*formats); j++) {
            char line[SV_STEPS + 1];
            int n = snprintf(line, sizeof(line), formats[j], prefix);
            CHECK(n > 0 && n <= SV_STEPS);
            CHECK(sv_sensitive(line, n, SV_PHONE) == SV_HIDE);
            CHECK(!sv_sensitive(line, n, SV_PRIVATE & ~SV_PHONE));
        }
    }
    CHECK(total_codes == 215);
    CHECK(!sv_header(1280,720,SV_PRIVATE).count);
    CHECK(!sv_header(3840,2160,SV_QR).count);
    CHECK(sv_header(1920,1080,SV_PHONE).count == 2);
    Header wide = sv_header(3440,1440,SV_IP);
    CHECK(wide.tiles[2].src.h >= 360);
    for (int w = 1367; w <= 8192; w += 7) {
        Header plan = sv_header(w,1440,SV_IP);
        CHECK(plan.count==2 || plan.count==3);
        int right = 0;
        for (int i = 0; i < plan.count; i++) {
            View s = plan.tiles[i].src, d = plan.tiles[i].dst;
            CHECK(s.x >= 0 && s.x <= right && s.x+s.w <= w);
            CHECK(s.h <= 1440 && s.h >= 320);
            CHECK(d.w == SV_DOC_W && d.y > 0 && d.y+d.h < SV_DOC_H);
            right = s.x+s.w;
            Locks crop = {0}, out = {0};
            sv_lock(&crop, (Rect){.25f, (d.y+10.f)/SV_DOC_H, .5f, (d.y+20.f)/SV_DOC_H});
            sv_header_locks(&plan, &crop, &out);
            CHECK(out.count == 1 && out.boxes[0].left <= (s.x + s.w*.25f)/w);
            CHECK(out.boxes[0].right >= (s.x + s.w*.5f)/w && out.boxes[0].bottom < .08f);
        }
        CHECK(right == w);
    }
    CHECK(!toolbar());
    sv_private_reset(&page);
    page.mode = SV_PHONE;
    page.count = 4;
    page.current[0] = (Line){{170, 20, 19, 17}, -1, 0};
    page.current[1] = (Line){{19, 21, 143, 17}, -1, 1};
    page.current[2] = (Line){{172, 44, 21, 17}, -1, 2};
    page.current[3] = (Line){{250, 20, 20, 17}, -1, 3};
    CHECK(!read_word("67", 0) && !read_word("+7 000 123 45", 1));
    CHECK(!read_word("90", 2) && !read_word("12", 3));
    sv_redact(&page);
    CHECK(page.locks.count == 2 && page.locks.boxes[0].right > 188.f/SV_DOC_W);
    CHECK(!link_prefix());
    CHECK(sv_sensitive("203.0.2.19999", 13, SV_IP));
    CHECK(sv_sensitive("192.0.2.-10", 11, SV_IP));
    CHECK(sv_sensitive("00000000  search", 16, SV_PHONE));
    CHECK(sv_sensitive("+7", 2, SV_PHONE));
    CHECK(sv_sensitive("+44", 3, SV_PHONE));
    CHECK(!sv_sensitive("+7", 2, SV_NUMBERS));
    CHECK(sv_cue("192.000000", 10, SV_IP) & SV_IP_HEAD);
    CHECK(sv_cue(":8080/page", 10, SV_IP) & SV_IP_TAIL);
    CHECK(sv_cue("x.ahen.me", 9, SV_SITES) & SV_SITE_HOST);
    CHECK(!sv_cue("x.ahen.me", 9, SV_PRIVATE));
    CHECK(!sv_cue("ordinary tabs", 13, SV_SITES));
    CHECK(!(sv_cue("0000 1234", 9, SV_PHONE) & SV_QUARTETS));
    CHECK(!sv_cue("2030-07-14", 10, SV_NUMBERS));
    sv_private_reset(&page);
    page.mode = SV_NUMBERS;
    page.count = 3;
    page.current[0] = (Line){{417, 515, 138, 27}, 0, 0, sv_cue("0000 0000", 9, SV_NUMBERS)};
    page.current[1] = (Line){{281, 515, 151, 27}, 0, 1, sv_cue("0000 1234 e", 11, SV_NUMBERS)};
    page.current[2] = (Line){{150, 560, 130, 27}, 0, 2, sv_cue("2026", 4, SV_NUMBERS)};
    sv_redact(&page);
    CHECK(page.locks.count == 2);
    CHECK(page.locks.boxes[1].left < .22f && page.locks.boxes[0].right > .43f);
    sv_private_reset(&page);
    page.mode = SV_SITES;
    page.count = 1;
    page.current[0] = (Line){{30, 20, 90, 14}, 0, 0, SV_SITE_HOST};
    sv_redact(&page);
    CHECK(page.locks.count == 1 && page.locks.boxes[0].right == 1 && page.locks.boxes[0].bottom == 1);
    sv_private_reset(&page);
    page.mode = SV_SITES;
    page.count = 1;
    page.current[0] = (Line){{30, 510, 90, 14}, 0, 0, SV_SITE_HOST};
    sv_redact(&page);
    CHECK(!page.cues && !page.locks.count);
    const char key_title[] = "kluc translacii";
    CHECK(sv_sensitive(key_title, sizeof(key_title)-1, SV_KEYS) == (SV_LABEL | SV_HIDE));
    const char mixed[] = "mail@example.org 192.0.2.11";
    CHECK(sv_sensitive(mixed, sizeof(mixed)-1, SV_IP));
    CHECK(sv_sensitive(mixed, sizeof(mixed)-1, SV_EMAIL));
    CHECK(!sv_sensitive(mixed, sizeof(mixed)-1, SV_PHONE));
    const char two_numbers[] = "+1 202 555 0142 / 000000000000";
    CHECK(sv_sensitive(two_numbers, sizeof(two_numbers)-1, SV_PHONE));
    CHECK(sv_sensitive(two_numbers, sizeof(two_numbers)-1, SV_NUMBERS));
    // Touching boxes should keep a dialling prefix attached to the number.
    for (int y = 90; y < 102; y++) {
        for (int x = 20; x < 42; x++) page.scores[y * SV_DOC_W + x] = .98f;
        for (int x = 59; x < 196; x++) page.scores[y * SV_DOC_W + x] = .98f;
        for (int x = 260; x < 306; x++) page.scores[y * SV_DOC_W + x] = .98f;
    }
    sv_lines(&page, SV_PHONE);
    CHECK(page.count == 2 && page.current[0].crop.x < 20 && page.current[0].crop.w > 176);
    CHECK(page.current[1].crop.x > 230);
    for (int y = 90; y < 102; y++) {
        for (int x = 20; x < 166; x++) page.scores[y * SV_DOC_W + x] = .98f;
        for (int x = 182; x < 325; x++) page.scores[y * SV_DOC_W + x] = .98f;
    }
    sv_lines(&page, SV_PRIVATE);
    CHECK(page.count == 2 && page.current[0].group != page.current[1].group);
    for (int y = 90; y < 102; y++)
        for (int x = 20; x < 170; x++) page.scores[y * SV_DOC_W + x] = .98f;
    sv_lines(&page, SV_ALL_TEXT);
    CHECK(page.count == 1 && sv_batch(&page) == 0);
    sv_redact(&page);
    CHECK(page.locks.count == 1);
    page.current[0] = (Line){{30, 20, 86, 16}, SV_LABEL | SV_HIDE, 0};
    page.current[1] = (Line){{121, 20, 130, 16}, 0, 1};
    page.current[2] = (Line){{420, 20, 80, 16}, 0, 2};
    page.count = 3;
    page.locks.count = 0;
    sv_redact(&page);
    CHECK(page.locks.count == 2);
    // A wide, large-font row must not cover an unrelated second column or the row below.
    page.current[0] = (Line){{30, 20, 86, 28}, SV_LABEL | SV_HIDE, 0};
    page.current[1] = (Line){{170, 20, 72, 28}, 0, 1};
    page.current[2] = (Line){{444, 20, 90, 28}, 0, 2};
    page.current[3] = (Line){{30, 76, 80, 28}, 0, 3};
    page.count = 4;
    page.locks.count = 0;
    sv_redact(&page);
    CHECK(page.locks.count == 2 && page.locks.boxes[1].right < .23f);
    page.current[1] = (Line){{30, 51, 72, 23}, 0, 1};
    page.locks.count = 0;
    sv_redact(&page);
    CHECK(page.locks.count == 2 && page.locks.boxes[1].left < .025f);
    page.mode = SV_PRIVATE;
    page.locks.count = 0;
    sv_redact(&page);
    CHECK(sv_private_match(&page, SV_PRIVATE) == 2);
    CHECK(sv_private_match(&page, SV_PRIVATE & ~SV_KEYS) < 0);
    page.rgba[SV_DOC_N * 4 - 1]++;
    CHECK(sv_private_match(&page, SV_PRIVATE) < 0);
    page.current[0] = (Line){{30, 20, 86, 16}, SV_LABEL | SV_HIDE, 0};
    page.current[1] = (Line){{278, 18, 60, 16}, 0, 1};
    page.current[2] = (Line){{125, 22, 68, 16}, 0, 2};
    page.current[3] = (Line){{202, 20, 68, 16}, 0, 3};
    page.current[4] = (Line){{450, 20, 120, 16}, 0, 4};
    page.count = 5;
    page.locks.count = 0;
    sv_redact(&page);
    CHECK(page.locks.count == 4 && page.locks.boxes[1].right > .26f);
    // Recognition lost repeated digits. Twelve distinct bright glyphs are still visible.
    sv_private_reset(&page);
    page.mode = SV_NUMBERS;
    page.size = 1;
    page.current[0].crop = (View){0, 0, 100, 14};
    for (int i = 0; i < 12; ++i)
        for (int k = 0; k < 4; ++k)
            page.rgba[(SV_DOC_W + 8*i + k) * 4 + 1] = 220;
    int zero = 1;
    while (zero < SV_SYMBOLS && sv_characters[zero] != '0') ++zero;
    CHECK(zero < SV_SYMBOLS);
    for (int i = 0; i < 5; i++) page.values[2*i*SV_SYMBOLS + zero] = 1.f;
    sv_recognize(&page);
    CHECK(page.current[0].flag == SV_HIDE);
    page.mode = SV_PHONE;
    sv_recognize(&page);
    CHECK(!page.current[0].flag);
    page.previous[230] = 31;
    page.rgba[11] = 56;
    sv_private_reset(&page);
    CHECK(!page.previous[230] && !page.rgba[11] && !page.count && !page.locks.count);
    CHECK(sv_private_match(&page, SV_PRIVATE) < 0);
    sv_lines(&page, SV_PRIVATE);
    sv_redact(&page);
    CHECK(sv_private_match(&page, SV_PRIVATE) == 0);
    page.rgba[17] = 1;
    CHECK(sv_private_match(&page, SV_PRIVATE) < 0);
    sv_lines(&page, SV_ALL_TEXT);
    CHECK(sv_private_match(&page, SV_ALL_TEXT) < 0);
    sv_redact(&page);
    CHECK(sv_private_match(&page, SV_ALL_TEXT) == 0);
    CHECK(sv_private_match(&page, SV_PRIVATE) < 0);
    memset(page.rgba, 255, sizeof(page.rgba));
    for (int k = 0; k < 3; ++k) {
        int x0 = 240 + (k == 1)*7*14, y0 = 52 + (k == 2)*4*14;
        for (int y = 0; y < 28; y++) {
            for (int x = 0; x < 49; x++) {
                int i = x / 7, j = y / 4;
                int dark = !i || !j || i == 6 || j == 6 || (i >= 2 && i <= 4 && j >= 2 && j <= 4);
                if (dark) memset(page.rgba + 4*((y0+y)*SV_DOC_W + x0+x), 0, 3);
            }
        }
    }
    page.values[23] = 1.f;
    page.image[54] = .7f;
    sv_lines(&page, SV_QR);
    CHECK(!page.values[23] && !page.image[54]);
    CHECK(!sv_batch(&page));
    sv_redact(&page);
    CHECK(page.locks.count == 1 && page.locks.boxes[0].left*SV_DOC_W < 240 &&
          page.locks.boxes[0].bottom*SV_DOC_H > 136);
    CHECK(sv_private_match(&page, SV_QR) == 1 && sv_private_match(&page, SV_PRIVATE) < 0);
    for (int y = 70; y < 102; ++y)
        for (int x = 278; x < 298; ++x) page.scores[y*SV_DOC_W+x] = .92f;
    for (int y = 69; y < 78; ++y)
        for (int x = 430; x < 511; ++x) page.scores[y*SV_DOC_W+x] = .93f;
    sv_lines(&page, SV_ALL_TEXT);
    sv_redact(&page);
    CHECK(page.locks.count == 1 && page.locks.boxes[0].left*SV_DOC_W > 390);
    sv_lines(&page, SV_ALL_TEXT | SV_QR);
    sv_redact(&page);
    CHECK(page.locks.count == 1 && page.locks.boxes[0].left*SV_DOC_W < 240);
    sv_lines(&page, SV_PRIVATE);
    sv_redact(&page);
    CHECK(!page.locks.count);
    puts("mask and privacy tests passed");
    return 0;
}
