/* SPDX-License-Identifier: GPL-3.0-only */
/* The real link: the Next's Pi debug control port through spidev (pidbg frames). */
#include <stdlib.h>
#include "link.h"
#include "pidbg.h"
#include "spidev.h"

typedef struct { link_t l; spidev_t s; pidbg_t d; } spi_t;

static int sp_status(link_t *l, uint8_t *st) { return pidbg_status(&((spi_t *)l)->d, st, NULL); }
static int sp_nr_read(link_t *l, uint8_t reg, uint8_t *val) { return pidbg_nr_read(&((spi_t *)l)->d, reg, val); }
static int sp_read(link_t *l, uint32_t phys, void *buf, uint16_t n) { return pidbg_sram_read(&((spi_t *)l)->d, phys, buf, n); }
static int sp_write(link_t *l, uint32_t phys, const void *buf, uint16_t n) { return pidbg_sram_write(&((spi_t *)l)->d, phys, buf, n); }
static void sp_close(link_t *l) { spidev_close(((spi_t *)l)->s.fd); free(l); }

link_t *link_spi_open(const char *dev, uint32_t hz)
{
    int fd = spidev_open(dev, hz);
    if (fd < 0) return NULL;
    spi_t *p = calloc(1, sizeof *p);
    if (!p) { spidev_close(fd); return NULL; }
    p->l.status_raw = sp_status; p->l.nr_read_raw = sp_nr_read;
    p->l.read_raw = sp_read; p->l.write_raw = sp_write; p->l.close = sp_close;
    p->s.fd = fd; p->s.hz = hz; p->d.xfer = spidev_xfer; p->d.ctx = &p->s;
    return &p->l;
}
