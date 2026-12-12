/* SPDX-License-Identifier: GPL-3.0-only */
/* model: the SLOOP state block (proto/sloop_state.h, version 5) decoded into a view, and the diff of two
 * views that tells the app which parts of the screen to draw again. Portable C: built by z88dk for the app and by
 * cc for the host test (tests/test_model.c). The code and rodata are in the bank SB_MODEL (screens.h), which main
 * maps to read the state; the views are resident, so main and every screen bank read them. No apostrophes in this
 * file (z88dk pragma pre-pass). */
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
    uint8_t  theme;             /* SLS_THEME (version 5): the HOME COLOR, 0 GREEN .. 4 MONO */
    sl_track_t trk[SL_NTRACKS];
    /* version 2: recording (SLD_REC) */
    uint8_t  rec;               /* SLS_REC: SLS_R_* */
    uint8_t  rec_trk;           /* SLS_REC_TRK */
    uint8_t  rec_beat;          /* SLS_REC_BEAT: the count-in digit, 0 none */
    uint8_t  rec_mode;          /* SLS_REC_MODE */
    uint8_t  rec_start;         /* SLS_REC_START */
    uint8_t  rec_quant;         /* SLS_REC_QUANT */
    uint8_t  ft_secs;           /* SLS_FT_SECS */
    uint8_t  ft_bars;           /* SLS_FT_BARS */
    int16_t  ft_bpm;            /* SLS_FT_BPM */
    /* the message (SLD_MSG) */
    uint8_t  msg_seq;           /* SLS_MSG_SEQ: moves with each message, even the same text again */
    char     msg[SLS_MSG_LEN + 1];   /* SLS_MSG, NUL terminated here */
    /* the edit state of the open screen (SLD_VALS) */
    uint8_t  undo;              /* SLS_UNDO: bit 0 an undo is there, bit 1 a redo */
    uint8_t  view;              /* SLS_VIEW: the screen the Pi applied (SLV_*) */
    uint8_t  vgroup;            /* SLS_VGROUP: its DRUMS group (SLV_D_*) */
    uint8_t  held_n;            /* SLS_HELD_N */
    uint8_t  held_step;         /* SLS_HELD_STEP, 0xFF none */
    uint8_t  er;                /* SLS_ER: SLS_ER_* */
    uint16_t dmute;             /* SLS_DMUTE */
    int16_t  vals[SLS_NVALS];   /* SLS_VAL(i): what they are depends on view (sloop_state.h) */
    char     txt[2][SLS_TXT_LEN + 1];   /* SLS_TXT(i), NUL terminated here */
    /* version 3: the song (SLD_SONG) */
    uint8_t  song;              /* SLS_SONG: SLS_G_* */
    uint8_t  sec_used;          /* SLS_SEC_USED: bit s, section s holds a loop */
    int8_t   sec_live;          /* SLS_SEC_LIVE: the section playing, -1 none */
    int8_t   sec_next;          /* SLS_SEC_NEXT: the section asked for, -1 none */
    uint8_t  chain_n;           /* SLS_CHAIN_N: 0 after a single tap (the Pi reports a chain from 2 taps) */
    uint8_t  chain[8];          /* SLS_CHAIN */
    uint8_t  song_n;            /* SLS_SONG_N: 1..16 */
    uint8_t  song_pos;          /* SLS_SONG_POS: 0xFF when the song does not play */
    uint8_t  song_bar;          /* SLS_SONG_BAR */
    uint8_t  song_cur;          /* SLS_SONG_CUR */
    uint8_t  song_e[16][2];     /* SLS_SONG_E: section, bars */
    /* the counters and the file job (SLD_FILE) */
    uint16_t chg, chg_saved;    /* SLS_CHG, SLS_CHG_SAVED */
    uint16_t cfg_chg, cfg_saved;   /* SLS_CFG_CHG, SLS_CFG_SAVED */
    uint8_t  job;               /* SLS_JOB: SLS_J_* (MADE and TAKEN linger until the next job) */
    uint8_t  job_kind;          /* SLS_JOB_KIND */
    uint8_t  job_res;           /* SLS_JOB_RES: SLF_R_* */
    uint16_t job_chg;           /* SLS_JOB_CHG: keeps the last make counter */
} sl_view_t;

/* The parts of the screen a change touches (sl_diff, and SLD_PAT from al_slots, applink.h). 32 bits: there are
 * more parts than 16. */
typedef uint32_t sl_diff_t;
#define SLD_HEAD     0x01UL                    /* a header field (the theme too) */
#define SLD_TRK(k)   (0x02UL << (k))           /* the text of track k: engine, sound, level, pan, length, mute */
#define SLD_STEPS(k) (0x20UL << (k))           /* the step occupancy of track k */
#define SLD_POS      0x200UL                   /* any playhead */
#define SLD_REC      0x400UL                   /* a recording field: SLS_REC .. SLS_FT_BPM */
#define SLD_MSG      0x800UL                   /* a new message (SLS_MSG_SEQ moved) */
#define SLD_VALS     0x1000UL                  /* the edit state: the values and texts, undo, the view and group, */
                                               /* the held steps, the erase state and the drum mutes */
#define SLD_SONG     0x2000UL                  /* any song field (SLS_SONG .. SLS_SONG_E) */
#define SLD_FILE     0x4000UL                  /* a counter or the file job (SLS_CHG .. SLS_JOB_CHG) */
#define SLD_PAT(k)   (0x10000UL << (k))        /* the pattern copy of track k (PAT(k), shared.h) was taken again: */
                                               /* bits 16..19, so the al_slots bits shift in by whole bytes */
#define SLD_ALL      0xF7FFFUL

/* the song is unsaved while its counter differs from the saved one; the same for the settings */
#define SL_UNSAVED(v)     ((v)->chg != (v)->chg_saved)
#define SL_CFG_UNSAVED(v) ((v)->cfg_chg != (v)->cfg_saved)
#define SL_FRESH(v)       (((v)->song & SLS_G_FRESH) != 0)

/* buf: len bytes of layout version ver (st_read). Returns 1 and fills v, or 0 (v untouched) if ver is not SLS_VER
 * (version 5: a block of an earlier version is refused, the app shows NO PI) or len is less than SLS_LEN. */
uint8_t  sl_decode(const uint8_t *buf, uint16_t len, uint8_t ver, sl_view_t *v);

/* The SLD_* bits of the parts that differ between a and b (0: the same); never SLD_PAT. */
sl_diff_t sl_diff(const sl_view_t *a, const sl_view_t *b);

#endif
