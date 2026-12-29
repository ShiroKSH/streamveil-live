#pragma once

#ifdef __cplusplus
extern "C" {
#endif

enum {
    SV_WIDTH = 640, SV_HEIGHT = 384, SV_PIXELS = SV_WIDTH * SV_HEIGHT,
    SV_ANCHORS = 5040, SV_PLANES = 19,
    SV_SIDE = 224, SV_CLASSES = 1000, SV_RATING_SIDE = 384,
    SV_MAX_BOXES = 24, SV_MAX_CROPS = 4,
};

typedef struct { float left, top, right, bottom; } Rect;
typedef struct { Rect rect; float score; int label, crop; } Detection;
typedef struct { int x, y, w, h; } View;
typedef struct {
    int x, y, w, h;
    float pig, art, animal, clothing;
    int rated_safe, mirrored, possible_pet;
} Crop;
typedef struct { Rect rect, detection; int label, remaining; } Track;
typedef struct {
    Rect rect;
    int kind, remaining;
    unsigned char brightness[36];
} Evidence;

typedef struct {
    View view;
    unsigned char rgba[SV_PIXELS * 4];
    float image[SV_PIXELS * 3];
    float predictions[SV_PLANES * SV_ANCHORS];
    float patch[3 * SV_RATING_SIDE * SV_RATING_SIDE];
    float logits[SV_CLASSES];
    Detection found[SV_MAX_BOXES];
    Crop crops[SV_MAX_CROPS];
    int count, crop_count, overflow;
    Track tracks[SV_MAX_BOXES];
    int track_count;
    Evidence recent[SV_MAX_BOXES];
    int recent_count;
    Rect masks[SV_MAX_BOXES];
    unsigned char previous[40 * 24];
    View scene_view;
    int graphic;
} Veil;

// Both frontends must pass an RGBA frame scaled into the centered view.
View sv_view(int width, int height);
int sv_preview_matches(const Veil *v, View source, View preview);
void sv_prepare(Veil *v, View view, int elapsed_ms);
int sv_decode(Veil *v, float threshold, int strict);
void sv_crop(Veil *v, int index);
void sv_classify(Veil *v, int index);
int sv_rating_input(Veil *v, int index, int strict);
void sv_rate(Veil *v, int index);
void sv_reset(Veil *v);
int sv_finish(Veil *v, float padding, int elapsed_ms, int strict);

// Only run the scene fallback when local analysis returned zero masks.
enum { SV_CLEAR = 0, SV_COVER = 1, SV_CONTEXT = 2, SV_RATING = 3 };
void sv_scene_input(Veil *v);
int sv_scene_check(Veil *v);
int sv_scene_confirm(Veil *v);
int sv_scene_rate(Veil *v);

#ifdef __cplusplus
}
#endif
