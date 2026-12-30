#pragma once
#include "veil.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    SV_WORD_W = 320, SV_WORD_H = 48, SV_WORD_N = SV_WORD_W * SV_WORD_H,
    SV_BATCH = 8, SV_STEPS = 40, SV_SYMBOLS = 852,
    SV_LINES = 256, SV_SECRETS = 256,
    SV_PASSWORD = 1, SV_KEYS = 2, SV_IP = 4, SV_EMAIL = 8, SV_PHONE = 16,
    SV_NUMBERS = 32, SV_IDENTITY = 64, SV_PRIVATE = 127, SV_ALL_TEXT = 128, SV_QR = 256,
    SV_SITES = 512, SV_GAMBLING = 1024, SV_WEB = SV_SITES | SV_GAMBLING,
    SV_HEADER = 2048,
    SV_HIDE = 1, SV_LABEL = 2,
    SV_SITE_WORD = 1, SV_SITE_BRAND = 2, SV_SITE_HOST = 4,
    SV_IP_HEAD = 8, SV_IP_TAIL = 16, SV_QUERY = 32, SV_DIGITS = 64,
    SV_DIAL_HEAD = 128, SV_DIAL_TAIL = 256, SV_QUARTET = 512, SV_QUARTETS = 1024
};

typedef struct { Rect boxes[SV_SECRETS]; int count; } Locks;
typedef struct { View src, dst; } Tile;
typedef struct { Tile tiles[3]; int count, w, h; } Header;
// link is the original group plus one for a second read of a URL prefix, otherwise zero.
typedef struct { View crop; int flag, group, cue, link; } Line;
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
    int retries[SV_BATCH], scheduled, processed;
    int cues;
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
int sv_cue(const char *text, int length, int mode);
Header sv_header(int w, int h, int mode);
void sv_header_locks(const Header *header, const Locks *crop, Locks *out);

#ifdef __cplusplus
}
#endif
