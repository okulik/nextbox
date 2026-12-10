/* SPDX-License-Identifier: GPL-3.0-only */
/* lkey: the KEY layer (spec 10.19, SLOOP SEL, the scale layer; S+K). Plan 5a T6: a stub, which clears the screen and
 * draws its title and its key-help line; T8 draws the layer. Its keys go to the Pi as key events with SLK_L_SCALE (the
 * piano rows on every track: keys.h lmap, keys_flags), sent by the ISR (keys_layer KL_NOTES), so the layer sends
 * nothing for them. Its own keys (lkey_tab_key):
 *   UP, DOWN, LEFT, RIGHT: nothing (the layer owns the knobs; its dials come with T8);
 *   S+K or BREAK: app_screen steps_from (steps.h), the screen the layers were opened from;
 *   another S+ layer key: 0, main opens that layer over this one (they replace each other: cards.h
 *       SCREEN_IS_LAYER);
 *   SPACE, ENTER, S+1..4, EDIT and the rest: 0, main.
 *
 * The code and rodata are in the screen bank SB_SONG (screens.h, bank 30); main maps it before every call here.
 * Portable C: built by z88dk for the app and by cc for the host test (tests/test_screens.c). No apostrophes in this
 * file (z88dk pragma pre-pass). */
#ifndef SLOOP_LKEY_H
#define SLOOP_LKEY_H
#include <stdint.h>
#include "model.h"
#include "keys.h"

/* S+K (ACT_LAYER with LET_K): app_screen becomes SCREEN_KEY, steps_from (steps.h) the screen before (not another
 * layer: then it stays). Main sends SLC_VIEW at the switch, sets the keys (keys_layer, keys_apply_track) and draws
 * the layer in full. */
void lkey_open(void);

/* Its row of screen_tab (screens.h): the draw once per frame while it shows (full: the clear, the title, the help
 * line; else nothing), a key first (above: 1 used, 0 main), the layer going (the clear) */
void lkey_tab_draw(const sl_view_t *v, sl_diff_t diff, uint8_t full);
uint8_t lkey_tab_key(act_t a, uint8_t rep);
void lkey_leave(void);

/* The key-help line: msg (NOT YET, NO PI, a message), or the keys of the layer for 0 */
void lkey_help(const char *msg);

#endif
