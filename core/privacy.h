#pragma once
#include "veil.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    SV_DOC_W = 1280, SV_DOC_H = 736, SV_DOC_N = SV_DOC_W * SV_DOC_H,
    SV_WORD_W = 320, SV_WORD_H = 48, SV_WORD_N = SV_WORD_W * SV_WORD_H,
    SV_BATCH = 8, SV_STEPS = 40, SV_SYMBOLS = 852,
    SV_LINES = 256, SV_SECRETS = 256,
    SV_PASSWORD = 1, SV_KEYS = 2, SV_IP = 4, SV_EMAIL = 8, SV_PHONE = 16,
    SV_NUMBERS = 32, SV_IDENTITY = 64, SV_PRIVATE = 127, SV_ALL_TEXT = 128, SV_QR = 256,
    SV_HIDE = 1, SV_LABEL = 2
};

typedef struct { Rect boxes[SV_SECRETS]; int count; } Locks;
typedef struct { View crop; int flag, group; } Line;
typedef struct {
    unsigned char rgba[SV_DOC_N * 4];
    unsigned char previous[SV_DOC_N * 4];
    float image[3 * SV_DOC_N];
    float scores[SV_DOC_N];
    int queue[SV_DOC_N];
    float words[SV_BATCH * 3 * SV_WORD_N];
    float values[SV_BATCH * SV_STEPS * SV_SYMBOLS];
    Line current[SV_LINES], cached[SV_LINES];
    int count, cached_count, batch[SV_BATCH], size, cursor, mode, valid;
    Locks locks;
} Privacy;

void sv_private_reset(Privacy *p);
int sv_private_match(const Privacy *p, int mode);
void sv_private_input(Privacy *p);
void sv_lines(Privacy *p, int mode);
int sv_batch(Privacy *p);
void sv_recognize(Privacy *p);
void sv_redact(Privacy *p);
void sv_qr(Privacy *p, Locks *out);
void sv_lock(Locks *locks, Rect area);
int sv_sensitive(const char *text, int length, int mode);

#ifdef __cplusplus
}
#endif
