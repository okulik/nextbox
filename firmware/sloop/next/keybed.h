/* SPDX-License-Identifier: GPL-3.0-only */
/* keybed: the keys that play notes as tiles, for the ROLL and KEY layers (spec 10.19 rows 143, 149;
 * docs/mockups/m5-performance.html screens 2 and 3), laid out as ERASE lays them (erase.c, layout.h LE_*):
 *   - the piano rows: the 24 keys of kbd_map, key i (0..23) the one that plays kbd_base + i, lower row Z S X D C V
 *     G B H N J M, upper row Q 2 W 3 E R 5 T 6 Y 7 U, the black keys over the white ones. A white key: the band
 *     row, the label (centred) on + LE_NOTE_DY, the key letter (first cell) on + LE_LET_DY, the bottom row, its last
 *     cell the 2-pixel black edge; a black key the same inside its G2 outline (the label from its second cell);
 *   - the pads: pad i (lane i) on the 4 x 4 block 1 2 3 4 / Q W E R / A S D F / Z X C V, the band row, the key
 *     letter (first cell) on + LE_NOTE_DY, the label (centred) on + LE_LET_DY, the bottom row.
 * The screen gives the style and the label of each tile (kb_tile_fn): its kind (KB_*), or-ed with KB_BAND(k) for a
 * top band in the colour of track k. Each row of a tile is drawn through scr_tiles_diff, so a frame writes only
 * the cells that changed.
 *
 * Text styles: those of the layers (lpunch.h lp_full: PL_DIM, PL_BDIM) and of scr.h. Its tiles are those of the
 * layers (lpunch.h KBT_*, and for a black key the PUNCH black tile outline LPT_BTL ..), defined by lp_full.
 *
 * It also keeps the variables of ROLL and KEY (kb_ram, below). The code, rodata and variables are in the screen
 * bank SB_SONG (screens.h, bank 30), with the layers that call it; the variables in song_ram.asm. Banks never call
 * each other: ERASE (bank 26) keeps its own copy of the layout. Portable C: built by z88dk for the app and by cc for
 * the host tests (tests/test_lroll.c, tests/test_lkey.c). No apostrophes in this file (z88dk pragma pre-pass). */
#ifndef SLOOP_KEYBED_H
#define SLOOP_KEYBED_H
#include <stdint.h>
#include "model.h"
#include "lpunch.h"

/* The kind of a tile (the low 3 bits of its style): the label in G2, G3 or white on G1 (on black for a black key);
 * the tile white with black text (held); the tile green with black text (the root) */
#define KB_DIM   0
#define KB_GREY  1
#define KB_LIT   2
#define KB_HELD  3
#define KB_ROOT  4
#define KB_BAND(k) ((uint8_t)(0x80 | (k) << 4))   /* or-ed: the top band in the colour of track k (0..3) */
#define KB_LABEL 8                                /* the label buffer: up to 7 characters (room: a pad 11, a key 5 or 3) */

/* The style (KB_* | KB_BAND) and the label of tile i (a piano key 0..23, a pad 0..15), written into *style and
 * label (KB_LABEL bytes, NUL terminated) */
typedef void (*kb_tile_fn)(uint8_t i, uint8_t *style, char *label);

#define KB_NKEYS 24               /* the piano keys (kbd_map) */

/* The variables of ROLL (lroll.c) and KEY (lkey.c): a set of keys is bit i of byte i / 8. On the Next they are
 * kb_ram (song_ram.asm), KB_RAM bytes in bank 30. Zero when the app starts. */
typedef struct {
    uint8_t held[3];              /* ROLL: the keys held, as drawn */
    uint8_t pres[3];              /* ROLL: the keys whose note or sound is in the pattern, as drawn */
    uint8_t trk, drum, base, ok, len;   /* ROLL: the track, its kind, the octave, its copy whole, its length; KEY:
                                         * drum, the kind drawn */
    const sl_view_t *v;           /* KEY: the state the tiles are drawn from (0: none yet) */
    uint8_t x, y, w, sh;          /* the tile being drawn: its cell, its width, its shape (keybed.c) */
} kb_t;
extern kb_t kb_ram;

/* The selected track of v (0: kbd_track), with KB_DRUM set for the drum track */
#define KB_DRUM 0x80
uint8_t kb_track(const sl_view_t *v);
/* The 24 piano keys, the white keys of the upper row from row y_upper, of the lower row from y_lower (the black keys
 * LE_KEY_H rows above), at the columns of ERASE (LE_WKEY_X, LE_BKEY_X) */
void kb_piano(uint8_t y_upper, uint8_t y_lower, kb_tile_fn f);
/* The 16 pads at LE_PAD_X, LE_PAD_Y */
void kb_pads(kb_tile_fn f);
/* The name of note n (0..11: C .. B) into b (3 bytes); returns the end (the NUL) */
char *kb_note(char *b, uint8_t n);
/* Bit i of the set a */
uint8_t kb_bit(const uint8_t *a, uint8_t i);

#ifndef __SDCC
/* Host only (tests): the tiles drawn */
extern uint16_t kb_tiles;
#endif

#endif
