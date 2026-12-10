/* SPDX-License-Identifier: GPL-3.0-only */
/* lroll: the ROLL layer (spec 10.19 row 143; docs/mockups/m5-performance.html screen 2; SLOOP ARP, S+A), drawn
 * through scr.h at the cells of layout.h (LK_*; the keys of ERASE, LE_*, through keybed.h; the header and the dials of
 * PUNCH, LP_*):
 *   - the keys that play notes as ERASE has them: the 16 pads with the lane short names on the drum track, else the
 *     piano rows with the note each key plays at the octave (kbd_base);
 *   - a key held (kbd_held: the UI codes of its key, or of the double of a pad) white with black text; a note or sound
 *     in the pattern copy PAT(sel) (drawn only while its pat_ok bit is set, applink.h), white text with the top band
 *     in the track colour (SLOOP ui_layers.c LY_ERASE: present);
 *   - the header: ROLL at 2 x in orange, the sub line HOLD + KEY, the transport, bar.beat, the tempo, the track;
 *     beyond the rule at the right RATE n and what the layer does;
 *   - one dial, RATE (SLV_ROLL value 0, G_ROLL: 1/8, 1/16, 1/32, 32T, 1/64, the names of SLOOP params.c N_ROLL by
 *     gen_ids, SL_IDS_ROLL), label and value in the white frame;
 *   - the key-help line.
 * Its keys go to the Pi as key events with SLK_L_ROLL (the piano rows, or the pads on the drum track: keys.h lmap,
 * keys_flags), sent by the ISR (keys_layer KL_NOTES), so the layer sends nothing for them; on the drum track the hold
 * keys TRUE VIDEO (TV: GHOST) and INV VIDEO (IV: HARD) set the level of the hits. Its own keys (lroll_tab_key):
 *   LEFT / RIGHT turn RATE through vals.h (SLC_GLOBAL SL_G_ROLL); UP / DOWN keep the frame on it;
 *   S+A or BREAK: app_screen steps_from (steps.h), the screen the layers were opened from;
 *   another S+ layer key: 0, main opens that layer over this one (they replace each other: cards.h
 *       SCREEN_IS_LAYER);
 *   1 and 0: 0, main changes the octave (the notes on the keys follow);
 *   SPACE, ENTER, S+1..4, EDIT and the rest: 0, main.
 *
 * Text styles and tiles: those of the layers (lpunch.h lp_full, keybed.h). Every part is drawn through
 * scr_tiles_diff, so a frame writes only the cells that changed; a track change between a synth track and the drum
 * track draws the layer anew.
 *
 * The code and rodata are in the screen bank SB_SONG (screens.h, bank 30), its variables in kb_ram (keybed.h); main
 * maps the bank before every call here. Portable C: built by z88dk for the app and by cc for the host tests
 * (tests/test_lroll.c, tests/test_screens.c). No apostrophes in this file (z88dk pragma pre-pass). */
#ifndef SLOOP_LROLL_H
#define SLOOP_LROLL_H
#include <stdint.h>
#include "model.h"
#include "keys.h"

/* S+A (ACT_LAYER with LET_A): app_screen becomes SCREEN_ROLL, steps_from (steps.h) the screen before (not another
 * layer: then it stays). Main sends SLC_VIEW at the switch, sets the keys (keys_layer, keys_apply_track) and draws
 * the layer in full. */
void lroll_open(void);

/* Its row of screen_tab (screens.h): the draw once per frame while it shows (full: from scratch; v 0: no state yet,
 * the keys unmarked and RATE blank), a key first (above: 1 used, 0 main), the layer going (the clear, then
 * scr_styles_m2) */
void lroll_tab_draw(const sl_view_t *v, sl_diff_t diff, uint8_t full);
uint8_t lroll_tab_key(act_t a, uint8_t rep);
void lroll_leave(void);

/* A message on the key-help line for 1.5 s (0 takes it away) */
void lroll_help(const char *msg);

#endif
