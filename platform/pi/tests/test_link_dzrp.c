/* SPDX-License-Identifier: MIT */
/* link_dzrp.c against a fake DZRP server on a thread: a 2 MB array for the banks, 256 NextRegs and a log of the
 * requests it got. The link's phys addresses are the SRAM's (PIDBG_PAGE_PHYS: page 0 at 0x40000). */
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include "t.h"
#include "../src/link.h"
#include "../src/pidbg.h"

#define CMD_INIT 1
#define CMD_CONTINUE 6
#define CMD_GET_NEXTREG 11
#define CMD_INTERRUPT_ON_OFF 23
#define CMD_READ_BANK_MEM 25
#define CMD_WRITE_BANK_MEM 26
#define LOG_N 64

typedef struct { uint8_t cmd; unsigned len; uint8_t pl[32]; } req_t;

static uint8_t *bank_mem, nr[256];
static req_t rlog[LOG_N];
static atomic_int rn, drop, closed, notify, quit;
static int lfd, port;
static pthread_t srv;

static void log_req(uint8_t cmd, const uint8_t *pl, unsigned len)
{
    int i = atomic_load(&rn);
    if (i >= LOG_N) return;
    rlog[i].cmd = cmd; rlog[i].len = len; memcpy(rlog[i].pl, pl, len < 32 ? len : 32);
    atomic_store(&rn, i + 1);
}

static int rd(int fd, uint8_t *b, size_t n)
{
    while (n) {
        struct pollfd p = { fd, POLLIN, 0 };
        if (poll(&p, 1, 50) <= 0) { if (atomic_load(&drop) || atomic_load(&quit)) return -1; continue; }
        ssize_t k = read(fd, b, n);
        if (k <= 0) return -1;
        b += k; n -= (size_t)k;
    }
    return 0;
}

static void send_msg(int fd, uint8_t seq, const uint8_t *pl, unsigned len)
{
    uint8_t h[5] = { (uint8_t)(len + 1), (uint8_t)((len + 1) >> 8), 0, 0, seq };
    (void)!write(fd, h, 5);
    if (len) (void)!write(fd, pl, len);
}

static void serve(int fd)
{
    static uint8_t pl[70000];
    for (;;) {
        if (atomic_load(&drop)) return;
        uint8_t h[6];
        if (rd(fd, h, 6) < 0) return;
        unsigned len = h[0] | h[1] << 8 | h[2] << 16 | (unsigned)h[3] << 24;
        if (len > sizeof pl || rd(fd, pl, len) < 0) return;
        log_req(h[5], pl, len);
        if (atomic_exchange(&notify, 0)) { uint8_t n[2] = { 1, 0 }; send_msg(fd, 0, n, 2); }
        if (h[5] == CMD_INIT) {
            uint8_t r[] = { 0, 2, 2, 0, 5, 'f', 'a', 'k', 'e', 0 };
            send_msg(fd, h[4], r, sizeof r);
        }
        else if (h[5] == CMD_GET_NEXTREG) send_msg(fd, h[4], &nr[pl[0]], 1);
        else if (h[5] == CMD_READ_BANK_MEM) {
            unsigned off = pl[1] | pl[2] << 8, n = pl[3] | pl[4] << 8;
            send_msg(fd, h[4], bank_mem + pl[0] * 0x2000u + off, n);
        } else if (h[5] == CMD_WRITE_BANK_MEM) {
            memcpy(bank_mem + pl[0] * 0x2000u + (pl[1] | pl[2] << 8), pl + 3, len - 3);
            send_msg(fd, h[4], NULL, 0);
        } else send_msg(fd, h[4], NULL, 0);
    }
}

static void *server(void *a)
{
    (void)a;
    while (!atomic_load(&quit)) {
        struct pollfd p = { lfd, POLLIN, 0 };
        if (poll(&p, 1, 50) <= 0) continue;
        int fd = accept(lfd, NULL, NULL);
        if (fd < 0) continue;
        serve(fd);
        close(fd);
        atomic_store(&drop, 0);
        atomic_fetch_add(&closed, 1);
    }
    return NULL;
}

static void fake_start(void)
{
    lfd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    socklen_t sl = sizeof a;
    bind(lfd, (struct sockaddr *)&a, sizeof a);
    listen(lfd, 4);
    getsockname(lfd, (struct sockaddr *)&a, &sl);
    port = ntohs(a.sin_port);
    pthread_create(&srv, NULL, server, NULL);
}

static void fake_reset(void)
{
    atomic_store(&rn, 0);
    memset(nr, 0, sizeof nr);
    for (size_t i = 0; i < PIDBG_SRAM_SIZE; i++) bank_mem[i] = (uint8_t)(i * 7 + (i >> 8));
}

static void wait_requests(int n)
{
    for (int i = 0; i < 400 && atomic_load(&rn) < n; i++) usleep(5000);
}

static link_t *open_link(void) { return link_dzrp_open("127.0.0.1", (uint16_t)port); }

static void test_open_init_continue(void)
{
    fake_reset();
    link_t *l = open_link();
    CHECK(l != NULL);
    wait_requests(3);
    CHECK(atomic_load(&rn) == 3);
    CHECK(rlog[0].cmd == CMD_INIT && rlog[0].len >= 3 && !memcmp(rlog[0].pl, "\x02\x02\x00", 3));
    CHECK(rlog[1].cmd == CMD_CONTINUE && rlog[1].len == 11);
    uint8_t z[11] = { 0 };
    CHECK(!memcmp(rlog[1].pl, z, 11));
    CHECK(rlog[2].cmd == CMD_INTERRUPT_ON_OFF && rlog[2].len == 1 && rlog[2].pl[0] == 1);   /* INIT leaves them off */
    l->close(l);
}

static void test_read_split(void)
{
    fake_reset();
    link_t *l = open_link();
    uint8_t buf[16];
    CHECK(l->read_raw(l, PIDBG_PAGE_PHYS(0) + 0x1FF8, buf, 16) == 0);
    CHECK(!memcmp(buf, bank_mem + 0x1FF8, 16));
    CHECK(atomic_load(&rn) == 5);
    CHECK(rlog[3].cmd == CMD_READ_BANK_MEM && rlog[3].pl[0] == 0 && rlog[3].pl[1] == 0xF8 && rlog[3].pl[2] == 0x1F &&
          rlog[3].pl[3] == 8 && rlog[3].pl[4] == 0);
    CHECK(rlog[4].cmd == CMD_READ_BANK_MEM && rlog[4].pl[0] == 1 && rlog[4].pl[1] == 0 && rlog[4].pl[2] == 0 &&
          rlog[4].pl[3] == 8 && rlog[4].pl[4] == 0);
    CHECK(l->read_raw(l, PIDBG_SRAM_SIZE - 4, buf, 8) == -22);
    CHECK(l->read_raw(l, 0x1000, buf, 8) == -22);          /* below the SRAM's first page */
    l->close(l);
}

static void test_write(void)
{
    fake_reset();
    link_t *l = open_link();
    CHECK(l->write_raw(l, PIDBG_PAGE_PHYS(120) + 6, "ab", 2) == 0);
    CHECK(rlog[3].cmd == CMD_WRITE_BANK_MEM && rlog[3].pl[0] == 120 && rlog[3].pl[1] == 6 && rlog[3].pl[2] == 0 &&
          rlog[3].pl[3] == 'a' && rlog[3].pl[4] == 'b');
    CHECK(bank_mem[120 * 0x2000 + 6] == 'a' && bank_mem[120 * 0x2000 + 7] == 'b');
    l->close(l);
}

static void test_nr_read(void)
{
    fake_reset();
    nr[0x7F] = 0x5A;
    link_t *l = open_link();
    uint8_t v = 0;
    CHECK(l->nr_read_raw(l, 0x7F, &v) == 0);
    CHECK(v == 0x5A);
    CHECK(rlog[3].cmd == CMD_GET_NEXTREG && rlog[3].pl[0] == 0x7F);
    l->close(l);
}

static void test_notification_dropped(void)
{
    fake_reset();
    nr[0x10] = 0x33;
    link_t *l = open_link();
    uint8_t v = 0;
    atomic_store(&notify, 1);
    CHECK(l->nr_read_raw(l, 0x10, &v) == 0);
    CHECK(v == 0x33);
    l->close(l);
}

static void test_status_reset(void)
{
    fake_reset();
    nr[0x7F] = 120;
    link_t *l = open_link();
    uint8_t a = 0, b = 0, c = 0, d = 0;
    CHECK(l->status_raw(l, &a) == 0 && l->status_raw(l, &b) == 0);
    CHECK((a & PIDBG_ST_HAD_RESET) == (b & PIDBG_ST_HAD_RESET));
    CHECK(PIDBG_ST_BUSRQ(a) != PIDBG_BUSRQ_PAUSED);
    nr[0x7F] = 0xFF;
    CHECK(l->status_raw(l, &c) == 0);
    CHECK((c & PIDBG_ST_HAD_RESET) != (b & PIDBG_ST_HAD_RESET));
    nr[0x7F] = 121;
    CHECK(l->status_raw(l, &d) == 0);
    CHECK((d & PIDBG_ST_HAD_RESET) == (c & PIDBG_ST_HAD_RESET));
    l->close(l);
}

static void test_reconnect(void)
{
    fake_reset();
    link_t *l = open_link();
    uint8_t buf[4], s1 = 0, s2 = 0;
    CHECK(l->status_raw(l, &s1) == 0);
    int c0 = atomic_load(&closed);
    atomic_store(&drop, 1);
    for (int i = 0; i < 400 && atomic_load(&closed) == c0; i++) usleep(5000);
    CHECK(l->read_raw(l, PIDBG_PAGE_PHYS(2), buf, 4) < 0);
    int before = atomic_load(&rn);
    CHECK(l->read_raw(l, PIDBG_PAGE_PHYS(2), buf, 4) == 0);
    CHECK(!memcmp(buf, bank_mem + 2 * 0x2000, 4));
    wait_requests(before + 4);
    CHECK(rlog[before].cmd == CMD_INIT && rlog[before + 1].cmd == CMD_CONTINUE &&
          rlog[before + 2].cmd == CMD_INTERRUPT_ON_OFF && rlog[before + 3].cmd == CMD_READ_BANK_MEM);
    CHECK(l->status_raw(l, &s2) == 0);
    CHECK((s1 & PIDBG_ST_HAD_RESET) != (s2 & PIDBG_ST_HAD_RESET));
    l->close(l);
}

static void test_no_server(void)
{
    close(lfd);
    CHECK(open_link() == NULL);
}

int main(void)
{
    bank_mem = malloc(PIDBG_SRAM_SIZE);
    fake_start();
    RUN(test_open_init_continue);
    RUN(test_read_split);
    RUN(test_write);
    RUN(test_nr_read);
    RUN(test_notification_dropped);
    RUN(test_status_reset);
    RUN(test_reconnect);
    atomic_store(&quit, 1);
    pthread_join(srv, NULL);
    RUN(test_no_server);
    T_DONE();
}
