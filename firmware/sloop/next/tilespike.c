/* SPDX-License-Identifier: GPL-3.0-only */
/* tilespike: the 80 x 32 tilemap, the memory map and the 8 x 8 font, on the Next (plan 2, task 13).
 *
 * Memory (docs/next-memory.md, candidate a): the mailbox in MMU slot 1 (-DMB_SLOT=1), all of bank 5 for the
 * screen (tilemap at 0x4000, tile definitions at 0x6000), the ULA off, the stack at 0x5400-0x5FFF between them.
 * mb_open(0), then kbd_start; no ROM call after that. Keys through kbd_ui_pop:
 *   1  the font comparison (plan 3 task 13F): the four candidate 8 x 8 fonts one above the other, A OR (the app
 *      font today), B OR FIXED, C UNSCII-8, D FONT8X8, each as the same block of text;
 *   2  a static TRACKS mock-up (docs/mockups/tracks.html);
 *   3  the 16 text styles and the art colour indices;
 *   4  the 2 x title (STEPS G80, as scr_glyph_big draws it) in each of the four fonts.
 * BREAK runs mb_close and soft-resets. APP_HB moves every frame, so nextboxd attaches.
 *
 * Screen 1 needs four fonts at once. Each takes codes 34..95 (every capital, digit and sign the app shows) and 127
 * (the solid square of the DELETE ring), 63 tiles: font f in tiles 1 + 63 f .. 63 + 63 f, so 1..252, over the art
 * tiles; tile 0 is the space. Screen 4 has the default font in 0..95 (scr_font) and the 2 x characters from tile
 * 96. Screens 2 and 3 run scr_init again, which puts the default font and the art tiles back.
 * No apostrophes in this file: the z88dk pragma pre-pass chokes on them. */
#include <arch/zxn.h>
#include <z80.h>
#include <stdint.h>
#include <string.h>
#include "nextreg.h"
#include "kbd.h"
#include "mailbox.h"
#include "../../../platform/proto/nbnx.h"
#include "scr.h"
#include "sloop_font8_or.h"
#include "sloop_font8_orfixed.h"
#include "sloop_font8_unscii.h"
#include "sloop_font8_font8x8.h"

/* The stack: bank 5 between the tilemap (ends 0x53FF) and the tile definitions (0x6000). Below 0xC000, as the
 * NextZXOS calls in mb_open need; it only holds the BASIC area until then, which nothing uses any more. */
#pragma output REGISTER_SP = 0x6000
#pragma output CLIB_MALLOC_HEAP_SIZE = 0
#pragma output CLIB_STDIO_HEAP_SIZE = 0

#define NR_LINE_MSB 0x1E
#define NR_LINE_LSB 0x1F

#define K_1     0x18              /* UI codes (kbd.h): row 3 bits 0..2 */
#define K_2     0x19
#define K_3     0x1A
#define K_4     0x1B
#define K_BREAK 0x4D              /* row 9 (NR 0xB1) bit 5 */

#define CF_FIRST 34               /* screen 1: each font as codes 34..95, then 127 */
#define CF_N     62
#define CF_SPAN  63
#define CF_BASE(f) ((uint8_t)(1 + CF_SPAN * (f)))
#if 1 + 4 * CF_SPAN > 256
#error the four fonts of screen 1 must end at tile 255: beyond it is 0x8000, the code of the spike
#endif
#define BIG_BASE 96               /* screen 4: the 2 x characters, 4 tiles each, after the default font */
#define BIG_N    7                /* the characters of TITLE: S T E P G 8 0 */
#if BIG_BASE + 4 * 4 * BIG_N > 256
#error the 2 x characters of screen 4 must end at tile 255
#endif

#define STACK_LOW     0x5400      /* the stack area: 0x5400-0x5FFF, from the end of the tilemap to REGISTER_SP */
#define STACK_PAINTED 0x0B00      /* painted up to 0x5EFF: main itself uses a few bytes below 0x6000 */
#define STACK_PAINT   0xA5

uint8_t ts_page, ts_screen;       /* public: the map names them, for a look through pidbg */
uint16_t ts_frames;

static unsigned int raster_line(void)
{
    uint8_t lsb, msb;

    lsb = nr_read(NR_LINE_LSB);   /* LSB first: see platform/next/common/frame.h */
    msb = nr_read(NR_LINE_MSB) & 1;
    return (unsigned int)msb << 8 | lsb;
}

/* one raster look per ISR tick (see spike.c: busy nr_read polling loses CTC interrupts) */
static void tick_wait(void)
{
    uint8_t t = *(volatile uint8_t *)&kbd_ticks;

    while (*(volatile uint8_t *)&kbd_ticks == t)
        ;
}

static void wait_frame(void)
{
    while (raster_line() >= 192)
        tick_wait();
    while (raster_line() < 192)
        tick_wait();
}

static void clear(void)
{
    scr_fill(0, 0, SCR_W, SCR_H, CH_SPACE, PAL_WHITE);
}

static const char KEYS[] = "1 FONTS A-D   2 TRACKS   3 STYLES   4 TITLES 2X   BREAK QUIT";

static void keys_line(void)
{
    scr_fill(0, 31, SCR_W, 1, CH_SPACE, PAL_HELP);
    scr_text(1, 31, KEYS, PAL_HELP);
}

/* ---- screen 1: the font comparison (plan 3 task 13F) ---- */

/* The four candidates, A..D: each a [96][8] table, ASCII 32..127, MSB left (tools/gen_nextfont.py) */
static const uint8_t *const FONT[4] = {
    (const uint8_t *)sl_font8_or, (const uint8_t *)sl_font8_orfixed, (const uint8_t *)sl_font8_unscii,
    (const uint8_t *)sl_font8_font8x8,
};
static const char *const FONT_NAME[4] = { "A OR", "B OR FIXED", "C UNSCII-8", "D FONT8X8" };

static const char ALPHA[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ  0123456789";
/* the signs and the square (code 127); 0x27 and 0x22 are the apostrophe and the double quote */
static const char PUNCT[] = "+-.,:;/#\x27\x22=<>()[]_*\x7F";
static const char ALL_G3[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ  0123456789  +-.,:;/#\x27\x22=<>()[]_*\x7F";
static const char ALL_INV[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ  0123456789  +-.,:;/#\x27\x22=<>()[]_*\x7F ";
static const char APP_1[] = "TRACKS  STEPS  REC READY  NOTHING TO UNDO";
static const char APP_2[] = "TAP: SET/CLEAR  HOLD: EDIT  5-8 PAGE  ARROWS DIAL  S+S CLOSE";
static const char APP_3[] = "BPM 120  G#4 C-1 D#3 B8 08 G6 S5 0O D0 Q";

/* text in font f of screen 1: a code outside 34..95 and 127 is the space (tile 0) */
static void ctext(uint8_t x, uint8_t y, const char *s, uint8_t pal, uint8_t f)
{
    uint8_t c, b = CF_BASE(f), t;

    for (; *s; s++, x++) {
        c = (uint8_t)*s;
        if (c >= CF_FIRST && c < CF_FIRST + CF_N)
            t = (uint8_t)(b + c - CF_FIRST);
        else if (c == 127)
            t = (uint8_t)(b + CF_N);
        else
            t = 0;
        scr_tile(x, y, t, pal);
    }
}

static void draw_fonts(void)
{
    uint8_t f, y, k;

    scr_glyphs(0, FONT[0], 1);                               /* the space, blank in every font */
    for (f = 0; f < 4; f++) {
        scr_glyphs(CF_BASE(f), FONT[f] + (CF_FIRST - 32) * 8, CF_N);
        scr_glyphs((uint8_t)(CF_BASE(f) + CF_N), FONT[f] + (127 - 32) * 8, 1);
    }
    clear();
    for (f = 0; f < 4; f++) {
        y = f * 8;
        ctext(0, y, FONT_NAME[f], PAL_WHITE, f);
        ctext(12, y, ALPHA, PAL_WHITE, f);
        ctext(52, y, PUNCT, PAL_WHITE, f);
        ctext(0, y + 1, APP_1, PAL_WHITE, f);
        ctext(43, y + 1, " REC ", PAL_REC, f);
        ctext(49, y + 1, " SOLO ", PAL_INV_WHITE, f);
        for (k = 0; k < 4; k++)
            ctext(56 + 4 * k, y + 1, k == 0 ? " 1 " : k == 1 ? " 2 " : k == 2 ? " A " : " B ", PAL_INV_T(k), f);
        ctext(0, y + 2, APP_2, PAL_WHITE, f);
        ctext(0, y + 3, APP_3, PAL_WHITE, f);
        /* G3 on black (the labels) and black on the track colour (the badges) */
        ctext(0, y + 4, ALL_G3, PAL_G3, f);
        ctext(62, y + 4, "REC READY  CLICK", PAL_G3, f);
        ctext(0, y + 5, ALL_INV, PAL_INV_T(f), f);
        ctext(64, y + 5, " REC READY ", PAL_INV_T(f), f);
        /* the key-help line as the app draws it, G3 on G1 */
        scr_tfill(0, y + 6, SCR_W, 1, 0, PAL_HELP);
        ctext(1, y + 6, APP_2, PAL_HELP, f);
    }
    scr_tfill(0, 31, SCR_W, 1, 0, PAL_HELP);
    ctext(1, 31, KEYS, PAL_HELP, 0);
}

/* ---- screen 2: TRACKS, after docs/mockups/tracks.html (B, 80 x 32) ---- */

typedef struct {
    const char *name, *engine, *lvl, *pan, *len;
    uint8_t steps;                /* the length in steps */
    uint8_t level;                /* the level bar, 0..5 cells */
} track_t;

static const track_t TRACKS[4] = {
    { "808 BOOM", "ANALOG", "LVL 70", "PAN 0", "LEN 64", 64, 4 },
    { "RHODES", "DIGITAL", "LVL 81", "PAN -12", "LEN 64", 64, 4 },
    { "LOFI FLUTE", "SAMPLE", "LVL 64", "PAN 8", "LEN 16", 16, 3 },
    { "808", "DRUMS", "LVL 90", "PAN 0", "LEN 64", 64, 5 },
};
#define SEL  1                    /* the selected track */
#define PLAY 3                    /* the playhead step */

static const uint8_t HITS0[] = { 0, 4, 8, 12, 16, 20, 24, 28, 32, 40, 48, 56, 60 };
static const uint8_t HITS1[] = { 0, 6, 10, 14, 22, 30, 38, 46, 54 };

static uint8_t hit(uint8_t t, uint8_t j)
{
    uint8_t i;

    if (t == 3)
        return (j & 1) == 0 || j % 7 == 3;
    if (t == 2)
        return 0;
    if (t == 0) {
        for (i = 0; i < sizeof(HITS0); i++)
            if (HITS0[i] == j)
                return 1;
    } else {
        for (i = 0; i < sizeof(HITS1); i++)
            if (HITS1[i] == j)
                return 1;
    }
    return 0;
}

typedef struct { const char *name, *value; uint8_t ring, bar; } dial_t;
static const dial_t DIALS[4] = {
    { "SWING", "50%", 3, 4 }, { "LEVEL", "81", 5, 6 }, { "STEPS", "64", 7, 8 }, { "PAN", "-12", 2, 3 },
};

/* s centred on column x */
static void centre(uint8_t x, uint8_t y, const char *s, uint8_t pal)
{
    uint8_t n = (uint8_t)strlen(s);

    scr_text(x - (n >> 1), y, s, pal);
}

static void draw_tracks(void)
{
    uint8_t t, j, y, x, on, k;
    const track_t *tr;

    clear();
    /* header */
    scr_text(0, 0, "101", PAL_G4);
    scr_text(4, 1, "BPM", PAL_G3);
    scr_put(12, 0, CH_GT, PAL_WHITE);
    scr_text(16, 0, "1.1", PAL_WHITE);
    for (k = 0; k < 4; k++)
        scr_tile(12 + 2 * k, 2, k == 0 ? TL_LIGHT_RED : TL_LIGHT_OFF, PAL_WHITE);
    scr_text(24, 0, "SONG", PAL_G3);
    for (k = 0; k < 4; k++) {
        scr_put(29 + 3 * k, 0, CH_SPACE, PAL_INV_T(k));
        scr_put(30 + 3 * k, 0, CH_A + k, PAL_INV_T(k));
    }
    scr_text(43, 0, "A A B C", PAL_G3);
    scr_text(43, 1, "CHAIN", PAL_G3);
    scr_text(62, 0, "TRACKS", PAL_G3);
    scr_text(70, 0, "REC", PAL_RED);
    scr_tile(77, 0, TL_BLOCK, PAL_RED);
    scr_tile(78, 0, TL_BLOCK, PAL_RED);
    scr_text(62, 1, "CLICK", PAL_G3);
    for (x = 0; x < SCR_W; x++)
        scr_tile(x, 3, TL_RULE, PAL_WHITE);
    /* the four tracks */
    for (t = 0; t < 4; t++) {
        tr = &TRACKS[t];
        y = 4 + t * 5;
        on = t == SEL;
        if (on) {
            scr_fill(0, y, 4, 4, CH_SPACE, PAL_INV_T(t));
            scr_put(1, y + 1, CH_1 + t, PAL_INV_T(t));
        } else {
            for (j = 0; j < 16; j++)
                scr_tile(j & 3, y + (j >> 2), (uint8_t)(TL_SOLID + ART_DIM), PAL_T(t));
            scr_put(1, y + 1, CH_1 + t, PAL_T(t));
        }
        scr_text(5, y, tr->name, on ? PAL_WHITE : PAL_G4);
        scr_text(6 + (uint8_t)strlen(tr->name), y, tr->engine, on ? PAL_T(t) : PAL_G3);
        scr_text(40, y, tr->lvl, PAL_G3);
        scr_text(49, y, tr->pan, PAL_G3);
        scr_text(58, y, tr->len, PAL_G3);
        if (t == 1) {
            scr_fill(72, y, 7, 1, CH_SPACE, PAL_REC);
            scr_text(74, y, "REC", PAL_REC);
        }
        if (t == 3)
            scr_text(73, y, "MUTE", PAL_G3);
        for (j = 0; j < 64; j++) {
            if (j >= tr->steps)
                break;
            x = 5 + j + (j >> 4);
            scr_tile(x, y + 2, hit(t, j) ? (on ? TL_STEP_ON : TL_STEP_MID) : TL_STEP_OFF, PAL_T(t));
        }
        scr_tile(5 + PLAY, y + 3, TL_PLAYHEAD, PAL_T(t));
        for (k = 0; k < 5; k++)
            scr_tile(74 + k, y + 2, k < tr->level ? TL_BAR_ON : TL_BAR_OFF, on ? PAL_T(t) : PAL_G3);
    }
    for (x = 0; x < SCR_W; x++)
        scr_tile(x, 24, TL_RULE, PAL_WHITE);
    /* the four dials: a quarter ring and a bar for now (the dial art is T14), the name and the value; the white
     * frame on the first, the dial being changed */
    for (k = 0; k < 4; k++) {
        x = 10 + k * 20;
        scr_tile(x - 6, 26, TL_RING_0 + DIALS[k].ring, PAL_T(k));
        for (j = 0; j < 8; j++)
            scr_tile(x - 4 + j, 26, j < DIALS[k].bar ? TL_BAR_ON : TL_BAR_OFF, PAL_T(k));
        centre(x, 28, DIALS[k].name, PAL_G3);
        centre(x, 29, DIALS[k].value, PAL_G4);
    }
    scr_tile(2, 25, TL_FRAME_TL, PAL_WHITE);
    scr_tile(17, 25, TL_FRAME_TR, PAL_WHITE);
    scr_tile(2, 30, TL_FRAME_BL, PAL_WHITE);
    scr_tile(17, 30, TL_FRAME_BR, PAL_WHITE);
    for (x = 3; x < 17; x++) {
        scr_tile(x, 25, TL_FRAME_T, PAL_WHITE);
        scr_tile(x, 30, TL_FRAME_B, PAL_WHITE);
    }
    for (y = 26; y < 30; y++) {
        scr_tile(2, y, TL_FRAME_L, PAL_WHITE);
        scr_tile(17, y, TL_FRAME_R, PAL_WHITE);
    }
    scr_fill(0, 31, SCR_W, 1, CH_SPACE, PAL_HELP);
    scr_text(1, 31, "KEY HELP LINE (THE KEY MAP IS DECIDED LATER)", PAL_HELP);
}

/* ---- screen 3: the styles and the art indices ---- */

static const char *const STYLE_NAME[16] = {
    "00 WHITE", "01 T1", "02 T2", "03 T3", "04 T4", "05 G3", "06 G4", "07 RED",
    "08 INV T1", "09 INV T2", "10 INV T3", "11 INV T4", "12 INV WHITE", "13 REC", "14 HELP", "15 MSG",
};
static const char HEX[] = "0123456789ABCDEF";
static const uint8_t SHOW[] = {
    TL_BLOCK, TL_HALF_LOW, TL_STEP_ON, TL_STEP_MID, TL_STEP_OFF, TL_PLAYHEAD, TL_BAR_ON, TL_BAR_OFF, TL_RULE,
    TL_LIGHT_RED, TL_LIGHT_OFF,
};

static void draw_styles(void)
{
    uint8_t n, i, x;

    clear();
    scr_text(0, 0, "STYLES (PALETTE OFFSETS): INDEX 0 BACKGROUND, 1 INK", PAL_WHITE);
    scr_text(44, 1, "COLOUR INDEX", PAL_G3);
    for (i = 0; i < 16; i++)
        scr_put(44 + 2 * i, 2, HEX[i], PAL_G3);
    for (n = 0; n < 16; n++) {
        scr_fill(0, 3 + n, 41, 1, CH_SPACE, n);
        scr_text(1, 3 + n, STYLE_NAME[n], n);
        scr_text(15, 3 + n, "THE QUICK FOX 0123 REC", n);
        for (i = 0; i < 15; i++) {
            scr_tile(44 + 2 * i, 3 + n, TL_SOLID + i, n);
            scr_tile(45 + 2 * i, 3 + n, TL_SOLID + i, n);
        }
    }
    scr_text(0, 20, "RINGS 0..7, OFF", PAL_G3);
    for (n = 0; n < 4; n++)
        for (i = 0; i < 9; i++)
            scr_tile(17 + 2 * i + 20 * (n & 1), 20 + (n >> 1) * 2, TL_RING_0 + i, PAL_T(n));
    scr_text(0, 24, "TILES IN T2", PAL_G3);
    for (i = 0; i < sizeof(SHOW); i++)
        scr_tile(17 + 2 * i, 24, SHOW[i], PAL_T2);
    scr_text(0, 25, "TILES IN G3", PAL_G3);
    for (i = 0; i < sizeof(SHOW); i++)
        scr_tile(17 + 2 * i, 25, SHOW[i], PAL_G3);
    x = 44;
    scr_tile(x, 23, TL_FRAME_TL, PAL_WHITE);
    scr_tile(x + 9, 23, TL_FRAME_TR, PAL_WHITE);
    scr_tile(x, 25, TL_FRAME_BL, PAL_WHITE);
    scr_tile(x + 9, 25, TL_FRAME_BR, PAL_WHITE);
    for (i = 1; i < 9; i++) {
        scr_tile(x + i, 23, TL_FRAME_T, PAL_WHITE);
        scr_tile(x + i, 25, TL_FRAME_B, PAL_WHITE);
    }
    scr_tile(x, 24, TL_FRAME_L, PAL_WHITE);
    scr_tile(x + 9, 24, TL_FRAME_R, PAL_WHITE);
    scr_text(x + 2, 24, "FRAME", PAL_WHITE);
    scr_text(0, 27, "ART INDICES: 2 BLACK  3 WHITE  4 RED  5 G1  6 G2  7 G3  8 G4", PAL_G3);
    scr_text(0, 28, "9 10 11: THE RAMP OF THE STYLE (TRACK FULL, MID, DIM; WHITE G4 G2 IN THE OTHERS)", PAL_G3);
    scr_text(0, 29, "12..14 SPARE (BLACK)   15 TRANSPARENT (NOT SHOWN)", PAL_G3);
    keys_line();
}

/* ---- screen 4: the 2 x title in each font ---- */

static const char TITLE[] = "STEPS G80";
static const char BIG_CH[] = "STEPG80";      /* the characters of TITLE, BIG_N */

/* The four tiles tile .. tile + 3 as glyph g scaled x2, ink on bg: scr_glyph_big for a glyph of any font
 * (ported from scr.c scr_glyph_big) */
static void big(uint8_t tile, const uint8_t *g, uint8_t ink, uint8_t bg)
{
    uint8_t *d = scr_tiledef(tile), *p;
    uint8_t r, i, b, ii = (uint8_t)(ink << 4 | ink), bb = (uint8_t)(bg << 4 | bg);

    for (r = 0; r < 16; r++) {
        b = g[r >> 1];
        p = d + ((r & 8) ? 64 : 0) + (r & 7) * 4;
        for (i = 0; i < 4; i++) {
            p[i] = (b & 0x80) ? ii : bb;
            p[32 + i] = (b & 0x08) ? ii : bb;
            b <<= 1;
        }
    }
}

/* TITLE at 2 x in font f from column x, rows y and y + 1 */
static void big_title(uint8_t x, uint8_t y, uint8_t f, uint8_t pal)
{
    const char *s;
    uint8_t k, t;

    for (s = TITLE; *s; s++, x += 2) {
        for (k = 0; k < BIG_N && BIG_CH[k] != *s; k++)
            ;
        if (k == BIG_N) {                        /* the space */
            scr_fill(x, y, 2, 2, CH_SPACE, pal);
            continue;
        }
        t = (uint8_t)(BIG_BASE + 4 * (f * BIG_N + k));
        scr_tile(x, y, t, pal);
        scr_tile(x + 1, y, t + 1, pal);
        scr_tile(x, y + 1, t + 2, pal);
        scr_tile(x + 1, y + 1, t + 3, pal);
    }
}

static void draw_titles(void)
{
    uint8_t f, k, y;

    scr_font();
    for (f = 0; f < 4; f++)
        for (k = 0; k < BIG_N; k++)
            big((uint8_t)(BIG_BASE + 4 * (f * BIG_N + k)), FONT[f] + ((uint8_t)BIG_CH[k] - 32) * 8, ART_INK,
                ART_BG);
    clear();
    scr_text(0, 0, "THE 2 X TITLE IN EACH FONT: WHITE, THE TRACK COLOUR, BLACK ON THE TRACK COLOUR", PAL_WHITE);
    for (f = 0; f < 4; f++) {
        y = 3 + f * 7;
        scr_text(0, y, FONT_NAME[f], PAL_WHITE);
        big_title(14, y, f, PAL_WHITE);
        big_title(36, y, f, PAL_T(f));
        scr_fill(57, y - 1, 20, 4, CH_SPACE, PAL_INV_T(f));
        big_title(58, y, f, PAL_INV_T(f));
    }
    keys_line();
}

static void show(uint8_t s)
{
    ts_screen = s;
    if (s == 1)
        draw_fonts();
    else if (s == 4)
        draw_titles();
    else {
        scr_init();               /* the default font and the art tiles again, after screen 1 or 4 */
        if (s == 2)
            draw_tracks();
        else
            draw_styles();
    }
}

static void quit(void)
{
    kbd_stop();
    mb_close();
    nr_write(NR_RESET, 0x01);
    for (;;)
        ;
}

int main(void)
{
    uint8_t k;

    ts_page = mb_open(0);
    if (ts_page == 0xFF) {
        z80_outp(0xFE, 2);       /* red border: NextZXOS gave no page */
        for (;;)
            ;
    }
    nr_write(0x07, 0x03);        /* 28 MHz */
    kbd_fe = 0;                  /* border black */
    kbd_track = 0;
    kbd_keymap = kbd_map;
    kbd_flags = 0;               /* no notes: the keys only switch screens */
    kbd_start();
    /* the stack area below what main uses, painted: the first byte that is not STACK_PAINT, read through pidbg,
     * is the deepest the stack went (for docs/next-memory.md) */
    memset((void *)STACK_LOW, STACK_PAINT, STACK_PAINTED);
    scr_init();
    show(1);

    for (;;) {
        wait_frame();
        ts_frames++;
        MB[NBNX_OFF_APP_HB] = (uint8_t)ts_frames;
        MB[NBNX_OFF_APP_HB + 1] = (uint8_t)(ts_frames >> 8);
        while ((k = kbd_ui_pop()) != 0xFF) {
            if (k >= K_1 && k <= K_4)
                show(k - K_1 + 1);
            else if (k == K_BREAK)
                quit();
        }
    }
}
