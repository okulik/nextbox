/* SPDX-License-Identifier: GPL-3.0-only */
/* theme: COLOR of HOME on the page screens (spec 10.20 row 180): SLOOP colour theme, gfx.c PALETTES (GREEN, AMBER,
 * CYAN, RED, MONO; sl_view_t.theme, SLS_THEME), on the screens with a theme: the page screens (pages.c), SAVE pages
 * (cards.c), HOME and ABOUT (home.c). A static header: each of those files includes it, in its own bank (banks never
 * call each other), so each bank has its own copy. Include it after the codeseg and constseg pragmas of the file, so
 * the code and the ramps go to its bank. No variables here: zsdcc puts C variables in the resident memory.
 *
 * theme_styles(theme) loads the styles of a theme, on every full draw of those screens. A theme recolours what
 * SLOOP theme recolours, its five steps (faintest .. strongest) in the roles of SLOOP classic pages (ui_draw.c):
 *   - rules and boxes from step 0: the greys G1 and G2 of the art tiles (TL_RULE, the box of a card, the footer
 *     steps that are off); the box of the card with the frame, the grey G3 of the art, from step 2, so it stays the
 *     lighter one;
 *   - units and dim text from step 1: PAL_G3 (the units, the footer page, the dim tabs and help of HOME), and the
 *     G3 on G1 of PAL_HELP (the GLOBAL tag) on step 0;
 *   - titles and labels without a knob colour from step 2: TH_TITLE and TH_LABEL, the style TH_S2;
 *   - values from step 4: PAL_G4, and the grey G4 of the art (the transport, stopped).
 * White stays white (what you touch), and so does every knob colour: the track styles are never changed. MONO (4,
 * SLOOP default) loads scr_styles_m2, the table of today, so nothing changes until a theme is picked. TH_TITLE and
 * TH_LABEL are the styles of the titles (G4 today) and the labels (G3 today) in a theme: TH_S2 in GREEN .. RED, their
 * styles of today in MONO.
 *
 * The greys of the art (ART_G1 .. ART_G4) are the same in every style, and scr_styles writes those of today: a theme
 * writes its own into the palette after it (on the host, into host_art of tests/scr_host.c). scr_styles of any other
 * screen writes those of today again. A screen with a theme loads scr_styles_m2 when it goes to a screen without one
 * (TH_SCREEN), and keeps its styles for one with one, which loads them again on its full draw.
 *
 * Portable C. No apostrophes in this file (z88dk pragma pre-pass). */
#ifndef SLOOP_THEME_H
#define SLOOP_THEME_H
#include <stdint.h>
#include <string.h>
#include "scr.h"
#include "cards.h"
#ifdef __SDCC
#include <arch/zxn.h>
#endif

#define TH_GREEN 0
#define TH_AMBER 1
#define TH_CYAN  2
#define TH_RED   3
#define TH_MONO  4                /* SLOOP default, and any value past it */

/* The style of the titles and labels in a theme (step 2): PAL_REC, which no screen with a theme uses */
#define TH_S2 PAL_REC
#define TH_TITLE(t) ((t) < TH_MONO ? TH_S2 : PAL_G4)
#define TH_LABEL(t) ((t) < TH_MONO ? TH_S2 : PAL_G3)

/* The screens with a theme */
#define TH_SCREEN(s) ((s) == SCREEN_PAGES || (s) == SCREEN_HOME || (s) == SCREEN_ABOUT || (s) == SCREEN_CARDS)

/* gfx.c PALETTES, the four themes but MONO, each its five steps at RGB333 (round(c * 7 / 255) of the 8-bit values
 * there, as scr.h does) */
static const uint16_t TH_RAMP[4 * 5] = {
    SCR_RGB(0, 1, 0), SCR_RGB(0, 2, 1), SCR_RGB(0, 4, 1), SCR_RGB(2, 5, 3), SCR_RGB(3, 7, 4),   /* GREEN */
    SCR_RGB(2, 1, 0), SCR_RGB(3, 1, 0), SCR_RGB(5, 2, 0), SCR_RGB(6, 3, 0), SCR_RGB(7, 5, 1),   /* AMBER */
    SCR_RGB(0, 1, 1), SCR_RGB(0, 2, 3), SCR_RGB(0, 3, 4), SCR_RGB(2, 5, 6), SCR_RGB(4, 6, 7),   /* CYAN */
    SCR_RGB(1, 0, 0), SCR_RGB(3, 0, 0), SCR_RGB(5, 1, 1), SCR_RGB(6, 2, 1), SCR_RGB(7, 3, 3),   /* RED */
};

#ifdef __SDCC
#define TH_FN static
#else
extern uint16_t host_art[4];      /* tests/scr_host.c: the greys of the art as loaded last */
#define TH_FN static __attribute__((unused))   /* a host test may include it for the macros only */
#endif

/* The ramps: a function, as zsdcc may split a banked address into bytes (docs/next-memory.md) */
TH_FN const uint16_t *th_ramp(void)
{
    return TH_RAMP;
}

/* The greys of the art, ART_G1 .. ART_G4 of every style, from g */
TH_FN void th_art(const uint16_t *g)
{
#ifdef __SDCC
    uint8_t n, k;

    ZXN_NEXTREG(0x43, 0x30);      /* the first tilemap palette, auto-increment (scr.c PAL_CTRL_TM1) */
    for (n = 0; n < 16; n++) {
        ZXN_NEXTREGA(0x40, (uint8_t)(n << 4 | ART_G1));
        for (k = 0; k < 4; k++) {
            ZXN_NEXTREGA(0x44, (uint8_t)(g[k] >> 1));   /* RRRGGGBB, then the low blue bit (scr.c pal_write) */
            ZXN_NEXTREGA(0x44, (uint8_t)(g[k] & 1));
        }
    }
#else
    memcpy(host_art, g, sizeof host_art);
#endif
}

TH_FN void theme_styles(uint8_t theme)
{
#ifdef __SDCC
    scr_style_t t[16];
#else
    static scr_style_t t[16];     /* the host screen keeps the pointer */
#endif
    const uint16_t *r;
    uint16_t g[4];

    if (theme >= TH_MONO) {
        scr_styles(scr_styles_m2);
        return;
    }
    r = th_ramp() + 5 * theme;
    memcpy(t, scr_styles_m2, sizeof t);
    t[PAL_G3].ink = r[1];
    t[PAL_G4].ink = r[4];
    t[TH_S2].bg = C_BLACK;
    t[TH_S2].ink = r[2];
    t[PAL_HELP].bg = r[0];
    t[PAL_HELP].ink = r[1];
    t[PAL_MSG].bg = r[0];
    scr_styles(t);
    g[0] = g[1] = r[0];
    g[2] = r[2];
    g[3] = r[4];
    th_art(g);
}

#endif
