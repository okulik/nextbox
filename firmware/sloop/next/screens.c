/* SPDX-License-Identifier: GPL-3.0-only */
/* screens: see screens.h; and shared_map (shared.h). Resident: never in a bank or the shared page. No apostrophes
 * in this file (z88dk pragma pre-pass). */
#include <stdint.h>
#include "screens.h"
#include "shared.h"
#ifdef __SDCC
#include <arch/zxn.h>
#endif

uint8_t screen_cur;

void screen_bank(uint8_t bank) __z88dk_fastcall
{
    screen_cur = bank;
#ifdef __SDCC
    ZXN_WRITE_MMU6((uint8_t)(2 * bank));
    ZXN_WRITE_MMU7((uint8_t)(2 * bank + 1));
#else
    (void)bank;
#endif
}

void shared_map(void)
{
#ifdef __SDCC
    ZXN_WRITE_MMU0(SH_PAGE);
#endif
}
