/* SPDX-License-Identifier: GPL-3.0-only */
/* dials: the four TRACKS dials (spec 10.2/10.3), the sound and the tempo, as changes waiting to go to the engine.
 * A step adds to a pending delta; dials_flush sends one "add" command per delta and clears it only when the
 * command went out, so steps made while the command ring is full add up and go out later as one command.
 * Portable C: built by z88dk for the app and by cc for the host test (tests/test_dials.c). No apostrophes in
 * this file (z88dk pragma pre-pass). */
#ifndef SLOOP_DIALS_H
#define SLOOP_DIALS_H
#include <stdint.h>

#define DIAL_SWING 0      /* SL_G_SWING, global */
#define DIAL_LEVEL 1      /* SL_P_LEVEL of the selected track */
#define DIAL_STEPS 2      /* SL_P_SLEN of the selected track */
#define DIAL_PAN   3      /* SL_P_PAN of the selected track */
#define DIAL_N     4

typedef struct {
    uint8_t sel;          /* the selected dial (the white frame), DIAL_* */
    int16_t pend[4];      /* per dial: the change not sent yet */
    int16_t snd_pend;     /* sound steps of the selected track not sent yet (SLC_SOUND add, which wraps) */
    int16_t bpm_pend;     /* tempo steps not sent yet (SLC_GLOBAL add SL_G_BPM) */
} dials_t;

/* cr_send, or a test double: nonzero when the command went out */
typedef uint8_t (*dials_send_t)(uint8_t op, const uint8_t *a5);

/* Adds delta to the selected dial. */
void dials_step(dials_t *d, int8_t delta);

/* ACT_DIAL_PREV (dir -1) / ACT_DIAL_NEXT (+1): the previous or next dial, wrapping round the four. */
void dials_select(dials_t *d, int8_t dir);

/* Sends, in this order, one command per pending delta: SWING as SLC_GLOBAL {SL_G_SWING, add, delta}; LEVEL,
 * STEPS, PAN as SLC_PARAM {track, id, add, delta}; the sound as SLC_SOUND {track, add, delta}; the tempo as
 * SLC_GLOBAL {SL_G_BPM, add, delta}. A delta is cleared only when send returned nonzero; the first refusal ends
 * the flush (the ring is full). Returns the number of commands sent. */
uint8_t dials_flush(dials_t *d, uint8_t track, dials_send_t send);

/* The selected track changes from old: what is pending for old (LEVEL, STEPS, PAN, the sound) is sent for it, and
 * what could not go is dropped, so it never lands on the new track. SWING and the tempo stay pending. */
void dials_track_change(dials_t *d, uint8_t old, dials_send_t send);

#endif
