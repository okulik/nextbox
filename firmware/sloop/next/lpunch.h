/* SPDX-License-Identifier: GPL-3.0-only */
/* lpunch: the PUNCH layer (spec 10.19 rows 141, 142; docs/mockups/m5-performance.html screen 1; SLOOP FX, S+F;
 * ui_layers.c:725 layer_screen_draw LY_FX), drawn through scr.h at the cells of layout.h (LP_*):
 *   - the 16 white effects as SLOOP orders them on the 4 x 4 block 1 2 3 4 / Q W E R / A S D F / Z X C V, each tile
 *     with the band of its row (blue, green, yellow, orange: the dim track colour), its key letter and its name;
 *     the 11 black effects on the block to its right, 5 6 7 / T Y U / G H J / B N, row for row, black with a G2
 *     outline; the effect held (SLV_PUNCH value 5, SLOOP punch.req: 0..15 white tile i, 16..26 black tile i - 16)
 *     white with black text;
 *   - the header: PUNCH at 2 x in orange, the sub line from the throws (value 6: HOLD + KEY, REV THROW, ECHO
 *     THROW, REV + ECHO THROW), FADE n (value 4), the transport, bar.beat, the tempo, the track;
 *   - the dials FILTER, DUST, DUCK, TRK FLT (values 0..3; label and value in the white frame, as SONG);
 *   - the key-help line.
 * Its keys go to the Pi as key events with SLK_L_FX (the tiles: keys.h lmap, keys_flags), sent by the ISR
 * (keys_layer KL_NOTES), so the layer sends nothing for them; the throws are the hold keys TRUE VIDEO (TV: REV
 * THROW) and INV VIDEO (IV: ECHO THROW), in the flags byte. Its own keys (lpunch_tab_key):
 *   1 and 0 (ACT_OCT_DN, ACT_OCT_UP): nothing (1 is a tile here, and an octave means nothing to a tile);
 *   semicolon and double quote (ACT_TEMPO): FADE, SLC_GLOBAL SL_G_FXFADE with SLC_MODE_ADD and the step (+-1,
 *       C+ +-10), in place of the tempo (SLOOP SELECT in the FX layer);
 *   UP / DOWN walk the dials and LEFT / RIGHT turn them through vals.h: SLC_GLOBAL SL_G_FILT, SL_G_DUST,
 *       SL_G_DUCK, SLC_PARAM SL_P_TFLT of the selected track;
 *   S+F or BREAK: app_screen steps_from (steps.h), the screen the layers were opened from;
 *   another S+ layer key: 0, main opens that layer over this one (they replace each other: cards.h
 *       SCREEN_IS_LAYER);
 *   SPACE, ENTER, S+1..4, EDIT and the rest: 0, main.
 *
 * It also keeps what the layers of plan 5a in bank 30 share (below, bank 30 only): the opening, the table of the
 * dials, their keys, the full draw (with the tiles of the keys of ROLL and KEY, keybed.h), the header, a tile, a dial,
 * the key-help line with its message timer.
 *
 * Text styles: the layer loads its own table right after the clear of its full draw (the milestone 2 table but for
 * PL_*), and lpunch_leave clears the screen and loads scr_styles_m2 again (O1, as steps.h). Its tiles (LPT_*, from
 * TL_COUNT) are defined by each full draw. Every part is drawn through scr_tiles_diff, so a frame writes only the
 * cells that changed.
 *
 * The code and rodata are in the screen bank SB_SONG (screens.h, bank 30), the variables in song_ram.asm; main maps
 * it before every call here. Portable C: built by z88dk for the app and by cc for the host tests
 * (tests/test_lpunch.c, tests/test_screens.c). No apostrophes in this file (z88dk pragma pre-pass). */
#ifndef SLOOP_LPUNCH_H
#define SLOOP_LPUNCH_H
#include <stdint.h>
#include "model.h"
#include "keys.h"
#include "vals.h"

/* The text styles of the layers (the others those of scr.h: PAL_HELP G3 on G1 a key letter, PAL_INV_WHITE a held
 * or lit tile, PAL_INV_T(k) a band row (its ramp) and the tile of an unmuted track, PAL_G3 a black tile, PAL_G4
 * TAP>, PAL_MSG a key in the scale or in the pattern) */
#define PL_BPM   1                /* white on G2: the tempo tile of MIX */
#define PL_TILE  7                /* G4 on G1: the label of a tile */
#define PL_MUTED 13               /* G3 on G2: a muted track */
#define PL_BDIM  2                /* G2 on black: a black key out of the scale (keybed.h) */
#define PL_DIM   3                /* G2 on G1: a key out of the scale (keybed.h) */

/* Its tiles, from TL_COUNT (163): the band row (the top 2 pixel rows in the dim ramp colour of the style, or white,
 * over G1); the G2 outline of a black tile (1 pixel); the transport; the rule between the blocks; the keys of ROLL
 * and KEY; the title */
#define LPT_BAND   ((uint8_t)163)
#define LPT_BAND_W ((uint8_t)164)
#define LPT_BTL    ((uint8_t)165)
#define LPT_BT     ((uint8_t)166)
#define LPT_BTR    ((uint8_t)167)
#define LPT_BL     ((uint8_t)168)
#define LPT_BR     ((uint8_t)169)
#define LPT_BBL    ((uint8_t)170)
#define LPT_BB     ((uint8_t)171)
#define LPT_BBR    ((uint8_t)172)
#define LPT_PLAY   ((uint8_t)173)  /* 2 tiles: the transport playing, then 2 stopped */
#define LPT_VRULE  ((uint8_t)177)
/* the keys of ROLL and KEY (keybed.h): a white key or pad, the band row (the top 2 pixel rows in the ART_FULL of the
 * style, over G1) and with the edge (2 pixels black), the edge alone, the bottom row (2 pixel rows black) and with
 * the edge; a black key, its top row with the band inside the G2 outline (LPT_BTL .., over black) */
#define KBT_BAND   ((uint8_t)178)
#define KBT_BAND_E ((uint8_t)179)
#define KBT_EDGE   ((uint8_t)180)
#define KBT_BOT    ((uint8_t)181)
#define KBT_BOT_E  ((uint8_t)182)
#define KBT_BTL_B  ((uint8_t)183)
#define KBT_BT_B   ((uint8_t)184)
#define KBT_BTR_B  ((uint8_t)185)
#define LPT_TITLE  ((uint8_t)186)  /* 4 per character, up to 5: PUNCH at 2 x */
#define LPT_END    (186 + 4 * 5)   /* the first tile not used (206) */

#define LP_HELP_FRAMES 75         /* a message shows 1.5 s */

/* S+F (ACT_LAYER with LET_F): app_screen becomes SCREEN_PUNCH, steps_from (steps.h) the screen before (not another
 * layer: then it stays). Main sends SLC_VIEW at the switch, sets the keys (keys_layer, keys_apply_track) and draws
 * the layer in full. */
void lpunch_open(void);

/* Its row of screen_tab (screens.h): the draw once per frame while it shows (full: from scratch; v 0: no state yet,
 * the tiles unlit and the values blank), a key first (above: 1 used, 0 main), the layer going (the clear, then
 * scr_styles_m2) */
void lpunch_tab_draw(const sl_view_t *v, sl_diff_t diff, uint8_t full);
uint8_t lpunch_tab_key(act_t a, uint8_t rep);
void lpunch_leave(void);

/* A message on the key-help line for 1.5 s (0 takes it away) */
void lpunch_help(const char *msg);

/* ---- bank 30 only: what the layers of plan 5a share (lmix.c; all in SB_SONG, so these calls stay in the bank) ---- */

uint8_t lp_at(const uint8_t *t, uint8_t i);
/* The opening of a layer: app_screen becomes scr, steps_from the screen before (not another layer: then it stays) */
void lp_open(uint8_t scr);
/* The table of the screen shown, n values (the rule of vals.h: passed down, never kept in a local) */
void lp_use(const val_t *t, uint8_t n);
/* The keys every layer has: UP / DOWN walk the dials (vals_walk), LEFT / RIGHT turn them (vals_step on kbd_track,
 * main sends the sum once a frame), its own S+ key (ACT_LAYER with let) or BREAK go back to steps_from; 1 used, 0
 * main (another S+ layer key and the rest) */
uint8_t lp_key(act_t a, uint8_t let);
const char *lp_pick(const char *const *t, uint8_t i);
/* The full draw: the clear, the styles of the layers, their tiles, the title at 2 x in the ART_FULL of text style pal
 * on black (PAL_T4 orange, PAL_WHITE white, PAL_INV_T(1) green: the ramp of the style), the rules,
 * TRACK; the dial frame and the help line drawn again by what follows */
void lp_full(const char *title, uint8_t pal);
/* The header from v (0: none yet): the transport, bar.beat of the selected track, the tempo, the track tile */
void lp_head(const sl_view_t *v);
/* A tile of w cells from (x, y): the band row of tile band (0: blank) in style bpal, the row of the key letter in
 * kpal, the label centred in pal, the bottom row in pal */
void lp_tile(uint8_t x, uint8_t y, uint8_t w, uint8_t band, uint8_t bpal, uint8_t key, uint8_t kpal,
             const char *label, uint8_t pal);
/* 1 when the white frame moved to sel since it was drawn (always after lp_full) */
uint8_t lp_frame(uint8_t sel);
/* Dial k: its frame when frames is set (on k == sel), its label, its value (white when framed) */
void lp_dial(uint8_t k, const char *label, const char *value, uint8_t sel, uint8_t frames);
/* The key-help line: msg for 1.5 s (0 none), and the keys of the screen after it; lp_tick once per frame */
void lp_msg(const char *msg, const char *keys);
void lp_tick(const char *keys);

#ifndef __SDCC
/* Host only (tests/test_lpunch.c, tests/test_lmix.c): the full draws and the tiles drawn by both layers */
typedef struct {
    uint16_t fulls, tiles;
} lp_work_t;
extern lp_work_t lp_work;
#endif

#endif
