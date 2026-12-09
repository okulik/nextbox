/* SPDX-License-Identifier: GPL-3.0-only */
/* savel: see savel.h. An empty row until T11. No apostrophes in this file (z88dk pragma pre-pass). */
#include <stdint.h>
#include "savel.h"
#include "cards.h"

/* The screen bank SB_SONG (screens.h) */
#ifdef __SDCC
#pragma codeseg BANK_30
#pragma constseg BANK_30
#endif

void savel_open(void)
{
    app_screen = SCREEN_SAVE;
}

void savel_draw(const sl_view_t *v, sl_diff_t d, uint8_t full)
{
    (void)v;
    (void)d;
    (void)full;
}

uint8_t savel_key(act_t a, uint8_t rep)
{
    (void)a;
    (void)rep;
    return 0;
}

void savel_help(const char *msg)
{
    (void)msg;
}
