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
