#ifndef FRAME_H
#define FRAME_H

/* Frame pacing without interrupts. z88dk's zxn crt (__crt_enable_eidi = 1) does
 * DI and never EI, so HALT would never return; and the ROM IM1 handler needs
 * IY = 0x5C3A, which the library doesn't promise. Instead poll the raster line
 * (NR 0x1E bit 0 = MSB, NR 0x1F = LSB): wait until the beam is in the display
 * (line < 192), then until it reaches the bottom border (line >= 192). */
#include <arch/zxn.h>

#define NR_LINE_MSB 0x1E
#define NR_LINE_LSB 0x1F

static unsigned int raster_line(void)
{
    return (unsigned int)(ZXN_READ_REG(NR_LINE_MSB) & 1) << 8 | ZXN_READ_REG(NR_LINE_LSB);
}

static void wait_frame(void)
{
    while (raster_line() >= 192)
        ;
    while (raster_line() < 192)
        ;
}

#endif
