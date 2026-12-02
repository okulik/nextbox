/* SPDX-License-Identifier: MIT */
/* SLNX mailbox v1, Next side: see mailbox.h. No apostrophes in this file (z88dk pragma pre-pass). */
#include <arch/zxn.h>
#include <arch/zxn/esxdos.h>
#include "mailbox.h"
#include "kbd.h"
#include "nextreg.h"
#include "../../proto/slnx.h"

/* IY = 0x5C3A is what BASIC leaves for the ROM IM1 handler, which may run during the NextZXOS calls. The
 * compiler keeps off IY (sdcc_iy). */
static void mb_iy_sysvars(void) __naked
{
    __asm
    ld iy, 0x5C3A
    ret
    __endasm;
}

/* Pages the mailbox must never use. 32 and 40-43 are AlpineNext (doorbell, .xspi staging); 10, 11 and 14 are
 * the ULA BRAM (banks 5 and 7: the Pi sees an SRAM copy the CPU does not use, so nextboxd refuses them); dev is
 * the launcher page still in NR 0x7F; 224 and up are past the end of the 2 MB SRAM. */
static uint8_t mb_page_ok(uint8_t p, uint8_t dev)
{
    if (p == 32 || (p >= 40 && p <= 43))
        return 0;
    if (p == 10 || p == 11 || p == 14)
        return 0;
    return p != dev && p < 224;
}

uint8_t mb_open(void)
{
    uint8_t rej[8];
    uint8_t n = 0, p = 0xFF, i, dev;
    unsigned int k;

    dev = nr_read(NR_USER_7F);
    mb_iy_sysvars();
    /* a refused page stays allocated while we ask again, so NextZXOS cannot hand it back; then it is freed */
    while (n < sizeof(rej)) {
        p = esx_ide_bank_alloc(ESX_BANKTYPE_RAM);
        if (p == 0xFF || mb_page_ok(p, dev))
            break;
        rej[n++] = p;
        p = 0xFF;
    }
    for (i = 0; i < n; i++)
        esx_ide_bank_free(ESX_BANKTYPE_RAM, rej[i]);
    if (p == 0xFF)
        return 0xFF;

    ZXN_WRITE_MMU3(p);
    for (k = 0; k < SLNX_OFF_EVRING; k++)
        MB[k] = 0;
    MB[SLNX_OFF_VERSION] = SLNX_VERSION;
    MB[SLNX_OFF_FLAGS] = SLNX_FLAG_DEV;
    MB[1] = SLNX_MAGIC1;
    MB[2] = SLNX_MAGIC2;
    MB[3] = SLNX_MAGIC3;
    MB[0] = SLNX_MAGIC0;              /* magic last: the header is complete */
    nr_write(NR_PI_PERIPH, nr_read(NR_PI_PERIPH) | PI_PERIPH_SPI_SLAVE);
    nr_write(NR_PI_I2S, PI_I2S_ROUTE);
    nr_write(NR_USER_7F, p);          /* last: nextboxd can find the page */
    return p;
}

void mb_close(void)
{
    MB[0] = 0;
    nr_write(NR_USER_7F, 0xFF);
}
