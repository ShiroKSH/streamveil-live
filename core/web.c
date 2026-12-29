#include "veil.h"

#define API __attribute__((visibility("default")))

static Veil state;
static View layout;

API unsigned char *pixels(void) { return state.rgba; }
API float *image(void) { return state.image; }
API float *predictions(void) { return state.predictions; }
API float *patch(void) { return state.patch; }
API float *logits(void) { return state.logits; }
API Rect *masks(void) { return state.masks; }
API View *view(int w, int h)
{
    layout = sv_view(w, h);
    return &layout;
}
API void prepare(int elapsed) { sv_prepare(&state, layout, elapsed); }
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
