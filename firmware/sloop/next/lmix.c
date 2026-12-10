/* SPDX-License-Identifier: GPL-3.0-only */
/* lmix: see lmix.h; the cells are those of layout.h (LP_*). The tiles, their colours and the dials are ported from
 * SLOOP ui_layers.c:961 layer_screen_draw (LY_MIX), on the cells of the mockup m5-performance.html (screen 4); the
 * full draw, the header, a tile, a dial and the help line are those of lpunch.c (lpunch.h, the same bank). No
 * apostrophes in this file (z88dk pragma pre-pass).
 *
 * zsdcc and the banked addresses (as savel.c): the tables of this bank are passed as arguments, never indexed in
 * line or kept in a local. */
#include <stdint.h>
#include <string.h>
#include "scr.h"
#include "layout.h"
#include "cards.h"
#include "steps.h"                    /* steps_from: the origin of the layers */
#include "screens.h"                  /* app_link, app_vals */
#include "shared.h"
#include "savel.h"
#include "vals.h"
#include "kbd.h"
#include "lpunch.h"                   /* lp_*: the same bank */
#include "lmix.h"
#include "../proto/sloop_cmd.h"
#define SL_IDS_NO_NAMES
#define SL_IDS_NO_LANES
#include "sloop_ids.h"                /* SL_P_LEVEL, SL_G_DRLVL */

/* The screen bank SB_SONG (screens.h), with savel.c, song.c and lpunch.c */
#ifdef __SDCC
#pragma codeseg BANK_30
#pragma constseg BANK_30
#endif

static const char KEYS[] = "1234QWERASDFZXCV";
/* The dials (vals.h), as SLOOP ui_layers.c:565: the levels of tracks 1-3 (SL_P_LEVEL of each, the track the dial
 * is: lmix_tab_key) and of the drum track (SL_G_DRLVL) */
static const val_t V_MIX[4] = {
    { VK_PARAM, SL_P_LEVEL, 0, 0 },
    { VK_PARAM, SL_P_LEVEL, 1, 0 },
    { VK_PARAM, SL_P_LEVEL, 2, 0 },
    { VK_GLOBAL, SL_G_DRLVL, 3, 0 },
};
static const char HELP[] = "1-4 MUTE  Q-R SOLO  A FILL  S BAR  V TAP  ARROWS LEVELS  S+G CLOSE";

static void use(const val_t *t)
{
    if (app_vals.tab != t || app_vals.n != 4)
        vals_set(&app_vals, t, 4);
}

/* Tile i (SLOOP LY_MIX) from the mutes (bit k track k), the solos, the fills (SLS_MF_*), the beat flash, the tempo */
static void tile(uint8_t i, uint8_t mute, uint8_t solo, uint8_t fills, uint8_t flash, int16_t bpm)
{
    uint8_t k = i & 3, pal = PL_TILE, kpal = PAL_HELP, band = 0, bpal, on = 0;
    char b[8], t[7];

    b[0] = 0;
    if (i < 8) {                          /* MUTE 1-4, SOLO 1-4 */
        strcpy(b, i < 4 ? "MUTE 1" : "SOLO 1");
        b[5] = (char)(CH_1 + k);
    }
    if (i < 4) {                          /* the track colour, G2 when muted */
        pal = kpal = ((mute >> k) & 1) ? PL_MUTED : PAL_INV_T(k);
    } else if (i < 8) {                   /* white when on, else the band of the track */
        on = (solo >> k) & 1;
        band = LPT_BAND;
    } else if (i == 8) {                  /* FILL: white while a fill plays */
        strcpy(b, "FILL");
        on = (fills & SLS_MF_NOW) != 0;
    } else if (i == 9) {                  /* BAR: white while the fill bar plays, a white band while armed */
        strcpy(b, "BAR");
        on = (fills & SLS_MF_BAR) != 0;
        if (fills & SLS_MF_ARM)
            band = LPT_BAND_W;
    } else if (i == 14) {                 /* C: TAP> points at V */
        strcpy(b, "TAP>");
        pal = PAL_G4;
        kpal = PAL_G3;
    } else if (i == 15) {                 /* V: the tempo, white on the beat */
        strcpy(b, sh_int(t, bpm < 0 ? 0 : bpm > 999 ? 999 : bpm));
        pal = kpal = flash ? PAL_INV_WHITE : PL_BPM;
    }
    if (on) {
        pal = kpal = PAL_INV_WHITE;
        band = 0;
    }
    bpal = band == LPT_BAND ? PAL_INV_T(k) : band ? PAL_WHITE : pal;
    lp_tile(LP_MTILE_X(i), LP_TILE_Y(i >> 2), LP_MTILE_W, band, bpal, lp_at((const uint8_t *)KEYS, i), kpal, b, pal);
}

void lmix_open(void)
{
    if (!SCREEN_IS_LAYER(app_screen))     /* over another layer: its origin stays (the layers replace each other) */
        steps_from = app_screen;
    app_screen = SCREEN_MIX;
}

void lmix_help(const char *msg)
{
    lp_msg(msg, HELP);
}

void lmix_tab_draw(const sl_view_t *v, sl_diff_t diff, uint8_t full)
{
    uint8_t valid = v && v->view == SLV_MIX, f, i, mute = 0, solo = 0, fills = 0, flash = 0;
    int16_t bpm = 0;
    char b[2], n[8], t[7];

    use(V_MIX);
    if (full) {
        lp_full("MIX", PAL_WHITE);
        sv_put(LP_SUB_X, LP_SUB_Y, LP_SUB_W, 0, "MUTE  SOLO  FILL  TAP", PAL_G4);
        diff = SLD_ALL;
    }
    f = lp_frame(app_vals.sel);
    if (diff & (SLD_HEAD | SLD_VALS | SLD_TRK(0) | SLD_TRK(1) | SLD_TRK(2) | SLD_TRK(3))) {
        if (v) {
            for (i = 0; i < 4; i++)
                if (v->trk[i].flags & SLS_TF_MUTE)
                    mute |= (uint8_t)(1 << i);
            solo = v->solo;
            bpm = v->bpm;
            if (valid) {
                fills = (uint8_t)v->vals[4];
                flash = v->vals[5] != 0;
            }
        }
        for (i = 0; i < 16; i++)
            tile(i, mute, solo, fills, flash, bpm);
    }
    if (f || (diff & SLD_VALS)) {
        b[1] = 0;
        for (i = 0; i < 4; i++) {
            b[0] = (char)(CH_1 + i);
            n[0] = 0;
            if (valid)
                strcpy(n, sh_int(t, v->vals[i]));
            lp_dial(i, b, n, app_vals.sel, f);
        }
    }
    if (diff & (SLD_HEAD | SLD_POS))
        lp_head(v);
    lp_tick(HELP);
}

uint8_t lmix_tab_key(act_t a, uint8_t rep)
{
    uint8_t k;

    (void)rep;
    use(V_MIX);
    switch (a.k) {
    case ACT_OCT_DN:
    case ACT_OCT_UP:                      /* 1 is a tile here: no octave */
        return 1;
    case ACT_DIAL_PREV:
    case ACT_DIAL_NEXT:
        vals_walk(&app_vals, a.k == ACT_DIAL_PREV ? -1 : 1);
        return 1;
    case ACT_DIAL_CHANGE:                 /* the level of the track of the dial, sent at once for that track (main
                                           * would send a pending sum for the selected one); a full ring drops it */
        k = app_vals.sel;
        if (app_vals.pend && !vals_flush(&app_vals, kbd_track, app_link.send))
            app_vals.pend = 0;            /* a sum of the screen before (a key of the same frame): its own track */
        vals_step(&app_vals, a.arg, k, app_link.send);
        if (!vals_flush(&app_vals, k, app_link.send))
            app_vals.pend = 0;
        return 1;
    case ACT_LAYER:
        if (a.arg != LET_G)
            return 0;                     /* another layer: main opens it over this one */
        /* fall through: S+G closes the layer, as BREAK */
    case ACT_HOME:
        app_screen = steps_from;
        return 1;
    default:
        return 0;
    }
}

void lmix_leave(void)
{
    scr_fill(0, 0, SCR_W, SCR_H, CH_SPACE, PAL_WHITE);
    scr_styles(scr_styles_m2);
}
