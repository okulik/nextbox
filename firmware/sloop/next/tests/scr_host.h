/* SPDX-License-Identifier: GPL-3.0-only */
/* The host screen (scr_host.c): scr.h drawn into two arrays, for the tests of what the app draws.
 * host_ch holds the tile of each cell, as the tilemap on the Next does: tiles 0..95 are the glyphs of ASCII 32..127,
 * 96 and up the art tiles (TL_*). host_pal holds the text style (PAL_*). The pixels of the font and the art tiles
 * of scr.c are not drawn; those a screen writes through scr_tiledef are (host_tdef), and scr_glyph_art and
 * scr_glyph_big record their character in host_glyph. */
#ifndef SLOOP_SCR_HOST_H
#define SLOOP_SCR_HOST_H
#include <stdint.h>
#include "../scr.h"

extern uint8_t host_ch[SCR_H][SCR_W];
extern uint8_t host_pal[SCR_H][SCR_W];
extern const scr_style_t *host_styles;   /* the table of the last scr_styles (scr_init: scr_styles_m2) */
extern uint16_t host_art[4];             /* the greys of the art tiles, ART_G1 .. ART_G4, as loaded last: those of
                                          * today by scr_styles, a theme its own after it (theme.h) */
extern uint8_t host_tdef[256][32];       /* the tile definitions a screen writes itself (scr_tiledef) */
extern uint8_t host_glyph[256];          /* the character of the last scr_glyph_art / scr_glyph_big of a tile */
/* The drawing calls (scr_put, scr_text, scr_fill, scr_tile, scr_tiles, scr_tfill, scr_tiles_diff, scr_col_diff,
 * scr_row_diff) and the cells they wrote, since a test cleared them (the three diff calls count only the cells that
 * differed) */
/* scr_col_diff across: on the Next pages.c has it (row_diff, in its bank), the host one is here */
void scr_row_diff(uint8_t x, uint8_t y, const uint8_t *c, uint8_t n);
/* When set, called at the start of each of the three diff calls, before it writes (test_pages.c: no tile still shown
 * is defined anew as another glyph) */
extern void (*host_hook)(void);
extern uint32_t host_calls, host_cells;
/* host_cells when scr_styles was called last: a test sees which cells were drawn before the styles came */
extern uint32_t host_styles_cells;

/* The second bulk page (mailbox.h mb_bulk[1]: bulk slots 4..7, slot 4 at its start), where pg_fetch (applink.h)
 * reads the page image on the host */
extern uint8_t host_bulk1[4 * 2048];

/* Row y as text, SCR_W characters: glyph tiles as their ASCII character, art tiles as HOST_ART. */
#define HOST_ART 0x7E   /* a tilde */
const char *host_row(uint8_t y);

#endif
