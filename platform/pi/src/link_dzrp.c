/* SPDX-License-Identifier: MIT */
/* A link to the CSpect emulator through its DeZog plugin (DZRP 2.2 over TCP), for nextboxd on a development
 * machine. The emulator's 8K banks stand in for the SRAM pages: phys is the SRAM address (PIDBG_PAGE_PHYS), the
 * bank is (phys - 0x40000) / 0x2000. The CPU runs all the time (INIT pauses it, CONTINUE lets it go). STATUS is made
 * up: it says running, and HAD_RESET toggles when NR 0x7F goes back to 0xFF after it named a page, and on a
 * reconnect. A lost connection fails the call in hand; the next call connects again. */
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include "link.h"
#include "pidbg.h"

#define CMD_INIT           1
#define CMD_CONTINUE       6
#define CMD_GET_NEXTREG    11
#define CMD_INTERRUPT_ON_OFF 23
#define CMD_READ_BANK_MEM  25
#define CMD_WRITE_BANK_MEM 26
#define BANK_SIZE          0x2000u
#define SRAM_BASE          0x040000u
#define ST_RUNNING         0x18      /* dma_active_n, halted_n, busrq 00: what a running CPU reports */
#define RX_MAX             (BANK_SIZE + 16)

typedef struct {
    link_t l; char host[64]; uint16_t port; int fd; uint8_t seq, reset_bit, named;
} dz_t;

static int io_all(int fd, uint8_t *b, size_t n, int send_it)
{
    while (n) {
#ifdef MSG_NOSIGNAL
        ssize_t k = send_it ? send(fd, b, n, MSG_NOSIGNAL) : recv(fd, b, n, 0);
#else
        ssize_t k = send_it ? send(fd, b, n, 0) : recv(fd, b, n, 0);
#endif
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) return -EIO;
        b += k; n -= (size_t)k;
    }
    return 0;
}

static void drop(dz_t *d) { if (d->fd >= 0) close(d->fd); d->fd = -1; }

/* One request and its reply payload into rx (cap bytes); *got is its length. Notifications (seq 0) are dropped. */
static int request(dz_t *d, uint8_t cmd, const uint8_t *pl, unsigned n, uint8_t *rx, unsigned cap, unsigned *got)
{
    if (d->fd < 0) return -EIO;
    uint8_t h[6] = { (uint8_t)n, (uint8_t)(n >> 8), (uint8_t)(n >> 16), (uint8_t)(n >> 24), 0, cmd };
    if (++d->seq == 0) d->seq = 1;
    h[4] = d->seq;
    int r = io_all(d->fd, h, 6, 1);
    if (!r && n) r = io_all(d->fd, (uint8_t *)pl, n, 1);
    for (; !r;) {
        uint8_t rh[5];
        if ((r = io_all(d->fd, rh, 5, 0)) != 0) break;
        unsigned len = rh[0] | rh[1] << 8 | rh[2] << 16 | (unsigned)rh[3] << 24;
        if (len < 1 || len > (1u << 20)) { r = -EIO; break; }
        len--;
        uint8_t skip[256];
        if (rh[4] == d->seq && len <= cap) {
            if ((r = io_all(d->fd, rx, len, 0)) == 0) { *got = len; return 0; }
            break;
        }
        for (unsigned k = len; k && !r; ) {                 /* a notification, or a reply to something else */
            unsigned c = k < sizeof skip ? k : (unsigned)sizeof skip;
            r = io_all(d->fd, skip, c, 0);
            k -= c;
        }
        if (!r && rh[4] == d->seq) r = -EIO;                /* our reply, too long */
    }
    drop(d);
    return r;
}

static int dial(dz_t *d)
{
    struct addrinfo hint = { .ai_family = AF_INET, .ai_socktype = SOCK_STREAM }, *res = NULL;
    char ps[8];
    snprintf(ps, sizeof ps, "%u", d->port);
    if (getaddrinfo(d->host, ps, &hint, &res) != 0) return -EIO;
    int fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (fd >= 0 && connect(fd, res->ai_addr, res->ai_addrlen) != 0) { close(fd); fd = -1; }
    freeaddrinfo(res);
    if (fd < 0) return -EIO;
    int one = 1;
    struct timeval tv = { .tv_sec = 2 };
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
#ifdef SO_NOSIGPIPE
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
    d->fd = fd;
    return 0;
}

/* INIT pauses the emulated CPU and leaves its interrupts off: CONTINUE sets it going, INTERRUPT_ON_OFF 1 gives the
 * interrupts back (without it the app's 50 Hz frame interrupt never comes again) */
static int attach(dz_t *d)
{
    uint8_t init[] = { 2, 2, 0, 'n', 'e', 'x', 't', 'b', 'o', 'x', 'd', 0 };
    uint8_t cont[11] = { 0 }, ints_on[1] = { 1 }, rx[RX_MAX];
    unsigned got;
    int r = dial(d);
    if (!r) r = request(d, CMD_INIT, init, sizeof init, rx, sizeof rx, &got);
    if (!r && (got < 1 || rx[0] != 0)) { drop(d); r = -EIO; }
    if (!r) r = request(d, CMD_CONTINUE, cont, sizeof cont, rx, sizeof rx, &got);
    if (!r) r = request(d, CMD_INTERRUPT_ON_OFF, ints_on, sizeof ints_on, rx, sizeof rx, &got);
    return r;
}

static int ensure(dz_t *d)
{
    if (d->fd >= 0) return 0;
    int r = attach(d);
    if (r) { drop(d); return r; }
    d->reset_bit ^= PIDBG_ST_HAD_RESET;
    d->named = 0;
    return 0;
}

static int dz_nr(dz_t *d, uint8_t reg, uint8_t *val)
{
    uint8_t rx[RX_MAX];
    unsigned got = 0;
    int r = request(d, CMD_GET_NEXTREG, &reg, 1, rx, sizeof rx, &got);
    if (r) return r;
    if (got < 1) { drop(d); return -EIO; }
    *val = rx[0];
    return 0;
}

static int dz_nr_read(link_t *l, uint8_t reg, uint8_t *val)
{
    dz_t *d = (dz_t *)l;
    int r = ensure(d);
    return r ? r : dz_nr(d, reg, val);
}

static int dz_status(link_t *l, uint8_t *status)
{
    dz_t *d = (dz_t *)l;
    uint8_t v;
    int r = ensure(d);
    if (!r) r = dz_nr(d, 0x7F, &v);
    if (r) return r;
    if (v != 0xFF) d->named = 1;
    else if (d->named) { d->named = 0; d->reset_bit ^= PIDBG_ST_HAD_RESET; }
    *status = ST_RUNNING | d->reset_bit;
    return 0;
}

static int in_range(uint32_t phys, uint16_t n)
{
    return phys >= SRAM_BASE && phys <= PIDBG_SRAM_SIZE && n <= PIDBG_SRAM_SIZE - phys;
}

static int dz_read(link_t *l, uint32_t phys, void *buf, uint16_t n)
{
    dz_t *d = (dz_t *)l;
    if (!in_range(phys, n)) return -22;
    int r = ensure(d);
    uint8_t *out = buf;
    for (uint32_t a = phys - SRAM_BASE; !r && n; ) {
        unsigned off = a % BANK_SIZE, k = BANK_SIZE - off < n ? BANK_SIZE - off : n, got = 0;
        uint8_t pl[5] = { (uint8_t)(a / BANK_SIZE), (uint8_t)off, (uint8_t)(off >> 8), (uint8_t)k, (uint8_t)(k >> 8) };
        uint8_t rx[RX_MAX];
        r = request(d, CMD_READ_BANK_MEM, pl, sizeof pl, rx, sizeof rx, &got);
        if (!r && got != k) { drop(d); r = -EIO; }
        if (r) break;
        memcpy(out, rx, k);
        out += k; a += k; n = (uint16_t)(n - k);
    }
    return r;
}

static int dz_write(link_t *l, uint32_t phys, const void *buf, uint16_t n)
{
    dz_t *d = (dz_t *)l;
    if (!in_range(phys, n)) return -22;
    int r = ensure(d);
    const uint8_t *in = buf;
    for (uint32_t a = phys - SRAM_BASE; !r && n; ) {
        unsigned off = a % BANK_SIZE, k = BANK_SIZE - off < n ? BANK_SIZE - off : n, got = 0;
        uint8_t pl[3 + BANK_SIZE], rx[RX_MAX];
        pl[0] = (uint8_t)(a / BANK_SIZE); pl[1] = (uint8_t)off; pl[2] = (uint8_t)(off >> 8);
        memcpy(pl + 3, in, k);
        r = request(d, CMD_WRITE_BANK_MEM, pl, 3 + k, rx, sizeof rx, &got);
        in += k; a += k; n = (uint16_t)(n - k);
    }
    return r;
}

static void dz_close(link_t *l) { dz_t *d = (dz_t *)l; drop(d); free(d); }

link_t *link_dzrp_open(const char *host, uint16_t port)
{
    dz_t *d = calloc(1, sizeof *d);
    if (!d) return NULL;
    snprintf(d->host, sizeof d->host, "%s", host);
    d->port = port; d->fd = -1;
    d->l.status_raw = dz_status; d->l.nr_read_raw = dz_nr_read;
    d->l.read_raw = dz_read; d->l.write_raw = dz_write; d->l.close = dz_close;
    if (attach(d) != 0) { dz_close(&d->l); return NULL; }
    return &d->l;
}
