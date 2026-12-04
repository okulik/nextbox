/* SPDX-License-Identifier: MIT */
/* pg_dev_banks (pages.h), Next only: kept apart from pages.c so that apps without kbd.asm (nbdev) link only the
 * portable rules. No apostrophes in this file (z88dk pragma pre-pass). */
#include <arch/zxn.h>
#include "pages.h"
#include "nextreg.h"
#include "kbd.h"

#define PG_OFF_HEADER 0x200   /* the launcher copy of the NEX header in its dev page (launcher/nbdev.c) */
#define PG_NEX_BANK_OFF 18

static uint8_t pg_banks[PG_NEX_BANKS];

const uint8_t *pg_dev_banks(uint8_t dev)
{
    volatile uint8_t *h = (volatile uint8_t *)(0x6000 + PG_OFF_HEADER);
    uint8_t old, ok, i;

    if (dev == 0xFF)
        return NULL;
    old = nr_read(NR_MMU3);
    ZXN_WRITE_MMU3(dev);
    ok = h[0] == 0x4E && h[1] == 0x65 && h[2] == 0x78 && h[3] == 0x74;
    if (ok)
        for (i = 0; i < PG_NEX_BANKS; i++)
            pg_banks[i] = h[PG_NEX_BANK_OFF + i];
    ZXN_WRITE_MMU3(old);
    return ok ? pg_banks : NULL;
}
