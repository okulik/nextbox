/* SPDX-License-Identifier: MIT */
/* Page rules, see pages.h. No apostrophes in this file (z88dk pragma pre-pass). */
#ifndef __SDCC
#include <stdint.h>
#endif
#include "pages.h"

uint8_t pg_ok(uint8_t p, uint8_t dev, const uint8_t *banks)
{
    if (p == 32 || (p >= 40 && p <= 43))
        return 0;
    if (p == 10 || p == 11 || p == 14)
        return 0;
    if (p == dev || p >= 224)
        return 0;
    if (banks != NULL && banks[p >> 1] != 0)
        return 0;
    return 1;
}

#if defined(NB_EMU) || !defined(__SDCC)
/* pg_ok refuses 224 and up, so the search ends when the page number wraps to 0 */
uint8_t pg_emu_next(uint8_t from, uint8_t dev, const uint8_t *banks)
{
    do {
        if (pg_ok(from, dev, banks))
            return from;
    } while (++from);
    return 0xFF;
}
#endif
