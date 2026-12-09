/* SPDX-License-Identifier: GPL-3.0-only */
/* song: see song.h. An empty row until T11. No apostrophes in this file (z88dk pragma pre-pass). */
#include <stdint.h>
#include "song.h"
#include "cards.h"

/* The screen bank SB_SONG (screens.h) */
#ifdef __SDCC
#pragma codeseg BANK_30
#pragma constseg BANK_30
#endif

void song_open(void)
{
    app_screen = SCREEN_SONG;
}

void song_draw(const sl_view_t *v, sl_diff_t d, uint8_t full)
{
    (void)v;
    (void)d;
    (void)full;
}

uint8_t song_key(act_t a, uint8_t rep)
{
    (void)a;
    (void)rep;
    return 0;
}

void song_help(const char *msg)
{
    (void)msg;
}
