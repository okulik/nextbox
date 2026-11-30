#ifndef FRAME_H
#define FRAME_H

/* Frame pacing without interrupts. the z88dk zxn crt (__crt_enable_eidi = 1) does
 * DI and never EI, so HALT would never return; and the ROM IM1 handler needs
 * IY = 0x5C3A, which the library does not promise. Instead poll the raster line
 * (NR 0x1E bit 0 = MSB, NR 0x1F = LSB): wait until the beam is in the display
 * (line < 192), then until it reaches the bottom border (line >= 192). */
#include <arch/zxn.h>

#define NR_LINE_MSB 0x1E
#define NR_LINE_LSB 0x1F

/* LSB first, in separate statements so the order is fixed: if the line changes
 * between the two reads, 255 -> 256 reads as 511 (still >= 192) and 311 -> 0 as
 * 55 (< 192), both harmless. MSB first could read 256 as 0 and end a frame early. */
static unsigned int raster_line(void)
{
    unsigned char lsb, msb;

    lsb = ZXN_READ_REG(NR_LINE_LSB);
    msb = ZXN_READ_REG(NR_LINE_MSB) & 1;
    return (unsigned int)msb << 8 | lsb;
}

static void wait_frame(void)
{
    while (raster_line() >= 192)
        ;
    while (raster_line() < 192)
        ;
}

#endif
