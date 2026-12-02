/* SPDX-License-Identifier: GPL-3.0-only */
#include <string.h>
#include "pidbg.h"

#define CMD_STATUS 0xA2
#define CMD_SRAM_R 0xA7
#define CMD_SRAM_W 0xA8
#define CMD_NR_R   0xAB
#define EINVAL_    (-22)

int pidbg_status(pidbg_t *d, uint8_t *status, uint8_t *hotkeys)
{
    uint8_t tx[4] = { CMD_STATUS, 0, 0, 0 }, rx[4];
    int r = d->xfer(d->ctx, tx, rx, sizeof tx);
    if (r < 0) return r;
    if (status) *status = rx[2];
    if (hotkeys) *hotkeys = rx[3];
    return 0;
}

int pidbg_nr_read(pidbg_t *d, uint8_t reg, uint8_t *val)
{
    uint8_t tx[4] = { CMD_NR_R, reg, 0, 0 }, rx[4];
    int r = d->xfer(d->ctx, tx, rx, sizeof tx);
    if (r < 0) return r;
    *val = rx[3];
    return 0;
}

static void sram_hdr(uint8_t *h, uint8_t cmd, uint32_t phys, uint16_t n)
{
    h[0] = cmd; h[1] = (uint8_t)(phys >> 16 & 0x1F); h[2] = (uint8_t)(phys >> 8); h[3] = (uint8_t)phys;
    h[4] = (uint8_t)(n >> 8); h[5] = (uint8_t)n;
}

static int in_sram(uint32_t phys, uint16_t n) { return phys <= PIDBG_SRAM_SIZE && n <= PIDBG_SRAM_SIZE - phys; }

int pidbg_sram_read(pidbg_t *d, uint32_t phys, void *buf, uint16_t n)
{
    if (!in_sram(phys, n)) return EINVAL_;
    uint8_t tx[PIDBG_MAX_XFER], rx[PIDBG_MAX_XFER];
    uint8_t *out = buf;
    for (uint16_t done = 0; done < n; ) {
        uint16_t k = (uint16_t)(n - done) < PIDBG_SRAM_CHUNK ? (uint16_t)(n - done) : PIDBG_SRAM_CHUNK;
        memset(tx, 0, 7u + k);
        sram_hdr(tx, CMD_SRAM_R, phys + done, k);          /* tx[6] is the junk byte before the data */
        int r = d->xfer(d->ctx, tx, rx, 7u + k);
        if (r < 0) return r;
        memcpy(out + done, rx + 7, k);
        done = (uint16_t)(done + k);
    }
    return 0;
}

int pidbg_sram_write(pidbg_t *d, uint32_t phys, const void *buf, uint16_t n)
{
    if (!in_sram(phys, n)) return EINVAL_;
    uint8_t tx[PIDBG_MAX_XFER], rx[PIDBG_MAX_XFER];
    const uint8_t *in = buf;
    for (uint16_t done = 0; done < n; ) {
        uint16_t k = (uint16_t)(n - done) < PIDBG_SRAM_CHUNK ? (uint16_t)(n - done) : PIDBG_SRAM_CHUNK;
        sram_hdr(tx, CMD_SRAM_W, phys + done, k);
        memcpy(tx + 6, in + done, k);
        int r = d->xfer(d->ctx, tx, rx, 6u + k);
        if (r < 0) return r;
        done = (uint16_t)(done + k);
    }
    return 0;
}
