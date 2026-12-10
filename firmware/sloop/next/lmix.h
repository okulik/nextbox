/* SPDX-License-Identifier: GPL-3.0-only */
/* lmix: the MIX layer (spec 10.19 row 143; docs/mockups/m5-performance.html screen 4; SLOOP GLO, S+G;
 * ui_layers.c:961 layer_screen_draw LY_MIX), drawn through scr.h at the cells of layout.h (LP_*) with the helpers of
 * lpunch.c (lpunch.h):
 *   - SLOOP tiles on the 4 x 4 block: 1-4 MUTE 1-4 in the track colours (G2 when muted: SLS_TF_MUTE of the track),
 *     Q W E R SOLO 1-4 (white when on, from the solos of the state, else the band of the track), A FILL (white
 *     while a fill plays), S BAR (white while the fill bar plays, a white band while the next bar is armed: the
 *     fills, SLV_MIX value 4, SLS_MF_*), C TAP> (pointing at V), V the tempo (white on the beat: value 5), the rest
 *     blank with their key letters;
 *   - the header: MIX at 2 x, MUTE  SOLO  FILL  TAP, the transport, bar.beat, the tempo, the track;
 *   - the dials 1-4: the levels of the four tracks as SLOOP shows them, 0..100 (values 0..3);
 *   - the key-help line.
 * Its keys go to the Pi as key events with SLK_L_MIX (the tiles of the 4 x 4 block: keys.h lmap, keys_flags), sent
 * by the ISR (keys_layer KL_NOTES), so the layer sends nothing for them (V taps the tempo on the Pi). Its own keys
 * (lmix_tab_key):
 *   1 and 0 (ACT_OCT_DN, ACT_OCT_UP): nothing (1 is a tile here, and an octave means nothing to a tile);
 *   UP / DOWN walk the dials and LEFT / RIGHT turn them through vals.h, as SLOOP ui_layers.c:565: SLC_PARAM
 *       SL_P_LEVEL of track k for dial k = 0..2, SLC_GLOBAL SL_G_DRLVL for dial 3 (the drum track), each step sent
 *       at once for the track of its dial (a step the full ring refuses is dropped);
 *   S+G or BREAK: app_screen steps_from (steps.h), the screen the layers were opened from;
 *   another S+ layer key: 0, main opens that layer over this one (they replace each other: cards.h
 *       SCREEN_IS_LAYER);
 *   SPACE, ENTER, the tempo, S+1..4, EDIT and the rest: 0, main.
 *
 * Text styles, tiles and the leave: those of lpunch.h (PL_*, LPT_*). The code and rodata are in the screen bank
 * SB_SONG (screens.h, bank 30); main maps it before every call here. Portable C: built by z88dk for the app and by
 * cc for the host tests (tests/test_lmix.c, tests/test_screens.c). No apostrophes in this file (z88dk pragma
 * pre-pass). */
#ifndef SLOOP_LMIX_H
#define SLOOP_LMIX_H
#include <stdint.h>
#include "model.h"
#include "keys.h"

/* S+G (ACT_LAYER with LET_G): app_screen becomes SCREEN_MIX, steps_from (steps.h) the screen before (not another
 * layer: then it stays). Main sends SLC_VIEW at the switch, sets the keys (keys_layer, keys_apply_track) and draws
 * the layer in full. */
void lmix_open(void);

/* Its row of screen_tab (screens.h): the draw once per frame while it shows (full: from scratch; v 0: no state yet,
 * the tiles unlit and the values blank), a key first (above: 1 used, 0 main), the layer going (the clear, then
 * scr_styles_m2) */
void lmix_tab_draw(const sl_view_t *v, sl_diff_t diff, uint8_t full);
uint8_t lmix_tab_key(act_t a, uint8_t rep);
void lmix_leave(void);

/* A message on the key-help line for 1.5 s (0 takes it away) */
void lmix_help(const char *msg);

#endif
