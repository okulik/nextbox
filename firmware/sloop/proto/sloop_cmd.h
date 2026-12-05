/* SPDX-License-Identifier: GPL-3.0-only */
/* The SLOOP command set: the ops the Next app puts on the SLNX command ring (platform proto/slnx.h) and the engine
 * answers through its command hook. Shared by the Z80 app (z88dk) and the Pi engine: plain C, no includes, and no
 * apostrophes anywhere in this file.
 *
 * Each entry is seq, op, a0..a4, sum; the arguments below are the bytes a0..a4. An i16 is two argument bytes,
 * little-endian (low byte first). A track, a mode or an id out of range is answered SLNX_RS_BADARG and changes
 * nothing. Ids are SLOOP ids (sloop_ids.h); milestone 2 takes only the ids sloop_ids.h names (a whitelist).
 *
 *   SLC_TRANSPORT  a0: SLC_TR_STOP, SLC_TR_PLAY or SLC_TR_TOGGLE.
 *   SLC_SELECT     a0: track 0..3; a1: solo 0/1 (1 solos the track a0 alone, 0 clears every solo).
 *   SLC_GLOBAL     a0: id (SL_G_*); a1: mode; a2..a3: i16 value. Clamped to the range of the id.
 *   SLC_PARAM      a0: track 0..3; a1: id (SL_P_*); a2: mode; a3..a4: i16 value. Clamped to the range of the id.
 *   SLC_SOUND      a0: track 0..3; a1: mode; a2..a3: i16 value. Tracks 0..2: a preset bank row (sloop_bank.h,
 *                  0..SLB_N-1); track 3: a drum kit (0..SL_NKITS-1). SET takes a row or kit in range, ADD wraps.
 *   SLC_NEW        no arguments: a new project (SLOOP TOOLS > NEW). */
#ifndef SLOOP_CMD_H
#define SLOOP_CMD_H

#define SLC_TRANSPORT 0x10
#define SLC_SELECT    0x11
#define SLC_GLOBAL    0x12
#define SLC_PARAM     0x13
#define SLC_SOUND     0x14
#define SLC_NEW       0x15

#define SLC_TR_STOP   0
#define SLC_TR_PLAY   1
#define SLC_TR_TOGGLE 2

#define SLC_MODE_SET  0   /* the value */
#define SLC_MODE_ADD  1   /* the current value plus the value */

#define SLC_NTRACKS   4   /* tracks 0..2 synth, 3 drums */
#define SLC_DRUMS     3

#endif
