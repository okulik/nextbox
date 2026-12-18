/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of shot_raster: the cells of the host screen (tests/scr_host.c) as pixels, from the font of the app, the
 * art tiles of scr.c (scr_art_defs), the tiles a screen writes and the colours of each cell style. */
#include <stdint.h>
#include <string.h>
#include "t.h"
#include "scr_host.h"
#include "raster.h"

static uint8_t rgb[256][640][3];
static uint8_t art[256][32];

/* The 8-bit value of a 3-bit channel */
static uint8_t ch8(uint16_t v)
{
    v &= 7;
    return (uint8_t)(v << 5 | v << 2 | v >> 1);
}

/* Pixel (px, py) of cell (cx, cy) is the 9-bit colour c */
static int is(uint8_t cx, uint8_t cy, uint8_t px, uint8_t py, uint16_t c)
{
    const uint8_t *p = rgb[cy * 8 + py][cx * 8 + px];

    return p[0] == ch8(c >> 6) && p[1] == ch8(c >> 3) && p[2] == ch8(c);
}

/* Every pixel of cell (cx, cy) is c */
static int cell_all(uint8_t cx, uint8_t cy, uint16_t c)
{
    uint8_t x, y;
    int ok = 1;

    for (y = 0; y < 8; y++)
        for (x = 0; x < 8; x++)
            ok &= is(cx, cy, x, y, c);
    return ok;
}

/* The colour of index i in the style pal of scr_styles_m2, with the greys of today */
static uint16_t colour(uint8_t pal, uint8_t i)
{
    static const uint16_t fixed[9] = { 0, 0, C_BLACK, C_WHITE, C_RED, C_G1, C_G2, C_G3, C_G4 };
    const scr_style_t *s = &scr_styles_m2[pal];

    switch (i) {
    case ART_BG:   return s->bg;
    case ART_INK:  return s->ink;
    case ART_FULL: return s->full;
    case ART_MID:  return s->mid;
    case ART_DIM:  return s->dim;
    default:       return i < 9 ? fixed[i] : C_BLACK;
    }
}

/* Cell (cx, cy) shows the 4-bit tile d in the style pal */
static int cell_tile(uint8_t cx, uint8_t cy, const uint8_t *d, uint8_t pal)
{
    uint8_t x, y, n;
    int ok = 1;

    for (y = 0; y < 8; y++)
        for (x = 0; x < 8; x++) {
            n = (uint8_t)((d[y * 4 + x / 2] >> ((x & 1) ? 0 : 4)) & 15);
            ok &= is(cx, cy, x, y, colour(pal, n));
        }
    return ok;
}

/* The 9-bit colours as 8-bit: 3 bits v to v << 5 | v << 2 | v >> 1 */
static void test_channel_expansion(void)
{
    scr_init();
    scr_text(0, 0, " ", PAL_INV_WHITE);
    scr_text(1, 0, " ", PAL_INV_T1);
    shot_raster(rgb);
    CHECK(rgb[0][0][0] == 255 && rgb[0][0][1] == 255 && rgb[0][0][2] == 255);
    CHECK(rgb[7][15][0] == 36 && rgb[7][15][1] == 109 && rgb[7][15][2] == 255);   /* C_T1 (1, 3, 7) */
    CHECK(rgb[8][0][0] == 0 && rgb[8][0][1] == 0 && rgb[8][0][2] == 0);
}

/* A glyph: the font of the app, ink white on black paper */
static void test_glyph_from_font(void)
{
    const uint8_t *g = scr_font8(CH_A);
    uint8_t x, y;
    int ok = 1, ink = 0;

    scr_init();
    scr_text(0, 0, "A", PAL_WHITE);
    shot_raster(rgb);
    for (y = 0; y < 8; y++)
        for (x = 0; x < 8; x++) {
            ok &= is(0, 0, x, y, ((g[y] << x) & 0x80) ? C_WHITE : C_BLACK);
            ink += (g[y] << x) & 0x80 ? 1 : 0;
        }
    CHECK(ok && ink > 10);
    CHECK(rgb[1][2][0] == 255 && rgb[1][2][1] == 255 && rgb[1][2][2] == 255);   /* row 1 of A: 0x3C */
    CHECK(cell_all(1, 0, C_BLACK) && cell_all(79, 31, C_BLACK));
}

/* The art tiles: the bytes of scr.c (the seam), in the colours of the style */
static void test_art_tile_from_seam(void)
{
    uint8_t i;
    int block = 1, solid = 1;

    scr_art_defs(art);
    for (i = 0; i < 32; i++) {
        block &= art[TL_BLOCK][i] == (ART_INK << 4 | ART_INK);
        solid &= art[TL_SOLID + ART_RED][i] == (ART_RED << 4 | ART_RED);
    }
    CHECK(block && solid);
    CHECK(art[TL_FRAME_TL][0] == (ART_WHITE << 4 | ART_WHITE) && art[TL_FRAME_TL][31] == 0);
    scr_init();
    scr_tile(3, 2, TL_FRAME_TL, PAL_WHITE);
    scr_tile(4, 2, TL_STEP_ON, PAL_T2);
    scr_tile(5, 2, TL_RING_0 + 4, PAL_T3);
    scr_tile(6, 2, TL_BLOCK, PAL_RED);
    shot_raster(rgb);
    CHECK(cell_tile(3, 2, art[TL_FRAME_TL], PAL_WHITE));
    CHECK(cell_tile(4, 2, art[TL_STEP_ON], PAL_T2));
    CHECK(is(4, 2, 0, 3, C_T2) && is(4, 2, 0, 2, C_BLACK));
    CHECK(cell_tile(5, 2, art[TL_RING_0 + 4], PAL_T3));
    CHECK(cell_all(6, 2, C_RED));
}

/* PAL_INV_T1: black ink on the track 1 colour */
static void test_inverse_track(void)
{
    scr_init();
    scr_text(0, 5, " 1", PAL_INV_T1);
    shot_raster(rgb);
    CHECK(cell_all(0, 5, C_T1));
    CHECK(is(1, 5, 0, 0, C_T1) && is(1, 5, 3, 0, C_BLACK));    /* 1: row 0 is 0x18 */
}

/* The palette writes of a screen outside scr_styles (the logo of ABOUT: NR 0x43 the first tilemap palette, NR 0x40 the
 * index, NR 0x44 two bytes a colour, the index moving on) colour the cells of that style; the next scr_styles writes
 * the whole palette again */
static void test_palette_writes(void)
{
    static const uint8_t solid[32] = { 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33,
                                       0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33,
                                       0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33 };   /* index 3 */
    const uint16_t c = SCR_RGB(5, 2, 7), d = SCR_RGB(1, 6, 0);

    scr_init();
    memcpy(scr_tiledef(200), solid, 32);
    scr_tile(0, 0, 200, PAL_RED);
    scr_tile(1, 0, 200, PAL_WHITE);
    host_nr(0x43, 0x30);
    host_nr(0x40, (uint8_t)(PAL_RED << 4 | 2));
    host_nr(0x44, (uint8_t)(d >> 1));
    host_nr(0x44, (uint8_t)(d & 1));
    host_nr(0x44, (uint8_t)(c >> 1));             /* the index moved on to 3 */
    host_nr(0x44, (uint8_t)(c & 1));
    shot_raster(rgb);
    CHECK(cell_all(0, 0, c));
    CHECK(cell_all(1, 0, C_WHITE));               /* another style keeps its colours */
    host_nr(0x43, 0x20);                          /* another palette (the sprites): the tilemap keeps its colours */
    host_nr(0x40, (uint8_t)(PAL_RED << 4 | 3));
    host_nr(0x44, 0);
    host_nr(0x44, 0);
    shot_raster(rgb);
    CHECK(cell_all(0, 0, c));
    scr_styles(scr_styles_m2);
    shot_raster(rgb);
    CHECK(cell_all(0, 0, C_WHITE));
}

/* A tile a screen defines (scr_tiledef), over the art as over a free tile; scr_glyph_art and scr_glyph_big */
static void test_screen_tiles(void)
{
    const uint8_t *g = scr_font8(CH_A);
    uint8_t *d, x, y;
    int ok = 1, big = 1;

    scr_init();
    d = scr_tiledef(TL_RING_0);
    memset(d, ART_RED << 4 | ART_G4, 32);
    memset(scr_tiledef(TL_COUNT), ART_FULL << 4 | ART_FULL, 32);
    scr_tile(0, 0, TL_RING_0, PAL_WHITE);
    scr_tile(1, 0, TL_COUNT, PAL_T4);
    scr_glyph_art(TL_COUNT + 1, CH_A, ART_RED, ART_G1);
    scr_tile(2, 0, TL_COUNT + 1, PAL_WHITE);
    scr_glyph_big(TL_COUNT + 2, CH_A, ART_INK, ART_BG);
    scr_tile(3, 0, TL_COUNT + 2, PAL_T1);
    scr_tile(4, 0, TL_COUNT + 3, PAL_T1);
    scr_tile(3, 1, TL_COUNT + 4, PAL_T1);
    scr_tile(4, 1, TL_COUNT + 5, PAL_T1);
    shot_raster(rgb);
    CHECK(is(0, 0, 0, 0, C_RED) && is(0, 0, 1, 7, C_G4));
    CHECK(cell_all(1, 0, C_T4));
    for (y = 0; y < 8; y++)
        for (x = 0; x < 8; x++)
            ok &= is(2, 0, x, y, ((g[y] << x) & 0x80) ? C_RED : C_G1);
    CHECK(ok);
    for (y = 0; y < 16; y++)
        for (x = 0; x < 16; x++)
            big &= is((uint8_t)(3 + x / 8), (uint8_t)(y / 8), x & 7, y & 7,
                      ((g[y / 2] << (x / 2)) & 0x80) ? C_T1 : C_BLACK);
    CHECK(big);
}

/* The 9-bit colour of an 8-bit RRRGGGBB one: the low blue bit set when either blue bit is (NR 0x4A, the copper) */
static uint16_t c9(uint8_t c)
{
    return (uint16_t)(c << 1 | ((c & 3) ? 1 : 0));
}

/* Pixel (x, y) of the frame is the 9-bit colour c */
static int px(uint16_t x, uint16_t y, uint16_t c)
{
    const uint8_t *p = rgb[y][x];

    return p[0] == ch8(c >> 6) && p[1] == ch8(c >> 3) && p[2] == ch8(c);
}

/* The copper list n instructions of cop, written as lpic.c writes it (NR 0x61, 0x62, the bytes to NR 0x60), and run */
static void copper(const uint16_t *cop, uint8_t n)
{
    host_nr(0x61, 0);
    host_nr(0x62, 0);
    for (; n; n--, cop++) {
        host_nr(0x60, (uint8_t)(*cop >> 8));
        host_nr(0x60, (uint8_t)*cop);
    }
    host_nr(0x61, 0);
    host_nr(0x62, 0xC0);
}

/* The install screen as the Next composes it: the tilemap over Layer 2 (256 x 192 in the window x 64..575, y 32..223,
 * each pixel doubled across) where a cell colour is not index 15, the copper colour of the line (copper line 0 on
 * frame line 32; above it the last band) where neither shows; with the copper stopped NR 0x4A; the tilemap off shows
 * no cell; bank 37 is the picture */
static void test_layer2_and_border(void)
{
    static const uint16_t cop[4] = { LPIC_MOVE(LPIC_C_RED), LPIC_WAIT(8), LPIC_MOVE(LPIC_C_CYAN), LPIC_HALT };
    const uint8_t *g = scr_font8(CH_A);
    uint16_t x, y, i;
    int ok = 1, win = 1;

    scr_init();
    memset(scr_tiledef(255), 0xFF, 32);           /* index 15 throughout: transparent */
    scr_tfill(0, 0, SCR_W, SCR_H, 255, PAL_WHITE);
    scr_fill(8, 26, 64, 1, CH_SPACE, PAL_WHITE);   /* a panel row over the picture */
    scr_text(8, 26, "A", PAL_WHITE);
    for (y = 0; y < LPIC_LINES; y++)
        for (x = 0; x < 256; x++) {
            host_l2[y][x] = (uint8_t)(x + 3 * y);
            host_pic[y][x] = (uint8_t)(x ^ y);
        }
    for (i = 0; i < 256; i++)
        host_l2pal[i] = (uint16_t)((i * 37 + 5) & 0x1FF);
    host_nr(0x12, LPIC_L2BANK);
    host_nr(0x69, 0x80);
    copper(cop, 4);
    shot_raster(rgb);
    CHECK(px(64, 32, host_l2pal[host_l2[0][0]]) && px(65, 32, host_l2pal[host_l2[0][0]]));
    CHECK(px(66, 32, host_l2pal[host_l2[0][1]]));
    CHECK(px(575, 223, host_l2pal[host_l2[191][255]]) && px(301, 100, host_l2pal[host_l2[68][118]]));
    CHECK(px(0, 40, c9(LPIC_C_CYAN)) && px(639, 40, c9(LPIC_C_CYAN)));     /* copper line 8 */
    CHECK(px(0, 39, c9(LPIC_C_RED)) && px(63, 32, c9(LPIC_C_RED)));        /* lines 7 and 0 */
    CHECK(px(0, 0, c9(LPIC_C_CYAN)) && px(320, 31, c9(LPIC_C_CYAN)));      /* above: the last band */
    CHECK(px(320, 224, c9(LPIC_C_CYAN)) && px(576, 100, c9(LPIC_C_CYAN)));
    for (y = 0; y < 8; y++)                       /* the panel: its text, over the picture */
        for (x = 0; x < 8; x++)
            ok &= is(8, 26, (uint8_t)x, (uint8_t)y, ((g[y] << x) & 0x80) ? C_WHITE : C_BLACK);
    CHECK(ok && cell_all(9, 26, C_BLACK));
    host_nr(0x12, LPIC_BANK);                     /* the picture banks */
    shot_raster(rgb);
    CHECK(px(64, 32, host_l2pal[host_pic[0][0]]) && px(301, 100, host_l2pal[host_pic[68][118]]));
    host_nr(0x69, 0);                             /* Layer 2 off: the window shows the fallback */
    shot_raster(rgb);
    for (x = 64; x < 576; x++)
        win &= px(x, 32, c9(LPIC_C_RED)) && px(x, 40, c9(LPIC_C_CYAN)) && px(x, 223, c9(LPIC_C_CYAN));
    CHECK(win);
    host_nr(0x62, 0);                             /* the copper stopped: NR 0x4A */
    host_nr(0x4A, LPIC_C_YELLOW);
    shot_raster(rgb);
    CHECK(px(0, 0, c9(LPIC_C_YELLOW)) && px(64, 32, c9(LPIC_C_YELLOW)) && px(639, 255, c9(LPIC_C_YELLOW)));
    CHECK(cell_all(9, 26, C_BLACK));
    host_nr(0x6B, 0);                             /* the tilemap off: no cell shows */
    shot_raster(rgb);
    CHECK(cell_all(9, 26, c9(LPIC_C_YELLOW)) && cell_all(0, 0, c9(LPIC_C_YELLOW)));
    host_nr(0x4A, 0);
    host_nr(0x6B, TM_ON_80X32);
}

/* The app as scr_init leaves it: the tilemap on (NR 0x6B), the fallback black (NR 0x4A) */
static void test_init_tilemap_on(void)
{
    host_nr(0x6B, 0);
    host_nr(0x4A, LPIC_C_RED);
    scr_init();
    CHECK(host_reg[0x6B] == TM_ON_80X32 && host_reg[0x4A] == 0);
}

/* What a screen reads of the art (cards.c copies the frame) is the art, as on the Next */
static void test_tiledef_holds_art(void)
{
    scr_art_defs(art);
    scr_init();
    CHECK(memcmp(scr_tiledef(TL_FRAME_TL), art[TL_FRAME_TL], 32) == 0);
    CHECK(memcmp(scr_tiledef(TL_FIRST), art[TL_FIRST], (size_t)(TL_COUNT - TL_FIRST) * 32) == 0);
}

int main(void)
{
    RUN(test_channel_expansion);
    RUN(test_glyph_from_font);
    RUN(test_art_tile_from_seam);
    RUN(test_inverse_track);
    RUN(test_screen_tiles);
    RUN(test_tiledef_holds_art);
    RUN(test_palette_writes);
    RUN(test_init_tilemap_on);
    RUN(test_layer2_and_border);
    T_DONE();
}
