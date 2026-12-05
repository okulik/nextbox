/* SPDX-License-Identifier: GPL-3.0-only */
/* The SLOOP state block: what the Pi engine writes into the SLNX state block (platform proto/slnx.h) once per
 * period and the Next app copies. Shared by the Z80 app (z88dk) and the Pi engine: plain C, no includes, and no
 * apostrophes anywhere in this file.
 *
 * Layout version SLS_VER, SLS_LEN bytes, multi-byte fields little-endian. A 16-byte header, then four tracks of
 * 24 bytes at SLS_TRK(k). Bytes marked zero are written as zero. */
#ifndef SLOOP_STATE_H
#define SLOOP_STATE_H

#define SLS_VER     1
#define SLS_LEN     112

/* header */
#define SLS_FLAGS   0      /* u8: SLS_F_* */
#define SLS_F_PLAYING 0x01
#define SLS_SEL     1      /* u8: the selected track 0..3 */
#define SLS_SOLO    2      /* u8: the soloed tracks, bit k = track k */
#define SLS_CLICK   3      /* u8: G_CLOCK */
#define SLS_BPM     4      /* i16 */
#define SLS_SWING   6      /* i16 */
#define SLS_TUNE    8      /* i16 */
#define SLS_HDR_LEN 16     /* 10..15 zero */

/* track k, offsets from SLS_TRK(k) */
#define SLS_TRK_LEN 24
#define SLS_TRK(k)  (SLS_HDR_LEN + SLS_TRK_LEN * (k))
#define SLS_T_ENGINE 0     /* u8: the engine (sl_engine_name), SLS_ENGINE_DRUMS for track 3 */
#define SLS_T_FLAGS  1     /* u8: SLS_TF_* */
#define SLS_TF_MUTE  0x01
#define SLS_TF_STEPS 0x02  /* the pattern has a step on */
#define SLS_T_SOUND  2     /* u16: tracks 0..2 the bank row (sloop_bank.h) or SLS_SOUND_NONE; track 3 the kit */
#define SLS_T_LEVEL  4     /* i16 */
#define SLS_T_PAN    6     /* i16 */
#define SLS_T_SLEN   8     /* i16: the pattern length in steps */
#define SLS_T_POS    10    /* i8: the step playing, -1 when stopped; 11..15 zero */
#define SLS_T_OCC    16    /* u8[8]: bit j of byte j / 8 (bit j % 8) is set when step j is on */

#define SLS_ENGINE_DRUMS 0xFF
#define SLS_SOUND_NONE   0xFFFF   /* the loaded preset is in no bank row */

#endif
