/* SPDX-License-Identifier: GPL-3.0-only */
/* shared: see shared.h. The drawing helpers more than one screen bank uses. No apostrophes in this file (z88dk
 * pragma pre-pass). */
#include <stdint.h>
#include "scr.h"
#include "shared.h"

#ifdef __SDCC
#pragma codeseg PAGE_56
#pragma constseg PAGE_56
#endif

#define CH_0      48
#define CH_MINUS  45

#ifndef __SDCC
uint8_t sh_pat[4][1024];          /* PAT(k) on the host */
#endif

/* moved from tracks.c (tracks_int) */
char *sh_int(char *b, int16_t v)
{
    uint8_t i = 6;
    uint16_t u = v < 0 ? (uint16_t)0 - (uint16_t)v : (uint16_t)v;

    b[6] = 0;
    do {
        b[--i] = (char)(CH_0 + u % 10);
        u /= 10;
    } while (u);
    if (v < 0)
        b[--i] = CH_MINUS;
    return b + i;
}
