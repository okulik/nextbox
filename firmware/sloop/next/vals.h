/* SPDX-License-Identifier: GPL-3.0-only */
/* vals: the values of a screen (the dials of REC, the SEQ layer, NOTES, DRUMS, ERASE), as a table of what each one
 * is and sends, with the white frame walking round them and the steps coalesced into one command per frame, as
 * dials.h does for TRACKS. The values shown come from the state block (sl_view_t vals, SLS_VALS: what they are
 * depends on the view the Pi applied, so a screen sends SLC_VIEW first: applink.h al_view).
 *
 * Code and rodata in the shared page (shared.h), so main and every screen bank may call it; a vals_t lives in
 * resident memory (main). A table lives in the bank of its screen: vals_set and vals_step read it, so call them
 * with that bank mapped; vals_walk and vals_flush do not read it. Portable C: built by z88dk for the app and by cc
 * for the host test (tests/test_vals.c). No apostrophes in this file (z88dk pragma pre-pass). */
#ifndef SLOOP_VALS_H
#define SLOOP_VALS_H
#include <stdint.h>

/* What a value sends (all with SLC_MODE_ADD and the sum of the steps):
 *   VK_EDIT    SLC_EDIT   {id (SLE_*), mode, value}             on the selected track (the Pi knows it)
 *   VK_PARAM   SLC_PARAM  {track, id (SL_P_*), mode, value}
 *   VK_GLOBAL  SLC_GLOBAL {id (SL_G_*), mode, value}
 *   VK_SOUND   SLC_SOUND  {track, mode, value}                  (id unused)
 *   VK_LOCAL   nothing: the screen handles it (vals_step returns 0) */
#define VK_EDIT   0
#define VK_PARAM  1
#define VK_GLOBAL 2
#define VK_SOUND  3
#define VK_LOCAL  4

/* One value: its kind, its id, where SLS_VALS has it (vi: 0..SLS_NVALS-1), and how the screen shows it (fmt, the
 * screen own codes) */
typedef struct { uint8_t kind, id, vi, fmt; } val_t;

/* cr_send, or a test double: nonzero when the command went out */
typedef uint8_t (*vals_send_t)(uint8_t op, const uint8_t *a5);

typedef struct {
    const val_t *tab;             /* the table of the screen shown */
    uint8_t n;                    /* its values */
    uint8_t sel;                  /* the value in the white frame */
    uint8_t pkind, pid;           /* the value the pending sum was made on */
    int16_t pend;                 /* the steps not sent yet */
} vals_t;

/* The rule (plan 3 T13): every screen with values sets app_vals.tab to its own table on entry, and on any key
 * before its first draw (rec.c, steps.c use_vals); main clears tab at each switch (main.c switched), so a table
 * of the screen before is never stepped on another, even one of another bank.
 *
 * The table of the screen about to show (n values, at least 1): the frame on the first. A sum still pending goes
 * out as made (it keeps its kind and id). */
void vals_set(vals_t *v, const val_t *tab, uint8_t n);

/* ACT_DIAL_PREV (dir -1) / ACT_DIAL_NEXT (+1): the previous or next value, wrapping. */
void vals_walk(vals_t *v, int8_t dir);

/* ACT_DIAL_CHANGE: n steps (+-1, or +-10 with C+, as keys.c gives them, the auto-repeat included) on the framed
 * value, added to the pending sum. Returns 0, and adds nothing, for VK_LOCAL: the screen handles it. A sum still
 * pending for another value (the frame moved within the frame) goes out first, as made (vals_flush with track and
 * send); if the ring refuses it, it stays pending and these n steps are dropped. */
uint8_t vals_step(vals_t *v, int8_t n, uint8_t track, vals_send_t send);

/* Once per frame: the pending sum as one command (VK_PARAM and VK_SOUND for track), cleared only when send took
 * it, so steps made while the ring is full go out later as one. Returns 1 if a command went. */
uint8_t vals_flush(vals_t *v, uint8_t track, vals_send_t send);

#endif
