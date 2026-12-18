/* SPDX-License-Identifier: GPL-3.0-only */
/* The host screen (scr_host.c): scr.h drawn into two arrays, for the tests of what the app draws.
 * host_ch holds the tile of each cell, as the tilemap on the Next does: tiles 0..95 are the glyphs of ASCII 32..127,
 * 96 and up the art tiles (TL_*). host_pal holds the text style (PAL_*). host_tdef is the tile memory of tiles 96 and
 * up, as on the Next: scr_init draws the art tiles of scr.c there, a screen writes its own through scr_tiledef, and
 * scr_glyph_art and scr_glyph_big draw their glyphs there (scr.c) and record their character in host_glyph. The
 * pixels of the font (tiles 0..95) are not drawn: scr_font8 gives them. */
#ifndef SLOOP_SCR_HOST_H
#define SLOOP_SCR_HOST_H
#include <stdint.h>
#include "../scr.h"
#include "../lpic.h"

extern uint8_t host_ch[SCR_H][SCR_W];
extern uint8_t host_pal[SCR_H][SCR_W];
extern const scr_style_t *host_styles;   /* the table of the last scr_styles (scr_init: scr_styles_m2) */
extern uint16_t host_art[4];             /* the greys of the art tiles, ART_G1 .. ART_G4, as loaded last: those of
                                          * today by scr_styles, a theme its own after it (theme.h) */
extern uint8_t host_tdef[256][32];       /* the tile definitions: the art of scr_init, those a screen writes */
/* The tilemap palette as written outside scr_styles (the logo of ABOUT): host_nr takes the palette writes of the
 * Next, NR 0x43 (bits 6..4 011: the first tilemap palette, scr.c PAL_CTRL_TM1), NR 0x40 the index (style << 4 |
 * colour), NR 0x44 a colour in two bytes (RRRGGGBB, then the low blue bit), the index moving on after the second;
 * other palettes change nothing there. host_palx[i] is the colour of index i where host_palx_on[i]; scr_styles clears
 * both, as it writes the whole palette on the Next. */
extern uint16_t host_palx[256];
extern uint8_t host_palx_on[256];
void host_nr(uint8_t reg, uint8_t val);
/* The rest of what host_nr keeps for lpic.c: host_reg[r] is the last value written to NR r (the tests read 0x12, 0x15,
 * 0x4A, 0x57, 0x62, 0x69, 0x6B and 0x70; scr_init writes NR 0x4A 0 and NR 0x6B TM_ON_80X32, as scr.c does, and
 * tools/shots/raster.c draws from them); host_l2pal the first Layer 2 palette as RRRGGGBBB (NR 0x43 bits 6..4 001,
 * then NR 0x40 and NR 0x44 as above); host_cop the copper list as instructions, from the byte index of NR 0x61 and NR
 * 0x62 bits 2..0 and the bytes of NR 0x60, high byte first (the list past LPIC_COP_MAX is not kept). */
extern uint8_t host_reg[256];
extern uint16_t host_l2pal[256];
extern uint16_t host_cop[LPIC_COP_MAX];
/* host_cop_starts counts the starts of a stopped copper (NR 0x62 bits 7..6 from 00 to another mode); host_cop_start_ok
 * is 1 when at the last start a whole list had been written since the stop: an even number of bytes, the last
 * instruction a HALT. */
extern uint32_t host_cop_starts;
extern uint8_t host_cop_start_ok;
/* The Layer 2 clip window: the four values of NR 0x18 (x1, x2, y1, y2) at the index each write takes, which moves on
 * after it (from 3 back to 0) and NR 0x1C bit 0 sets to 0 */
extern uint8_t host_l2clip[4];
/* Layer 2 at 256 x 192, one byte a pixel: host_l2 stands for banks 9 to 11 (pages 18 to 23, the install buffer,
 * LPIC_L2BANK), host_pic for banks 37 to 39 (pages 74 to 79, the picture, LPIC_BANK), filled by a test or by
 * shot_draw. host_page(p) is the 8 KB of page p of these as MMU slot 7 would show it, 0 for another page. */
extern uint8_t host_l2[LPIC_LINES][256];
extern uint8_t host_pic[LPIC_LINES][256];
uint8_t *host_page(uint8_t page);
/* What the mouse buttons port (0xFADF) reads for lpic.c: 0xFF at the start, as with nothing behind it */
extern uint8_t host_mouse_b;
/* The AY registers (of AY 1) as lpic.c writes them */
extern uint8_t host_ay[16];
/* The art tiles of scr.c (its def_art, SCR_HOST_ART): tiles TL_FIRST..255 of defs as scr_init defines them on the
 * Next, the art up to TL_COUNT and the rest 0; tiles 0..95 of defs are left as they are. */
void scr_art_defs(uint8_t defs[256][32]);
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
