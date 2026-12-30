#pragma once

#ifdef __cplusplus
extern "C" {
#endif

enum {
    SV_WIDTH = 640, SV_HEIGHT = 384, SV_PIXELS = SV_WIDTH * SV_HEIGHT,
    SV_DOC_W = 1280, SV_DOC_H = 736, SV_DOC_N = SV_DOC_W * SV_DOC_H,
    SV_ANCHORS = 5040, SV_PLANES = 19,
    SV_SIDE = 224, SV_CLASSES = 1000, SV_RATING_SIDE = 384,
    SV_MAX_BOXES = 24, SV_MAX_CROPS = 4,
    SV_HOT_SIDE = 640, SV_HOT_N = SV_HOT_SIDE * SV_HOT_SIDE,
    SV_HOT_PLANES = 20, SV_HOT_ANCHORS = 8400,
    SV_BLOOD_W = 320, SV_BLOOD_H = 192, SV_HEAT = 40 * 24,
};

enum {
    SV_CHEST = 1, SV_NIPPLES = 2, SV_FEMALE = 4, SV_MALE = 8, SV_REAR = 16,
    SV_CLOTHING = 32, SV_TORSO = 64, SV_BLOOD = 128, SV_VIOLENCE = 256,
    SV_ADULT = 512, SV_SECOND = 1024, SV_PAGES = 2048,
    SV_EXPOSED = SV_CHEST | SV_NIPPLES | SV_FEMALE | SV_MALE | SV_REAR,
    SV_BODY = SV_EXPOSED | SV_TORSO | SV_CLOTHING,
    SV_DEFAULT = SV_EXPOSED | SV_CLOTHING | SV_BLOOD | SV_VIOLENCE | SV_ADULT | SV_SECOND | SV_PAGES
};

typedef struct { float left, top, right, bottom; } Rect;
typedef struct { Rect rect; float score; int label, crop, tentative; } Detection;
typedef struct { int x, y, w, h; } View;
typedef struct {
    int x, y, w, h;
    float pig, art, animal, clothing, species_margin, food, garment;
    int produce;
    int rated_safe, mirrored, possible_pet, wildlife;
    float support;
    float people, local_risk;
    int checked, low_rating;
} Crop;
typedef struct { Rect rect, detection; int label, remaining; float vx, vy; } Track;
typedef struct {
    Rect rect;
    int kind, remaining;
    unsigned char brightness[36];
} Evidence;

typedef struct {
    View view;
    unsigned char rgba[SV_PIXELS * 4];
    const unsigned char *detail_rgba;
    float image[SV_PIXELS * 3];
    float predictions[SV_PLANES * SV_ANCHORS];
    float second[3 * SV_HOT_N];
    float auxiliary[SV_HOT_PLANES * SV_HOT_ANCHORS];
    float patch[3 * SV_RATING_SIDE * SV_RATING_SIDE];
    float logits[SV_CLASSES];
    struct { int anchor, label; } hints[5];
    int hint_count;
    Detection found[SV_MAX_BOXES];
    Crop crops[SV_MAX_CROPS];
    int count, crop_count, overflow;
    Track tracks[SV_MAX_BOXES];
    int track_count;
    Evidence recent[SV_MAX_BOXES];
    int recent_count;
    Rect masks[SV_MAX_BOXES];
    Rect stains[SV_MAX_CROPS];
    Crop stain_context;
    unsigned char previous[40 * 24];
    View scene_view, second_view, media, detail, anchor;
    float risk, score, strongest, rating, supported, motion, player, support;
    Rect first;
    int graphic, blocked, fresh, clustered, local, broad, hold, focused, portrait, inset_hold;
    int observed, monochrome, strict;
} Veil;

// Both frontends must pass an RGBA frame scaled into the centered view.
View sv_view(int width, int height);
int sv_preview_matches(const Veil *v, View source, View preview);
void sv_prepare(Veil *v, View view, int elapsed_ms);
void sv_select(Veil *v, int enabled);
int sv_scene_enabled(const Veil *v);
void sv_second_input(Veil *v);
void sv_fuse(Veil *v, float threshold);
void sv_blood_input(Veil *v);
int sv_blood_detect(Veil *v);
void sv_blood_crop(Veil *v, int i);
int sv_blood_finish(Veil *v, int masks, int i);
int sv_decode(Veil *v, float threshold, int strict);
void sv_crop(Veil *v, int index);
void sv_classify(Veil *v, int index);
int sv_people_input(Veil *v, int index, int strict);
void sv_people_check(Veil *v, int index);
int sv_rating_input(Veil *v, int index, int strict);
void sv_rate(Veil *v, int index);
void sv_reset(Veil *v);
int sv_finish(Veil *v, float padding, int elapsed_ms, int strict);

// Scene decisions can extend local protection. Disabled body zones always take precedence.
enum { SV_CLEAR = 0, SV_COVER = 1, SV_CONTEXT = 2, SV_RATING = 3 };
int sv_scene_needed(Veil *v, int masks);
int sv_pages_enabled(const Veil *v);
void sv_layout(Veil *v);
void sv_scene_input(Veil *v);
int sv_detail_input(Veil *v, int index);
int sv_scene_check(Veil *v);
int sv_scene_confirm(Veil *v);
int sv_scene_rate(Veil *v);
int sv_combine(Veil *v, int masks, int decision, int elapsed_ms, int cues);

#ifdef __cplusplus
}
#endif
