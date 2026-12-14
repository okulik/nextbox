/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of the screen calls through scr_host.c: cells land where scr.h says, and a cell outside 80 x 32 is
 * ignored (on the Next, row 32 and on would be the stack at 0x5400). */
#include <stdint.h>
#include <string.h>
#include "t.h"
#include "scr_host.h"
#include "sloop_font8.h"

static uint8_t snap_ch[SCR_H][SCR_W], snap_pal[SCR_H][SCR_W];

static void snap(void)
{
    memcpy(snap_ch, host_ch, sizeof snap_ch);
    memcpy(snap_pal, host_pal, sizeof snap_pal);
}

static int unchanged(void)
{
    return memcmp(snap_ch, host_ch, sizeof snap_ch) == 0 && memcmp(snap_pal, host_pal, sizeof snap_pal) == 0;
}

static void test_init_clears(void)
{
    memset(host_ch, 0x77, sizeof host_ch);
    scr_init();
    CHECK(host_styles == scr_styles_m2);
    CHECK(strcmp(host_row(0), "                                                                                ") == 0);
    CHECK(host_ch[31][79] == 0 && host_pal[31][79] == PAL_WHITE);
}

static void test_text_and_tiles(void)
{
    scr_init();
    scr_text(5, 4, "808 BOOM", PAL_T1);
    CHECK(strncmp(host_row(4) + 5, "808 BOOM ", 9) == 0);
    CHECK(host_ch[4][5] == 56 - 32 && host_pal[4][5] == PAL_T1);
    scr_tile(10, 6, TL_STEP_ON, PAL_T2);
    CHECK(host_ch[6][10] == TL_STEP_ON && host_pal[6][10] == PAL_T2);
    CHECK(host_row(6)[10] == HOST_ART);
    scr_put(0, 1, 7, PAL_G3);                       /* outside 32..127: a space */
    CHECK(host_ch[1][0] == 0 && host_pal[1][0] == PAL_G3);
    scr_fill(0, 31, SCR_W, 1, CH_SPACE, PAL_HELP);
    CHECK(host_pal[31][0] == PAL_HELP && host_pal[31][79] == PAL_HELP && host_pal[30][79] == PAL_WHITE);
}

static void test_out_of_range_ignored(void)
{
    scr_init();
    snap();
    scr_tile(SCR_W, 0, TL_BLOCK, PAL_RED);          /* would be (0, 1) in a flat map */
    scr_tile(255, 3, TL_BLOCK, PAL_RED);
    scr_tile(0, SCR_H, TL_BLOCK, PAL_RED);          /* the stack on the Next */
    scr_tile(79, 255, TL_BLOCK, PAL_RED);
    scr_put(0, SCR_H, 65, PAL_RED);
    CHECK(unchanged());
    scr_text(77, 2, "ABCDEF", PAL_RED);             /* clipped at column 79, nothing on row 3 */
    CHECK(strncmp(host_row(2) + 77, "ABC", 3) == 0);
    CHECK(host_ch[3][0] == 0 && host_pal[3][0] == PAL_WHITE);
    scr_init();
    scr_fill(70, 30, 20, 5, 88, PAL_RED);           /* only 70..79 x 30..31 */
    CHECK(host_ch[30][70] == 88 - 32 && host_ch[31][79] == 88 - 32);
    CHECK(host_ch[29][79] == 0 && host_ch[30][69] == 0);
    CHECK(host_ch[31][0] == 0 && host_ch[31][9] == 0 && host_ch[0][0] == 0);
}

/* scr_glyphs defines no tile past 255: tile 256 would be 0x8000, outside bank 5 (scr.c uses SCR_GLYPHS_FIT) */
static void test_glyphs_fit(void)
{
    CHECK(SCR_GLYPHS_FIT(0, 96) == 96);
    CHECK(SCR_GLYPHS_FIT(139, 58) == 58);
    CHECK(SCR_GLYPHS_FIT(197, 58) == 58);      /* a table of 58 glyphs: 197..254 */
    CHECK(SCR_GLYPHS_FIT(198, 58) == 58);      /* ends at 255 exactly */
    CHECK(SCR_GLYPHS_FIT(199, 58) == 57);
    CHECK(SCR_GLYPHS_FIT(221, 58) == 35);      /* the T16 bug: ALT_ODD at TL_COUNT + 58 */
    CHECK(SCR_GLYPHS_FIT(255, 255) == 1);
}

/* The app font is unscii-8 (the owner, at the font comparison of plan 3 task 13F): its A, its S (rows 0..6, where
 * the OR font kept rows 1..5) and its own solid square at 127, 6 x 6, the fill of the DELETE ring */
static void test_font_is_unscii(void)
{
    static const uint8_t a[8] = { 0x18, 0x3C, 0x66, 0x66, 0x7E, 0x66, 0x66, 0x00 };
    static const uint8_t sq[8] = { 0x00, 0x7E, 0x7E, 0x7E, 0x7E, 0x7E, 0x7E, 0x00 };

    CHECK(strcmp(SL_FONT8_METHOD, "unscii") == 0);
    CHECK(memcmp(scr_font8(CH_A), a, 8) == 0);
    CHECK(scr_font8(83)[0] != 0 && scr_font8(83)[6] != 0 && scr_font8(83)[7] == 0);
    CHECK(memcmp(scr_font8(127), sq, 8) == 0);
}

int main(void)
{
    RUN(test_init_clears);
    RUN(test_text_and_tiles);
    RUN(test_out_of_range_ignored);
    RUN(test_glyphs_fit);
    RUN(test_font_is_unscii);
    T_DONE();
}
