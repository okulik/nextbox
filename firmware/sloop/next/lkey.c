/* SPDX-License-Identifier: GPL-3.0-only */
/* lkey: see lkey.h. No apostrophes in this file (z88dk pragma pre-pass). */
#include <stdint.h>
#include "scr.h"
#include "cards.h"
#include "steps.h"                    /* steps_from: the origin of the layers */
#include "screens.h"                  /* app_link */
#include "lkey.h"
#include "../proto/sloop_cmd.h"

/* The screen bank SB_SONG (screens.h), with savel.c and song.c */
#ifdef __SDCC
#pragma codeseg BANK_30
#pragma constseg BANK_30
#endif

void lkey_open(void)
{
    if (!SCREEN_IS_LAYER(app_screen))     /* over another layer: its origin stays (the layers replace each other) */
        steps_from = app_screen;
    app_screen = SCREEN_KEY;
}

void lkey_help(const char *msg)
{
    scr_fill(0, SCR_H - 1, SCR_W, 1, CH_SPACE, PAL_HELP);
    if (msg)
        scr_text(1, SCR_H - 1, msg, PAL_MSG);
    else
        scr_text(1, SCR_H - 1, "S+K OR BREAK: CLOSE", PAL_HELP);
}

void lkey_tab_draw(const sl_view_t *v, sl_diff_t diff, uint8_t full)
{
    (void)v;
    (void)diff;
    if (!full)
        return;
    scr_fill(0, 0, SCR_W, SCR_H, CH_SPACE, PAL_WHITE);
    scr_text(1, 0, "KEY", PAL_WHITE);
    lkey_help(0);
}

uint8_t lkey_tab_key(act_t a, uint8_t rep)
{
    (void)rep;
    switch (a.k) {
    case ACT_DIAL_PREV:
    case ACT_DIAL_NEXT:
    case ACT_DIAL_CHANGE:                 /* the layer owns the knobs */
        return 1;
    case ACT_LAYER:
        if (a.arg != LET_K)
            return 0;                     /* another layer: main opens it over this one */
        /* fall through: S+K closes the layer, as BREAK */
    case ACT_HOME:
        app_screen = steps_from;
        return 1;
    default:
        return 0;
    }
}

void lkey_leave(void)
{
    scr_fill(0, 0, SCR_W, SCR_H, CH_SPACE, PAL_WHITE);
}
