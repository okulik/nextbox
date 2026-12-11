/* SPDX-License-Identifier: GPL-3.0-only */
/* scr: the SLOOP app screen, an 80 x 32 tilemap with attributes and 4-bit tiles (docs/next-memory.md).
 * Portable interface: the Z80 implementation is scr.c, the host one (for tests) is tests/scr_host.c.
 * No apostrophes in this file (z88dk pragma pre-pass).
 *
 * A cell holds a tile and a text style. Tiles 0..95 are the glyphs of ASCII 32..127 (the 8 x 8 font, unscii-8,
 * ink in colour index 1 on index 0); tiles 96 and up are art (TL_*), drawn with the indices ART_*.
 *
 * Text styles. The cell attribute picks one of 16 palette offsets; each offset is a text style with its own
 * background (index 0) and ink (index 1), so inverse text (black on a track colour, white on red) is just another
 * style. Indices 2..15 are the art colours and mean the same in every style (ART_*), except that 9..11 are the
 * ramp of the style: the track colour in full, two thirds and one third for the track styles (PAL_T1..PAL_T4 and
 * PAL_INV_T1..PAL_INV_T4), white, G4 and G2 for the others. So a step cell or a dial drawn in PAL_T2 is green.
 *
 * The style table is per screen: scr_init loads SCR_STYLES_M2 (milestone 2), and a screen may load its own 16
 * styles with scr_styles. Index 15 is the tilemap transparent index (NR 0x4C): art leaves it unused. */
#ifndef SLOOP_SCR_H
#define SLOOP_SCR_H
#include <stdint.h>

#define SCR_W 80
#define SCR_H 32

/* Character codes for the drawing calls (z88dk sources hold no character literals: no apostrophes) */
#define CH_SPACE 32
#define CH_1     49
#define CH_GT    62
#define CH_A     65

/* The text styles of SCR_STYLES_M2 (palette offsets) */
#define PAL_WHITE     0       /* white on black */
#define PAL_T1        1       /* track colour (full) on black */
#define PAL_T2        2
#define PAL_T3        3
#define PAL_T4        4
#define PAL_G3        5       /* G3 on black: labels */
#define PAL_G4        6       /* G4 on black: secondary text */
#define PAL_RED       7       /* red on black: recording */
#define PAL_INV_T1    8       /* black on the track colour: track number, section badge */
#define PAL_INV_T2    9
#define PAL_INV_T3    10
#define PAL_INV_T4    11
#define PAL_INV_WHITE 12      /* black on white: SOLO, messages */
#define PAL_REC       13      /* white on red: REC badge */
#define PAL_HELP      14      /* G3 on G1: key-help line, layer sub-lines */
#define PAL_MSG       15      /* white on G1 (spare, for messages) */
#define PAL_T(n)      (PAL_T1 + (n))       /* track n = 0..3 */
#define PAL_INV_T(n)  (PAL_INV_T1 + (n))

/* Colour indices inside a style: 0 and 1 are the style background and ink, 2..11 the art colours */
#define ART_BG    0
#define ART_INK   1
#define ART_BLACK 2
#define ART_WHITE 3
#define ART_RED   4
#define ART_G1    5
#define ART_G2    6
#define ART_G3    7
#define ART_G4    8
#define ART_FULL  9           /* the ramp of the style */
#define ART_MID   10
#define ART_DIM   11
#define ART_TRANSPARENT 15    /* never drawn: the tilemap transparent index */

/* Art tiles */
#define TL_FIRST      96
#define TL_BLOCK      96      /* the whole cell in ink */
#define TL_HALF_LOW   97      /* the lower half in ink */
#define TL_STEP_ON    98      /* a step cell with a note, ART_FULL: the upper part (rows 3..7), the lower part */
#define TL_STEP_MID   99      /* (rows 0..5) is TL_STEP_ON_LO one row down. MID: the same in ART_MID (a track */
#define TL_STEP_OFF   100     /* that is not selected); OFF: an empty step cell, ART_G1 */
#define TL_PLAYHEAD   101     /* a white bar at the top of the cell, under a step cell */
#define TL_RING_0     102     /* TL_RING_0 + k, k = 0..7: the top-left quarter of a dial ring, lit (ART_FULL) */
#define TL_RING_7     109     /* through its (k + 1)-th eighth, the rest ART_DIM */
#define TL_RING_OFF   110     /* the quarter ring all ART_DIM */
/* (No screen of the app draws TL_RING_* since T13: REC defines 102..109 as its red frame and rule, rec.c.) */
#define TL_FRAME_TL   111     /* the white frame (ART_WHITE): corners */
#define TL_FRAME_TR   112
#define TL_FRAME_BL   113
#define TL_FRAME_BR   114
#define TL_FRAME_T    115     /* and edges */
#define TL_FRAME_B    116
#define TL_FRAME_L    117
#define TL_FRAME_R    118
#define TL_BAR_ON     119     /* a level bar (rows 0..2): the filled part, ART_FULL */
#define TL_BAR_OFF    120     /* the empty part, ART_G1 */
#define TL_RULE       121     /* a thin ART_G1 line across row 3 */
#define TL_LIGHT_RED  122     /* beat lights: ART_RED */
#define TL_LIGHT_OFF  123     /* ART_G2 */
#define TL_SOLID      124     /* TL_SOLID + i, i = 0..14: the whole cell in colour index i (swatches, boxes) */
#define TL_STEP_G3    139     /* a step cell with a note in ART_G3 (the drum track, a silent track): upper part */
#define TL_STEP_ON_LO  140    /* the lower parts of the step cells, under TL_STEP_ON, MID, OFF and G3 */
#define TL_STEP_MID_LO 141
#define TL_STEP_OFF_LO 142
#define TL_STEP_G3_LO  143
#define TL_BAR_G3     144     /* a level bar filled in ART_G3 (a track that is not selected) */
#define TL_BAR_P(n)   (144 + (n))   /* n = 1..7: a level bar cell filled n pixels from the left in ART_FULL, */
#define TL_BAR_G3_P(n) (151 + (n))  /* or in ART_G3; the rest ART_G1 */
#define TL_FRAME_RTL  159     /* the top of the white frame on a rule row: the rule (row 3) in white, with the */
#define TL_FRAME_RT   160     /* left or right edge going down from it */
#define TL_FRAME_RTR  161
#define TL_LIGHT_WHITE 162    /* a beat light, ART_WHITE */
#define TL_COUNT      163     /* tiles 163..255 are free: a screen defines its own there (scr_tiledef) */

/* 9-bit colours, RRRGGGBBB, from the 8-bit values of ui-inventory.md 1.3 as round(c * 7 / 255) */
#define SCR_RGB(r, g, b) ((uint16_t)((r) << 6 | (g) << 3 | (b)))
#define C_BLACK   SCR_RGB(0, 0, 0)
#define C_WHITE   SCR_RGB(7, 7, 7)
#define C_RED     SCR_RGB(7, 1, 1)    /* TE_RED (255,44,52) */
#define C_G1      SCR_RGB(1, 1, 1)    /* (26,26,30) */
#define C_G2      SCR_RGB(1, 1, 2)    /* (54,54,60) */
#define C_G3      SCR_RGB(3, 3, 3)    /* (118,118,126) */
#define C_G4      SCR_RGB(5, 5, 6)    /* (196,196,204) */
#define C_T1      SCR_RGB(1, 3, 7)    /* blue (40,124,255) */
#define C_T1_MID  SCR_RGB(1, 2, 5)    /* (26,82,170) */
#define C_T1_DIM  SCR_RGB(0, 1, 2)    /* (14,40,86) */
#define C_T2      SCR_RGB(1, 6, 3)    /* green (30,204,112) */
#define C_T2_MID  SCR_RGB(1, 4, 2)    /* (20,136,76) */
#define C_T2_DIM  SCR_RGB(0, 2, 1)    /* (10,66,38) */
#define C_T3      SCR_RGB(7, 5, 1)    /* yellow (255,198,24) */
#define C_T3_MID  SCR_RGB(5, 4, 0)    /* (170,132,16) */
#define C_T3_DIM  SCR_RGB(2, 2, 0)    /* (86,66,8) */
#define C_T4      SCR_RGB(7, 3, 1)    /* orange (255,98,26) */
#define C_T4_MID  SCR_RGB(5, 2, 0)    /* (170,66,18) */
#define C_T4_DIM  SCR_RGB(2, 1, 0)    /* (86,32,8) */

/* One text style: background, ink, and the ramp (ART_FULL, ART_MID, ART_DIM) */
typedef struct {
    uint16_t bg, ink, full, mid, dim;
} scr_style_t;

#define SCR_RAMP_T1      C_T1, C_T1_MID, C_T1_DIM
#define SCR_RAMP_T2      C_T2, C_T2_MID, C_T2_DIM
#define SCR_RAMP_T3      C_T3, C_T3_MID, C_T3_DIM
#define SCR_RAMP_T4      C_T4, C_T4_MID, C_T4_DIM
#define SCR_RAMP_NEUTRAL C_WHITE, C_G4, C_G2

/* The milestone-2 style table, in PAL_* order: an initialiser, so the Z80 and the host builds share it */
#define SCR_STYLES_M2_INIT { \
    { C_BLACK, C_WHITE, SCR_RAMP_NEUTRAL }, \
    { C_BLACK, C_T1,    SCR_RAMP_T1 }, \
    { C_BLACK, C_T2,    SCR_RAMP_T2 }, \
    { C_BLACK, C_T3,    SCR_RAMP_T3 }, \
    { C_BLACK, C_T4,    SCR_RAMP_T4 }, \
    { C_BLACK, C_G3,    SCR_RAMP_NEUTRAL }, \
    { C_BLACK, C_G4,    SCR_RAMP_NEUTRAL }, \
    { C_BLACK, C_RED,   SCR_RAMP_NEUTRAL }, \
    { C_T1,    C_BLACK, SCR_RAMP_T1 }, \
    { C_T2,    C_BLACK, SCR_RAMP_T2 }, \
    { C_T3,    C_BLACK, SCR_RAMP_T3 }, \
    { C_T4,    C_BLACK, SCR_RAMP_T4 }, \
    { C_WHITE, C_BLACK, SCR_RAMP_NEUTRAL }, \
    { C_RED,   C_WHITE, SCR_RAMP_NEUTRAL }, \
    { C_G1,    C_G3,    SCR_RAMP_NEUTRAL }, \
    { C_G1,    C_WHITE, SCR_RAMP_NEUTRAL }, \
}
extern const scr_style_t scr_styles_m2[16];

/* The screen on: tilemap and tile definitions in bank 5 (docs/next-memory.md), the ULA off, the glyphs and art
 * tiles defined, SCR_STYLES_M2 loaded, every cell a space in PAL_WHITE. Call it after kbd_start. */
void scr_init(void);
/* Load 16 text styles (palette offsets 0..15), for the screen about to be drawn. */
void scr_styles(const scr_style_t *t);
/* Define tiles 0..95 again from the default font (sloop_font8.h), after a screen put other glyphs there. */
void scr_font(void);
/* Define n tiles from first_tile on from 1-bit 8 x 8 glyphs (8 bytes each, MSB left): ink index 1 on index 0.
 * scr_init does it for the font; the spike uses it to show other fonts. Only tiles up to 255 are defined
 * (SCR_GLYPHS_FIT): tile 256 would be 0x8000, outside bank 5. */
void scr_glyphs(uint8_t first_tile, const uint8_t *glyphs, uint8_t n);
#define SCR_GLYPHS_FIT(first, n) \
    ((uint16_t)(first) + (uint16_t)(n) > 256 ? (uint8_t)(256 - (uint16_t)(first)) : (uint8_t)(n))

/* The 32 bytes of the definition of a tile: 8 rows of 4 bytes, two pixels a byte (4-bit colour indices), the left
 * pixel in the high nibble. Tiles are contiguous: tile + 1 starts 32 bytes later. For the tiles a screen defines
 * itself (TL_COUNT and up). */
uint8_t *scr_tiledef(uint8_t tile);
/* The 8 rows of the glyph of ch (32..127, else a space) in the default font: 1 bit a pixel, MSB left. */
const uint8_t *scr_font8(uint8_t ch);
/* Define a tile as the glyph of ch (32..127) with its ink in colour index ink and the rest in bg. */
void scr_glyph_art(uint8_t tile, uint8_t ch, uint8_t ink, uint8_t bg);
/* Define the four tiles tile .. tile + 3 as the glyph of ch scaled x2 (top left, top right, bottom left, bottom
 * right), ink in colour index ink on bg: a large character of 2 x 2 cells. */
void scr_glyph_big(uint8_t tile, uint8_t ch, uint8_t ink, uint8_t bg);

/* Drawing. x 0..79, y 0..31; a cell outside that is ignored (clipped). Characters outside 32..127 draw as a space. */
void scr_put(uint8_t x, uint8_t y, uint8_t ch, uint8_t pal);
void scr_text(uint8_t x, uint8_t y, const char *s, uint8_t pal);
void scr_fill(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint8_t ch, uint8_t pal);
void scr_tile(uint8_t x, uint8_t y, uint8_t tile, uint8_t pal);   /* a non-glyph tile, 96 and up */
/* n tiles from (x, y) across, each in text style pal but a 0 (the space), which is in PAL_WHITE; and w x h cells of
 * one tile. A row in one call, where a call per cell was much of the time of a full draw (plan 3 task 12). */
void scr_tiles(uint8_t x, uint8_t y, const uint8_t *tiles, uint8_t n, uint8_t pal);
void scr_tfill(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint8_t tile, uint8_t pal);
/* n tiles from (x, y) across, all in text style pal (a 0 too: the space in that style), each cell written only if
 * its tile or style differs from what it shows. A screen that draws a part again from its state then writes only
 * the cells that changed (O1, plan 3 task 13: a small change must not redraw what stays). No clipping, unlike the
 * calls above (resident bytes): the n cells must be on the screen, on row y. */
void scr_tiles_diff(uint8_t x, uint8_t y, const uint8_t *tiles, uint8_t n, uint8_t pal);
/* n cells from (x, y) down, cell i tile c[2i] in text style c[2i + 1], each written only if it differs from what
 * it shows (the roll of NOTES, notes.c, a column at a time). No clipping, as scr_tiles_diff. */
void scr_col_diff(uint8_t x, uint8_t y, const uint8_t *c, uint8_t n);
/* The same across: n cells from (x, y), cell i tile c[2i] in text style c[2i + 1], each written only if it differs
 * (the card screen, pages.c, a row of a part at a time: its cells change style often, so one call a row). */
void scr_row_diff(uint8_t x, uint8_t y, const uint8_t *c, uint8_t n);

#endif
