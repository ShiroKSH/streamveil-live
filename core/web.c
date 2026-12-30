#include "privacy.h"

#define API __attribute__((visibility("default")))

static Veil state;
static View layout;
static Privacy document, upper;
static Privacy *ocr = &document;
static Header header;
static Locks merged;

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
API int scene_needed(int masks) { return sv_scene_needed(&state, masks); }
API int detail_input(int i) { return sv_detail_input(&state, i); }
API int combine(int n, int decision, int ms)
{
    int cues = header.count && upper.cues > document.cues ? upper.cues : document.cues;
    return sv_combine(&state, n, decision, ms, cues);
}
API int broad(void) { return state.broad; }
API void second_input(void) { sv_second_input(&state); }
API void fuse(float threshold) { sv_fuse(&state, threshold); }
API void blood_input(void) { sv_blood_input(&state); }
API int blood_detect(void) { return sv_blood_detect(&state); }
API void blood_crop(int i) { sv_blood_crop(&state, i); }
API int blood_finish(int count, int i) { return sv_blood_finish(&state, count, i); }
API int decode(float threshold, int strict) { return sv_decode(&state, threshold, strict); }
API void crop(int i) { sv_crop(&state, i); }
API void classify(int i) { sv_classify(&state, i); }
API int people_input(int i, int strict) { return sv_people_input(&state, i, strict); }
API void people_check(int i) { sv_people_check(&state, i); }
API int finish(float padding, int elapsed, int strict)
{
    return sv_finish(&state, padding, elapsed, strict);
}
API int rating_input(int i, int strict) { return sv_rating_input(&state, i, strict); }
API void rate(int i) { sv_rate(&state, i); }
API void reset_tracks(void) { sv_reset(&state); }
API void scene_input(void)
{
    state.detail_rgba = document.mode ? document.rgba : 0;
    sv_scene_input(&state);
}
API int scene_check(void) { return sv_scene_check(&state); }
API int scene_confirm(void) { return sv_scene_confirm(&state); }
API int scene_rate(void) { return sv_scene_rate(&state); }

API Header *header_plan(int w, int h, int mode)
{
    header = sv_header(w, h, mode);
    if (!header.count && upper.mode) sv_private_reset(&upper);
    return &header;
}
API void select_header(int enabled) { ocr = enabled ? &upper : &document; }
API int merge_locks(void)
{
    merged = document.locks;
    sv_header_locks(&header, &upper.locks, &merged);
    return merged.count;
}
API Rect *merged_locks(void) { return merged.boxes; }
API unsigned char *page(void) { return ocr->rgba; }
API float *text_image(void) { return ocr->image; }
API float *scores(void) { return ocr->scores; }
API float *words(void) { return ocr->words; }
API float *values(void) { return ocr->values; }
API int private_match(int mode) { return sv_private_match(ocr, mode); }
API void private_input(void) { sv_private_input(ocr); }
API void private_reset(void) { if (ocr->mode) sv_private_reset(ocr); }
API void lines(int mode) { sv_lines(ocr, mode); }
API int batch(void) { return sv_batch(ocr); }
API void recognize(void) { sv_recognize(ocr); }
API int redact(void) { sv_redact(ocr); return ocr->locks.count; }
API Rect *locks(void) { return ocr->locks.boxes; }
