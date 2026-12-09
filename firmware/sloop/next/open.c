/* SPDX-License-Identifier: GPL-3.0-only */
/* open: see open.h. An empty row until T13. No apostrophes in this file (z88dk pragma pre-pass). */
#include <stdint.h>
#include "open.h"
#include "cards.h"

/* The screen bank SB_OPEN (screens.h) */
#ifdef __SDCC
#pragma codeseg BANK_32
#pragma constseg BANK_32
#endif

void open_open(void)
{
    app_screen = SCREEN_OPEN;
}

void open_draw(const sl_view_t *v, sl_diff_t d, uint8_t full)
{
    (void)v;
    (void)d;
    (void)full;
}

uint8_t open_key(act_t a, uint8_t rep)
{
    (void)a;
    (void)rep;
    return 0;
}

void open_help(const char *msg)
{
    (void)msg;
}
