/* SPDX-License-Identifier: GPL-3.0-only */
/* song: SONG (spec 10.13, docs/mockups/m4-files.html screen 2; SLOOP ui_song.c song_screen_draw), drawn through
 * scr.h at the cells of layout.h (LG_*, the header LV_*):
 *   - all 16 entries of the song order (the FM-1 shows 5): each with its number, its section as a tile (the letter
 *     on the colour of the section, on G1 while the section is empty), its length as a bar (a cell for two bars)
 *     and its bars (EMPTY for an empty section); the cursor (SLS_SONG_CUR) marked, its number and bars white, its
 *     bar in the colour of its section (the others G2, an empty section G1); the progress of the playhead under the
 *     bar of the entry playing (SLS_SONG_POS, SLS_SONG_BAR) and its marker at the right; the entries past the count
 *     dimmed (G2), a dash for the section;
 *   - the header: SONG at 2 x, SONG MODE (orange) or LOOP MODE, the tempo, STOPPED or PLAYING (green); the sections
 *     A-D at the right, used or empty; the dials ENTRY (n/count), SECTION (A-D), BARS (1-64), LENGTH (1-16), label
 *     and value in the white frame; the key-help line of the bank (savel.h).
 * Its keys (song_key, before main): ENTER (ACT_REC) SLC_SONG STORE, 1 (ACT_OCT_DN) SLC_SONG MODE, 0 (ACT_OCT_UP)
 * SLC_SONG LOAD (the Pi asks AGAIN for STORE over a used section and for LOAD; STOP FIRST while playing); UP / DOWN
 * walk the dials and LEFT / RIGHT turn them through vals.h (SLC_EDIT SLE_S_ENTRY, SLE_S_SECTION, SLE_S_BARS,
 * SLE_S_COUNT, SLC_MODE_ADD); BREAK: TRACKS. SPACE (play / stop) and the rest go to main.
 * The values shown come from the song fields of the state (SLD_SONG), so they show before the Pi applies SLV_SONG.
 *
 * Text styles: its own table right after the clear of its full draw (the milestone 2 table but for PG_DIM), and
 * song_leave clears and loads scr_styles_m2 again (O1). Its tiles (SGT_*, from TL_COUNT) are defined by each full
 * draw. Every part is drawn through scr_tiles_diff, so a frame writes only the cells that changed.
 *
 * The code, rodata and variables are in the screen bank SB_SONG (screens.h, bank 30, the variables in song_ram.asm),
 * with savel.c; main maps it before every call here. Portable C: built by z88dk for the app and by cc for the host
 * test (tests/test_song.c). No apostrophes in this file (z88dk pragma pre-pass). */
#ifndef SLOOP_SONG_H
#define SLOOP_SONG_H
#include <stdint.h>
#include "model.h"
#include "keys.h"

/* The text styles (the others those of scr.h: PAL_INV_T(k) a used section tile and the bar in its colour, PAL_HELP
 * an empty one) */
#define PG_DIM 7                  /* G2 on black: the entries past the count */

/* Its tiles, from TL_COUNT (163): the bar of an entry (pixel rows 2..5) in colour c (SG_BAR_*: the full ramp colour
 * of the style, G2, G1), with the playhead progress under it (p 1: rows 6..7 white); the marker of the entry
 * playing; the title */
#define SG_BAR_FULL 0
#define SG_BAR_G2   1
#define SG_BAR_G1   2
#define SGT_BAR(c, p) ((uint8_t)(163 + 2 * (c) + (p)))
#define SGT_SQUARE    ((uint8_t)169)
#define SGT_TITLE     ((uint8_t)170)       /* 4 per character: SONG at 2 x */
#define SGT_END       (170 + 4 * 4)        /* the first tile not used (186) */

/* Opens it: app_screen becomes SCREEN_SONG */
void song_open(void);

/* Its row of screen_tab (screens.h): the draw once per frame while it shows (v 0: no state yet), a key first (1
 * used, 0 main), a message for 1.5 s (0 takes it away; savel_help), the screen going (the clear, scr_styles_m2) */
void song_draw(const sl_view_t *v, sl_diff_t d, uint8_t full);
uint8_t song_key(act_t a, uint8_t rep);
void song_help(const char *msg);
void song_leave(void);

#endif
