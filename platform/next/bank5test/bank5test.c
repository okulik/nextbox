/* SPDX-License-Identifier: MIT */
/* bank5test: checks that nxdev push puts NEX bank 5 where the CPU and ULA see it
 * (the ULA BRAM). Bank 5 holds a screen image (screen.asm); this program only
 * turns the Pi SPI link on and spins, so the stripes and colour bands on screen
 * come from the push alone. Soft reset (or nxdev reset) to leave. */
#include <arch/zxn.h>
#include "../common/nextreg.h"

extern unsigned char bank5_screen[];

int main(void)
{
    volatile unsigned char *keep = bank5_screen;   /* link screen.asm's section */

    (void)keep;
    ZXN_WRITE_REG(NR_PI_PERIPH, ZXN_READ_REG(NR_PI_PERIPH) | PI_PERIPH_SPI_SLAVE);
    for (;;)
        ;
}
