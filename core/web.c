#include "privacy.h"

#define API __attribute__((visibility("default")))

static Veil state;
static View layout;
static Privacy document;

API unsigned char *pixels(void) { return state.rgba; }
API float *image(void) { return state.image; }
API float *predictions(void) { return state.predictions; }
API float *second(void) { return state.second; }
API float *auxiliary(void) { return state.auxiliary; }
API float *patch(void) { return state.patch; }
API float *logits(void) { return state.logits; }
API Rect *masks(void) { return state.masks; }
API View *view(int w, int h)
{
    layout = sv_view(w, h);
    return &layout;
}
API void prepare(int elapsed) { sv_prepare(&state, layout, elapsed); }
API void select_categories(int enabled) { sv_select(&state, enabled); }
API int body_enabled(void) { return (~state.blocked & SV_BODY) != 0; }
API int second_enabled(void) { return !(state.blocked & SV_SECOND); }
API int blood_enabled(void) { return !(state.blocked & SV_BLOOD); }
API int scene_enabled(void) { return sv_scene_enabled(&state); }
API void second_input(void) { sv_second_input(&state); }
API void fuse(float threshold) { sv_fuse(&state, threshold); }
API void blood_input(void) { sv_blood_input(&state); }
API int blood_detect(void) { return sv_blood_detect(&state); }
API void blood_crop(int i) { sv_blood_crop(&state, i); }
API int blood_finish(int count, int i) { return sv_blood_finish(&state, count, i); }
API int decode(float threshold, int strict) { return sv_decode(&state, threshold, strict); }
API void crop(int i) { sv_crop(&state, i); }
API void classify(int i) { sv_classify(&state, i); }
API int finish(float padding, int elapsed, int strict)
{
    return sv_finish(&state, padding, elapsed, strict);
}
API int rating_input(int i, int strict) { return sv_rating_input(&state, i, strict); }
API void rate(int i) { sv_rate(&state, i); }
API void reset_tracks(void) { sv_reset(&state); }
API void scene_input(void) { sv_scene_input(&state); }
API int scene_check(void) { return sv_scene_check(&state); }
API int scene_confirm(void) { return sv_scene_confirm(&state); }
API int scene_rate(void) { return sv_scene_rate(&state); }

API unsigned char *page(void) { return document.rgba; }
API float *text_image(void) { return document.image; }
API float *scores(void) { return document.scores; }
API float *words(void) { return document.words; }
API float *values(void) { return document.values; }
API int private_match(int mode) { return sv_private_match(&document, mode); }
API void private_input(void) { sv_private_input(&document); }
API void private_reset(void) { if (document.mode) sv_private_reset(&document); }
API void lines(int mode) { sv_lines(&document, mode); }
API int batch(void) { return sv_batch(&document); }
API void recognize(void) { sv_recognize(&document); }
API int redact(void) { sv_redact(&document); return document.locks.count; }
API Rect *locks(void) { return document.locks.boxes; }
