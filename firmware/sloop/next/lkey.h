/* SPDX-License-Identifier: GPL-3.0-only */
/* lkey: the KEY layer (spec 10.19 rows 143, 149; docs/mockups/m5-performance.html screen 3; SLOOP SEL, the scale
 * layer, S+K; ui_layers.c:918 layer_screen_draw LY_SCALE), drawn through scr.h at the cells of layout.h (LK_*; the keys
 * of ERASE, LE_*, through keybed.h; the header and the dials of PUNCH, LP_*):
 *   - the piano rows on every track (row 149), each key from its code (SLV_KEY, SLS_KEYC in the TXT bytes, at the
 *     octave of the last key event): the root a green tile with black text, a key in the scale white text, out of it
 *     G3 (SLOOP G2, too dim on the KS3), a silent key -; its note, or in chord mode the chord it plays with M (a
 *     minor third) or 5 (POWER);
 *   - the header: KEY at 2 x in green, the sub line KEY: the root and the scale of the song (SLV_KEY values 4 and 1),
 *     and the chord of a synth track in chord mode (KEY: D MIN  TRIAD), the transport, bar.beat, the tempo, the
 *     track;
 *   - the dials CHORD, SCALE, KEYS, TRANSP (values 0..3; the names of SLOOP params.c N_CHORD, N_SCALE, N_QUANT by
 *     gen_ids, SL_IDS_KEY), label and value in the white frame; the drum track SCALE alone, the others blank (SLOOP
 *     blanks them, and the Pi refuses them there);
 *   - the key-help line.
 * Its keys go to the Pi as key events with SLK_L_SCALE (the piano rows: keys.h lmap, keys_flags), sent by the ISR
 * (keys_layer KL_NOTES): a key sets the root, so the layer sends nothing for them. Its own keys (lkey_tab_key):
 *   UP / DOWN walk the dials and LEFT / RIGHT turn them through vals.h, SLC_PARAM SL_P_CHORD, SL_P_SCALE (the Pi sets
 *       every synth track), SL_P_QUANT, SL_P_TRANS of the selected track; the drum track SCALE only;
 *   S+K or BREAK: app_screen steps_from (steps.h), the screen the layers were opened from;
 *   another S+ layer key: 0, main opens that layer over this one (they replace each other: cards.h
 *       SCREEN_IS_LAYER);
 *   1 and 0: 0, main changes the octave (the Pi sends the codes of the keys again);
 *   SPACE, ENTER, S+1..4, EDIT and the rest: 0, main.
 *
 * Text styles and tiles: those of the layers (lpunch.h lp_full, keybed.h). Every part is drawn through
 * scr_tiles_diff, so a frame writes only the cells that changed.
 *
 * The code and rodata are in the screen bank SB_SONG (screens.h, bank 30), its variables in kb_ram (keybed.h); main
 * maps the bank before every call here. Portable C: built by z88dk for the app and by cc for the host tests
 * (tests/test_lkey.c, tests/test_screens.c). No apostrophes in this file (z88dk pragma pre-pass). */
#ifndef SLOOP_LKEY_H
#define SLOOP_LKEY_H
#include <stdint.h>
#include "model.h"
#include "keys.h"

/* S+K (ACT_LAYER with LET_K): app_screen becomes SCREEN_KEY, steps_from (steps.h) the screen before (not another
 * layer: then it stays). Main sends SLC_VIEW at the switch, sets the keys (keys_layer, keys_apply_track) and draws
 * the layer in full. */
void lkey_open(void);

/* Its row of screen_tab (screens.h): the draw once per frame while it shows (full: from scratch; v 0 or another
 * view: no state yet, the keys without labels and the values blank), a key first (above: 1 used, 0 main), the layer
 * going (the clear, then scr_styles_m2) */
void lkey_tab_draw(const sl_view_t *v, sl_diff_t diff, uint8_t full);
uint8_t lkey_tab_key(act_t a, uint8_t rep);
void lkey_leave(void);

/* A message on the key-help line for 1.5 s (0 takes it away) */
void lkey_help(const char *msg);

#endif
