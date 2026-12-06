/* SPDX-License-Identifier: GPL-3.0-only */
/* The SLOOP pattern image: one track pattern, as the Pi engine writes it into bulk slot k (k = 0..3, the track)
 * and the Next app copies into its shared page. Shared by the Z80 app (z88dk) and the Pi engine: plain C, no
 * includes, and no apostrophes anywhere in this file.
 *
 * Layout version SLP_VER, SLP_IMAGE_LEN bytes, multi-byte fields little-endian. A 16-byte header, then SLOOP
 * arrays as they lie in its track_t (firmware/src/core.h). Bytes marked zero are written as zero. */
#ifndef SLOOP_PATTERN_H
#define SLOOP_PATTERN_H

#define SLP_VER       1
#define SLP_IMAGE_LEN 864
#define SLP_IMAGE_MAX 1024      /* the Next app keeps a copy of each image in 1,024 bytes */

/* header */
#define SLP_TRACK     0         /* u8: the track 0..3 */
#define SLP_FLAGS     1         /* u8: bit 0 (SLP_F_DRUMS) set on the drum track */
#define SLP_F_DRUMS   0x01
#define SLP_LEN       2         /* u8: the pattern length in steps (P_SLEN) */
#define SLP_DIV       3         /* u8: the step division (P_SDIV) */
#define SLP_SWING     4         /* u8: P_SSWING */
#define SLP_GATE      5         /* u8: P_SGATE */
#define SLP_POLY      6         /* u8: 1 when the voice mode is POLY (a step holds up to 4 notes) */
#define SLP_LASTNOTE  7         /* u8: the first note of the last step holding a note, 0 = none (a synth track) */
#define SLP_DMUTE     8         /* u16: the drum lanes muted, bit k = lane k (the drum track; 0 on a synth track) */
#define SLP_HDR_LEN   16        /* 10..15 zero */

/* the arrays, at these offsets from the start of the image */
#define SLP_STEPS     16        /* 64 steps of 10 bytes: step_t on a synth track, dstep_t on the drum track */
#define SLP_STEP_LEN  10
#define SLP_NSTEP     64
#define SLP_MICRO     656       /* 64 x i8: each step nudge, -32..31 (1/64 of a step) */
#define SLP_LOCKS     720       /* 24 x 4 bytes: step u8 (0xFF = a free slot), param u8, value i16 */
#define SLP_NLOCK     24
#define SLP_LOCK_FREE 0xFF
#define SLP_FILL      816       /* 16 bytes: each step condition, 2 bits (step j: byte j / 4, bits 2 (j % 4)..) */
#define SLP_TUNE      832       /* 16 x i8: the drum lane tunes (zero on a synth track) */
#define SLP_DECAY     848       /* 16 x i8: the drum lane decays (zero on a synth track) */

/* step_t (a synth track step), offsets from the step start; copied from SLOOP core.h */
#define SLP_S_NOTE    0         /* u8 x 4: up to 4 notes (POLY) */
#define SLP_S_N       4         /* u8: notes in use, 0 = empty */
#define SLP_S_TIME    5         /* u8: ST_NOTE 0, ST_TIE 1, ST_REST 2 */
#define SLP_S_FLAGS   6         /* u8: SF_ACCENT 1, SF_SLIDE 2; bits 3..6 SF_CONT(k): note k goes on from the step */
                                /* before; bit 7 SF_LEG: played legato */
#define SLP_S_VEL     7         /* u8 */
#define SLP_S_LVL     8         /* u8: 2 bits per note (note k: bits 2k..2k+1): LV_* */
#define SLP_S_RAT     9         /* u8: 2 bits per note: the hits it plays in its step - 1 (ratchet x1..x4) */
#define SLP_ST_NOTE   0
#define SLP_ST_TIE    1
#define SLP_ST_REST   2
#define SLP_SF_ACCENT 0x01
#define SLP_SF_SLIDE  0x02
#define SLP_SF_LEG    0x80

/* dstep_t (a drum track step), offsets from the step start; copied from SLOOP core.h */
#define SLP_D_ON      0         /* u8 x 2: a bit per lane (lane k: byte k / 8, bit k % 8) */
#define SLP_D_LVL     2         /* u8 x 4: 2 bits per lane (lane k: byte k / 4, bits 2 (k % 4)..): LV_* */
#define SLP_D_RAT     6         /* u8 x 4: 2 bits per lane: ratchet, as SLP_S_RAT */

/* the dynamics of a note or a drum hit (2 bits each) */
#define SLP_LV_NORM   0
#define SLP_LV_GHOST  1
#define SLP_LV_SOFT   2
#define SLP_LV_HARD   3

/* the fill condition of a step (2 bits): plays always, only during a fill, never during one */
#define SLP_FC_NORM   0
#define SLP_FC_FILL   1
#define SLP_FC_NOFILL 2

#endif
