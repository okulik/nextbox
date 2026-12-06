/* SPDX-License-Identifier: GPL-3.0-only */
/* The SLOOP command set: the ops the Next app puts on the SLNX command ring (platform proto/slnx.h) and the engine
 * answers through its command hook. Shared by the Z80 app (z88dk) and the Pi engine: plain C, no includes, and no
 * apostrophes anywhere in this file.
 *
 * Each entry is seq, op, a0..a4, sum; the arguments below are the bytes a0..a4. An i16 is two argument bytes,
 * little-endian (low byte first). A track, a mode or an id out of range is answered SLNX_RS_BADARG and changes
 * nothing. Ids are SLOOP ids (sloop_ids.h); only the ids sloop_ids.h names are taken (a whitelist).
 *
 *   SLC_TRANSPORT  a0: SLC_TR_STOP, SLC_TR_PLAY or SLC_TR_TOGGLE.
 *   SLC_SELECT     a0: track 0..3; a1 is ignored. The solos stay as they are (SLC_SOLO sets them). Recording
 *                  follows the track selected (SLOOP rec_follow); another track lets go of the held steps and
 *                  erase keys.
 *   SLC_GLOBAL     a0: id (SL_G_*); a1: mode; a2..a3: i16 value. Clamped to the range of the id.
 *   SLC_PARAM      a0: track 0..3; a1: id (SL_P_*); a2: mode; a3..a4: i16 value. Clamped to the range of the id.
 *   SLC_SOUND      a0: track 0..3; a1: mode; a2..a3: i16 value. Tracks 0..2: a preset bank row (sloop_bank.h,
 *                  0..SLB_N-1); track 3: a drum kit (0..SL_NKITS-1). SET takes a row or kit in range, ADD wraps.
 *   SLC_NEW        no arguments: a new project (SLOOP TOOLS > NEW).
 *   SLC_SOLO       a0: the soloed tracks, bit k = track k (bits 4..7 zero).
 *   SLC_VIEW       a0: the screen the app shows (SLV_*); a1: the DRUMS group (SLV_D_*, 0 on the other screens).
 *                  Another screen lets go of the held steps and erase keys and opens a new undo session for the
 *                  layer edits (one opening of a layer is one undo). The state block echoes it (SLS_VIEW).
 *   SLC_REC        a0: SLR_TOGGLE (the REC key: arm when stopped, record at once when playing, off again),
 *                  SLR_CLOSE (close the free take: the loop and its tempo), SLR_DROP (drop the free take).
 *                  SLR_CLOSE and SLR_DROP do nothing while no free take runs; SLR_TOGGLE does nothing while one runs.
 *   SLC_EDIT       a0: a field (SLE_*); a1: mode; a2..a3: i16 value. On the selected track. A field that does not
 *                  apply now (the REC fields while REC is not armed and waiting, the NOTES fields off
 *                  SLV_NOTES) changes nothing.
 *   SLC_UNDO       a0: 0 undo, 1 redo (one level, as SLOOP has).
 *   SLC_CLEAR      a0: track 0..3. Clears its pattern; undo brings it back.
 *   SLC_STEP       a0: step 0..63 of the selected track; a1: 1 down, 0 up (a step key of the SEQ layer, SLOOP
 *                  step_down / step_up). Down on an empty step sets it (synth: the pen, the notes played last;
 *                  drums: the pen lane at NORM); down on a set step marks it to clear when it goes up, unless an
 *                  edit touches it while held. Up to 4 steps are held at once (a fifth down does nothing). A step
 *                  at or past the track length is answered SLNX_RS_BADARG. Only on SLV_STEPS: on another screen
 *                  it does nothing.
 * Messages (SLOOP words, in the state block) say what an op did: UNDO, NOTHING TO UNDO, REC OFF, TRACK 2 CLEARED. */
#ifndef SLOOP_CMD_H
#define SLOOP_CMD_H

#define SLC_TRANSPORT 0x10
#define SLC_SELECT    0x11
#define SLC_GLOBAL    0x12
#define SLC_PARAM     0x13
#define SLC_SOUND     0x14
#define SLC_NEW       0x15
#define SLC_SOLO      0x16
#define SLC_VIEW      0x17
#define SLC_REC       0x18
#define SLC_EDIT      0x19
#define SLC_UNDO      0x1A
#define SLC_CLEAR     0x1B
#define SLC_STEP      0x1C

#define SLC_TR_STOP   0
#define SLC_TR_PLAY   1
#define SLC_TR_TOGGLE 2

#define SLC_MODE_SET  0   /* the value */
#define SLC_MODE_ADD  1   /* the current value plus the value */

/* SLC_VIEW screens */
#define SLV_TRACKS    0   /* TRACKS (and the visualiser) */
#define SLV_CARDS     1   /* a page screen of cards (GLO, PRESETS) */
#define SLV_REC       2   /* REC READY, COUNT-IN, FREE TAKE */
#define SLV_STEPS     3   /* the SEQ layer */
#define SLV_NOTES     4   /* SEQ NOTES */
#define SLV_DRUMS     5   /* DRUMS */
#define SLV_ERASE     6   /* the ERASE layer */
#define SLV_N         7
/* SLC_VIEW DRUMS groups */
#define SLV_D_GRID    0
#define SLV_D_KIT     1
#define SLV_D_SOUND   2

/* SLC_REC */
#define SLR_TOGGLE    0
#define SLR_CLOSE     1
#define SLR_DROP      2

/* SLC_EDIT fields. The REC screen (SLOOP rec_knobs): with SLC_MODE_ADD only the sign counts, one choice per op.
 *   SLE_REC_MODE   0 FREE (a free take), 1 TEMPO. Only in an empty project.
 *   SLE_REC_LEN    the length of the selected track: 16, 32 or 64 steps. Not with MODE FREE in an empty project.
 *   SLE_REC_START  0 NOTE (the first note starts the loop), 1 COUNT (PLAY counts in one bar). Not with MODE FREE
 *                  in an empty project (a free take makes its own length and starts on its first note).
 *   SLE_REC_QUANT  1 ON, 0 OFF (the timing kept as nudges). */
#define SLE_REC_MODE  0
#define SLE_REC_LEN   1
#define SLE_REC_START 2
#define SLE_REC_QUANT 3
/* SLC_EDIT fields of the SEQ layer (SLOOP ui_layers.c). SET takes a value in range (else SLNX_RS_BADARG); ADD moves
 * by the value, clamped (VEL and the lock value accelerate as a fast knob turn does).
 *   SLE_PEN        no step needed: the note a tap sets (synth, 0..127), the pen lane (drums, 0..15).
 * The held fields act on every step held and are answered SLNX_RS_BADARG while no step is held. An edit keeps the
 * steps when they go up.
 *   SLE_H_NOTE     synth: every note of the steps (SET: the first note to the value); drums: the pen lane.
 *   SLE_H_VEL      synth: the velocity 1..127; drums: the pen lane level 0 GHOST, 1 SOFT, 2 NORM, 3 HARD.
 *   SLE_H_RAT      the ratchet 0..3 (x1..x4).
 *   SLE_H_NUDGE    the nudge -32..31 (1/64 of a step).
 *   SLE_H_LOCKPAR  the parameter a lock sets: ADD walks the lockable ones (one per unit), SET takes an id.
 *   SLE_H_LOCKVAL  the lock of that parameter on the steps (made at the track value, then moved).
 *   SLE_H_FILL     the fill condition 0 NORMAL, 1 FILL ONLY, 2 NO FILL; ADD steps round by the sign.
 *   SLE_H_CLEAR    the mode and value are ignored: the nudge, the locks and the fill condition of the steps go. */
#define SLE_PEN       4
#define SLE_H_NOTE    5
#define SLE_H_VEL     6
#define SLE_H_RAT     7
#define SLE_H_NUDGE   8
#define SLE_H_LOCKPAR 9
#define SLE_H_LOCKVAL 10
#define SLE_H_FILL    11
#define SLE_H_CLEAR   12
/* SLC_EDIT fields of SEQ > NOTES (SLOOP ui.c, ui_input.c step_edit and the note sheet), on the note under edit: the
 * cursor step, note k of its chord. Synth tracks only: on the drum track each is answered SLNX_RS_BADARG. A value
 * out of range is SLNX_RS_BADARG too; otherwise, while the applied view is not SLV_NOTES, they change nothing.
 *   SLE_N_CURSOR   ADD walks the notes (a chord note by note, the empty steps; the TIEs of a note are its length,
 *                  not stops), wrapping in the pattern; SET puts the cursor on a step 0..length-1 (note 0).
 *   SLE_N_PITCH    the pitch 1..127 (ADD clamps). An empty step gets the note played last (SET: the value).
 *   SLE_N_LEN      the steps the note sounds, 1..64 (POLY: on under later notes). Messages END OF PATTERN,
 *                  NOTE AHEAD, STEP FULL: 4 NOTES, MONO: SET VOICE POLY when it cannot go longer.
 *   SLE_N_FORCE    0 GHOST, 1 SOFT, 2 NORM, 3 HARD, 4 ACC (the step accent); ADD one choice by the sign.
 *   SLE_N_SLIDE    0 off, 1 on (ADD: on by a plus, off by a minus).
 *   SLE_N_NUDGE    the nudge of the step, -32..31.
 *   SLE_N_FILL     the fill condition 0 NORMAL, 1 FILL ONLY, 2 NO FILL (ADD by the sign, no wrap).
 *   SLE_N_MOVE     the value -1 or 1 (else SLNX_RS_BADARG): the note, its TIEs, nudge, fill and locks a step back or
 *                  on, the cursor with it. Messages NO ROOM, NO NOTE.
 *   SLE_N_COPY     the mode and value are ignored: the note copied to just after it, the cursor on the copy (COPIED).
 *   SLE_N_DELETE   the mode and value are ignored: the note under edit deleted (a chord: that note), one undo
 *                  (NOTE DELETED, NO NOTE).
 * While SLV_NOTES is applied and nothing is armed or recording, the notes played on the selected track also write
 * the cursor step (POLY up to 4, MONO the last one, the chord in chord mode); letting all go moves the cursor on.
 * Each step entered is one undo. */
#define SLE_N_CURSOR  13
#define SLE_N_PITCH   14
#define SLE_N_LEN     15
#define SLE_N_FORCE   16
#define SLE_N_SLIDE   17
#define SLE_N_NUDGE   18
#define SLE_N_FILL    19
#define SLE_N_MOVE    20
#define SLE_N_COPY    21
#define SLE_N_DELETE  22

#define SLC_NTRACKS   4   /* tracks 0..2 synth, 3 drums */
#define SLC_DRUMS     3

#endif
