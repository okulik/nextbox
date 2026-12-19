/* SPDX-License-Identifier: MIT */
/* A link to the Next's memory and registers: the SPI debug port (link_spi.c) or, for tests, plain arrays
 * (link_loopback.c). Callers use the link_* functions: each is one transaction under /run/nextspi.lock
 * (spilock.h), taken without waiting, and returns 0 ok, 1 busy (the lock is held by someone else, nothing
 * was done), <0 error. The back-ends only provide the raw transfers. Single-threaded: one polling thread. */
#ifndef LINK_H
#define LINK_H
#include <stdint.h>
#include <time.h>
#include "spilock.h"

typedef struct link link_t;
struct link {
    int  (*status_raw)(link_t *l, uint8_t *status);                    /* STATUS byte (pidbg.h bits) */
    int  (*nr_read_raw)(link_t *l, uint8_t reg, uint8_t *val);
    int  (*read_raw)(link_t *l, uint32_t phys, void *buf, uint16_t n);   /* SRAM, physical address */
    int  (*write_raw)(link_t *l, uint32_t phys, const void *buf, uint16_t n);
    void (*close)(link_t *l);
    uint32_t xfer_us_max;   /* longest locked transaction (lock + transfer), us; the caller may reset it */
};

link_t *link_spi_open(const char *dev, uint32_t hz);                               /* NULL on error */
link_t *link_dzrp_open(const char *host, uint16_t port);   /* CSpect's DeZog plugin; NULL if it cannot connect */
link_t *link_loopback_open(uint8_t *sram /* 2 MB */, uint8_t *nr /* 256 */, uint8_t *status);
void    link_loopback_fail(link_t *l, int err);   /* tests: every raw op returns err (<0) until set back to 0 */
#ifdef LINK_LOOPBACK_HOOK
/* Tests only (link_loopback.c built with -DLINK_LOOPBACK_HOOK): fn runs at the start of every raw read and
 * write, before the bytes move. NULL removes it. */
typedef void (*link_loopback_hook_fn)(void *ctx, int write, uint32_t phys, uint16_t n);
void    link_loopback_hook(link_t *l, link_loopback_hook_fn fn, void *ctx);
#endif

static inline uint64_t link_now_us(void)
{
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u;
}

#define LINK_LOCKED(l, call) do { \
    uint64_t t0_ = link_now_us(); \
    if (!spilock_try()) return 1; \
    int r_ = (call); \
    spilock_release(); \
    uint64_t dt_ = link_now_us() - t0_; \
    if (dt_ > (l)->xfer_us_max) (l)->xfer_us_max = dt_ > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)dt_; \
    return r_ < 0 ? r_ : 0; \
} while (0)

static inline int link_status(link_t *l, uint8_t *status) { LINK_LOCKED(l, l->status_raw(l, status)); }
static inline int link_nr_read(link_t *l, uint8_t reg, uint8_t *val) { LINK_LOCKED(l, l->nr_read_raw(l, reg, val)); }
static inline int link_read(link_t *l, uint32_t phys, void *buf, uint16_t n) { LINK_LOCKED(l, l->read_raw(l, phys, buf, n)); }
static inline int link_write(link_t *l, uint32_t phys, const void *buf, uint16_t n) { LINK_LOCKED(l, l->write_raw(l, phys, buf, n)); }

#endif
