/* SPDX-License-Identifier: GPL-3.0-only */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "spidev.h"

#ifdef __linux__
#include <fcntl.h>
#include <sys/ioctl.h>
#include <linux/spi/spidev.h>

int spidev_open(const char *dev, uint32_t hz)
{
    int fd = open(dev, O_RDWR | O_CLOEXEC);
    if (fd < 0) { fprintf(stderr, "spi: open %s: %s\n", dev, strerror(errno)); return -1; }
    uint8_t mode = SPI_MODE_0, bits = 8;
    if (ioctl(fd, SPI_IOC_WR_MODE, &mode) < 0 || ioctl(fd, SPI_IOC_WR_BITS_PER_WORD, &bits) < 0 ||
        ioctl(fd, SPI_IOC_WR_MAX_SPEED_HZ, &hz) < 0) {
        fprintf(stderr, "spi: setup %s: %s\n", dev, strerror(errno)); close(fd); return -1;
    }
    return fd;
}

int spidev_xfer(void *ctx, const uint8_t *tx, uint8_t *rx, size_t n)
{
    const spidev_t *s = ctx;
    struct spi_ioc_transfer t;
    memset(&t, 0, sizeof t);
    t.tx_buf = (uintptr_t)tx; t.rx_buf = (uintptr_t)rx; t.len = (uint32_t)n;
    t.speed_hz = s->hz; t.bits_per_word = 8;
    return ioctl(s->fd, SPI_IOC_MESSAGE(1), &t) < 0 ? -errno : 0;
}
#else
int spidev_open(const char *dev, uint32_t hz) { (void)hz; fprintf(stderr, "spi: %s: no spidev on this system\n", dev); return -1; }
int spidev_xfer(void *ctx, const uint8_t *tx, uint8_t *rx, size_t n) { (void)ctx; (void)tx; (void)rx; (void)n; return -ENOSYS; }
#endif

void spidev_close(int fd) { if (fd >= 0) close(fd); }
