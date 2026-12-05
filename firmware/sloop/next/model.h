/* SPDX-License-Identifier: GPL-3.0-only */
/* model: the SLOOP state block (proto/sloop_state.h) decoded into a view, and the diff of two views that tells the
 * app which parts of the screen to draw again. Portable C: built by z88dk for the app and by cc for the host test
 * (tests/test_model.c). No apostrophes in this file (z88dk pragma pre-pass). */
#ifndef SLOOP_MODEL_H
#define SLOOP_MODEL_H
#include <stdint.h>
#include "../proto/sloop_state.h"

#define SL_NTRACKS 4

/* One track, the fields of SLS_T_* */
typedef struct {
    uint8_t  engine;            /* SLS_T_ENGINE: sl_engine_name index, SLS_ENGINE_DRUMS for track 3 */
    uint8_t  flags;             /* SLS_T_FLAGS: SLS_TF_* */
    uint16_t sound;             /* SLS_T_SOUND: bank row or kit, SLS_SOUND_NONE */
    int16_t  level;             /* SLS_T_LEVEL */
    int16_t  pan;               /* SLS_T_PAN */
    int16_t  slen;              /* SLS_T_SLEN */
    int8_t   pos;               /* SLS_T_POS: -1 when stopped */
    uint8_t  occ[8];            /* SLS_T_OCC: bit j % 8 of occ[j / 8] = step j on */
} sl_track_t;

/* The header, the fields of SLS_*, and the four tracks */
typedef struct {
    uint8_t  flags;             /* SLS_FLAGS: SLS_F_* */
    uint8_t  sel;               /* SLS_SEL */
    uint8_t  solo;              /* SLS_SOLO */
    uint8_t  click;             /* SLS_CLICK */
    int16_t  bpm;               /* SLS_BPM */
    int16_t  swing;             /* SLS_SWING */
    int16_t  tune;              /* SLS_TUNE */
    sl_track_t trk[SL_NTRACKS];
} sl_view_t;

/* The parts of the screen a change touches (sl_diff) */
#define SLD_HEAD     0x01                      /* a header field */
#define SLD_TRK(k)   (0x02 << (k))             /* the text of track k: engine, sound, level, pan, length, mute */
#define SLD_STEPS(k) (0x20 << (k))             /* the step occupancy of track k */
#define SLD_POS      0x200                     /* any playhead */
#define SLD_ALL      0x3FF

/* buf: len bytes of layout version ver (st_read). Returns 1 and fills v, or 0 (v untouched) if ver is not SLS_VER
 * or len is less than SLS_LEN. */
uint8_t  sl_decode(const uint8_t *buf, uint16_t len, uint8_t ver, sl_view_t *v);

/* The SLD_* bits of the parts that differ between a and b (0: the same). */
uint16_t sl_diff(const sl_view_t *a, const sl_view_t *b);

#endif
