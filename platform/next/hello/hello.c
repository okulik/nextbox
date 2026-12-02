/* SPDX-License-Identifier: MIT */
/* hello: opens the Pi SPI link, routes Pi I2S audio, shows a frame counter.
 * BREAK (Caps Shift + Space) soft-resets the Next. */
#include <arch/zxn.h>
#include <z80.h>
#include <stdio.h>
#include "../common/nextreg.h"
#include "../common/frame.h"

int main(void)
{
    unsigned long frames = 0;

    ZXN_WRITE_REG(NR_PI_PERIPH, ZXN_READ_REG(NR_PI_PERIPH) | PI_PERIPH_SPI_SLAVE);
    ZXN_WRITE_REG(NR_PI_I2S, PI_I2S_ROUTE);

    printf("\x16\x01\x01hello v3 %s %s\n", __DATE__, __TIME__);
    printf("BREAK = reset\n");

    for (;;) {
        wait_frame();  /* raster polling, not HALT: see common/frame.h */
        frames++;
        printf("\x16\x01\x04" "frame %lu   ", frames);
        /* Caps Shift (row 0 bit 0) and Space (row 7 bit 0), active low */
        if ((z80_inp(0xFEFE) & 0x01) == 0 && (z80_inp(0x7FFE) & 0x01) == 0)
            ZXN_WRITE_REG(NR_RESET, 0x01);
    }
}
