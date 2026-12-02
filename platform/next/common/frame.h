/* SPDX-License-Identifier: MIT */
#ifndef FRAME_H
#define FRAME_H

/* Frame pacing that does not depend on interrupts. The z88dk zxn crt
 * (__crt_enable_eidi = 1) executes DI at start and has no EI on the way to main,
 * yet on hardware (2026-11-30, docs/spikes/launcher.md) pushed apps were found
 * running with IFF1 = 1 and the ROM IM1 handler counting FRAMES; the cause is not
 * known. So neither "interrupts off" nor "interrupts on" can be assumed, and HALT
 * is not used. Poll the raster line instead (NR 0x1E bit 0 = MSB, NR 0x1F = LSB):
 * wait until the beam is in the display (line < 192), then until it reaches the
 * bottom border (line >= 192). Apps must keep IY = 0x5C3A (or install their own
 * IM2 handler), since the ROM handler may run at any time.
 * No apostrophes in this file: the z88dk pragma pre-pass chokes on them. */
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
