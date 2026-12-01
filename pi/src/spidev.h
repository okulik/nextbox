/* SPDX-License-Identifier: GPL-3.0-only */
/* Linux spidev, mode 0, 8 bits: one full-duplex transfer per call (CS held for the whole frame). Other
 * systems (the Mac's host build) get stubs that fail. The guard is not SPIDEV_H: linux/spi/spidev.h uses it. */
#ifndef SLOOPD_SPIDEV_H
#define SLOOPD_SPIDEV_H
#include <stddef.h>
#include <stdint.h>

/* The clock is set on EVERY transfer: spidev keeps one default speed per device, and any other opener (the nxdev
 * tools at 2 MHz, AlpineNext) would otherwise change ours (Task 13). */
typedef struct { int fd; uint32_t hz; } spidev_t;

int  spidev_open(const char *dev, uint32_t hz);   /* fd, or -1 (reported) */
int  spidev_xfer(void *ctx, const uint8_t *tx, uint8_t *rx, size_t n);   /* pidbg_xfer_fn; ctx = spidev_t * */
void spidev_close(int fd);

#endif
