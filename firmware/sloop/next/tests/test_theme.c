/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of theme.h (COLOR on the page screens, spec 10.20 row 180): the style table and the greys of the art
 * tiles each theme loads, through the host screen (scr_host.c: host_styles, host_art). */
#include <stdint.h>
#include <string.h>
#include "t.h"
#include "scr_host.h"
#include "../theme.h"

/* SLOOP gfx.c PALETTES, its five steps at RGB333 (round(c * 7 / 255)) */
#define G0 SCR_RGB(0, 1, 0)
#define G1 SCR_RGB(0, 2, 1)
#define G2 SCR_RGB(0, 4, 1)
#define G4 SCR_RGB(3, 7, 4)

static int same_style(const scr_style_t *a, const scr_style_t *b)
{
    return a->bg == b->bg && a->ink == b->ink && a->full == b->full && a->mid == b->mid && a->dim == b->dim;
}

static int styles_are_m2(void)
{
    uint8_t i;

    for (i = 0; i < 16; i++)
        if (!same_style(&host_styles[i], &scr_styles_m2[i]))
            return 0;
    return 1;
}

static int art_is(uint16_t a, uint16_t b, uint16_t c, uint16_t d)
{
    return host_art[0] == a && host_art[1] == b && host_art[2] == c && host_art[3] == d;
}

/* MONO (4, the default of SLOOP) is the table of today: scr_styles_m2 and its greys, the titles and labels in their
 * styles of today; a theme past 4 is MONO too */
static void test_mono_is_todays_table(void)
{
    theme_styles(TH_GREEN);
    CHECK(!styles_are_m2());
    theme_styles(TH_MONO);
    CHECK(host_styles == scr_styles_m2 && styles_are_m2());
    CHECK(art_is(C_G1, C_G2, C_G3, C_G4));
    CHECK(TH_TITLE(TH_MONO) == PAL_G4 && TH_LABEL(TH_MONO) == PAL_G3);
    theme_styles(TH_AMBER);
    theme_styles(9);
    CHECK(styles_are_m2() && art_is(C_G1, C_G2, C_G3, C_G4));
    CHECK(TH_TITLE(9) == PAL_G4 && TH_LABEL(9) == PAL_G3);
}

/* GREEN: the roles of SLOOP classic pages (ui_draw.c): rules and boxes from step 0 (the greys G1 and G2 of the art
 * tiles; the box of the card with the frame from step 2), units and dim text from step 1 (PAL_G3), titles and labels
 * without a knob colour from step 2 (TH_TITLE, TH_LABEL: TH_S2), values from step 4 (PAL_G4, and the G4 of the art,
 * the transport); white stays white */
static void test_green_ramp_roles(void)
{
    theme_styles(TH_GREEN);
    CHECK(art_is(G0, G0, G2, G4));
    CHECK(host_styles[PAL_G3].ink == G1 && host_styles[PAL_G3].bg == C_BLACK);
    CHECK(TH_TITLE(TH_GREEN) == TH_S2 && TH_LABEL(TH_GREEN) == TH_S2);
    CHECK(host_styles[TH_S2].ink == G2 && host_styles[TH_S2].bg == C_BLACK);
    CHECK(host_styles[PAL_G4].ink == G4 && host_styles[PAL_G4].bg == C_BLACK);
    CHECK(host_styles[PAL_HELP].bg == G0 && host_styles[PAL_HELP].ink == G1);   /* the GLOBAL tag */
    CHECK(host_styles[PAL_MSG].bg == G0 && host_styles[PAL_MSG].ink == C_WHITE);   /* the tab of HOME */
    CHECK(same_style(&host_styles[PAL_WHITE], &scr_styles_m2[PAL_WHITE]));
    CHECK(same_style(&host_styles[PAL_INV_WHITE], &scr_styles_m2[PAL_INV_WHITE]));
    /* the others from their own ramps: AMBER values (255,166,40), RED units (100,18,14), CYAN rules (0,30,50) */
    theme_styles(TH_AMBER);
    CHECK(host_styles[PAL_G4].ink == SCR_RGB(7, 5, 1));
    theme_styles(TH_RED);
    CHECK(host_styles[PAL_G3].ink == SCR_RGB(3, 0, 0));
    theme_styles(TH_CYAN);
    CHECK(host_art[0] == SCR_RGB(0, 1, 1));
}

/* The knob colours never change: the track styles, and their inverse, are those of today in every theme */
static void test_knob_colours_unchanged(void)
{
    uint8_t t, k;

    for (t = 0; t <= TH_MONO; t++) {
        theme_styles(t);
        for (k = 0; k < 4; k++) {
            CHECK(same_style(&host_styles[PAL_T(k)], &scr_styles_m2[PAL_T(k)]));
            CHECK(same_style(&host_styles[PAL_INV_T(k)], &scr_styles_m2[PAL_INV_T(k)]));
        }
    }
}

/* The screens with a theme (their leave keeps the styles when the next one has one too) */
static void test_theme_screens(void)
{
    CHECK(TH_SCREEN(SCREEN_PAGES) && TH_SCREEN(SCREEN_HOME) && TH_SCREEN(SCREEN_ABOUT) && TH_SCREEN(SCREEN_CARDS));
    CHECK(!TH_SCREEN(SCREEN_TRACKS) && !TH_SCREEN(SCREEN_REC) && !TH_SCREEN(SCREEN_STEPS) && !TH_SCREEN(SCREEN_MIX));
}

int main(void)
{
    RUN(test_mono_is_todays_table);
    RUN(test_green_ramp_roles);
    RUN(test_knob_colours_unchanged);
    RUN(test_theme_screens);
    T_DONE();
}
