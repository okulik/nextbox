/* SPDX-License-Identifier: GPL-3.0-only */
/* Pi debug control client (the Next FPGA's SPI slave), the C twin of tools/nxdev/pidbg.py: same frames, same
 * chunking. One xfer is one SPI transaction (CS low for the whole frame). Only what sloopd needs: STATUS,
 * NextReg read and SRAM read/write. Pages 10, 11 and 14 live in BRAM, not SRAM: callers must not use them. */
#ifndef PIDBG_H
#define PIDBG_H
#include <stddef.h>
#include <stdint.h>

#define PIDBG_MAX_XFER   4096                 /* spidev's default buffer */
#define PIDBG_SRAM_CHUNK (PIDBG_MAX_XFER - 7) /* == pidbg.py SRAM_CHUNK */
#define PIDBG_SRAM_SIZE  0x200000u
#define PIDBG_PAGE_PHYS(page) (0x040000u + (uint32_t)(page) * 0x2000u)

/* STATUS byte (rx[2]) */
#define PIDBG_ST_HAD_RESET 0x80
#define PIDBG_ST_BUSRQ(s)  (((s) >> 5) & 3)
#define PIDBG_BUSRQ_PAUSED 2

typedef int (*pidbg_xfer_fn)(void *ctx, const uint8_t *tx, uint8_t *rx, size_t n);  /* 0 ok, <0 error */
typedef struct { pidbg_xfer_fn xfer; void *ctx; } pidbg_t;

/* Each returns 0 or the xfer's error (<0); -22 (EINVAL) for a range outside the 2 MB SRAM, sending nothing. */
int pidbg_status(pidbg_t *d, uint8_t *status, uint8_t *hotkeys);
int pidbg_nr_read(pidbg_t *d, uint8_t reg, uint8_t *val);
int pidbg_sram_read(pidbg_t *d, uint32_t phys, void *buf, uint16_t n);
int pidbg_sram_write(pidbg_t *d, uint32_t phys, const void *buf, uint16_t n);

#endif
