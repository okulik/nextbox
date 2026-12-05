/* SPDX-License-Identifier: MIT */
/* nextboxd's attach mode end to end, in real time: nextboxd.c built with -DNB_NO_MAIN runs nb_run_attach on a
 * thread over a loopback link, with testeng and the null audio device. A fake app thread plays the Next: it
 * publishes a v2 header in page 50, sets NR 0x7F and bumps APP_HB every 20 ms. Each test runs its own
 * nb_run_attach; the daemon's stderr is captured and shown when a test fails. The time bounds are generous. */
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "t.h"
#include "capture.h"
#include "parse.h"
#include "../../proto/slnx.h"
#include "../src/link.h"
#include "../src/pidbg.h"
#include "../src/spilock.h"
#include "../src/stats.h"

/* nextboxd.c, built with -DNB_NO_MAIN */
int nb_run_attach(const nb_opts_t *o, link_t *link);
void nb_stop(void);
const stats_t *nb_stats(void);

extern const engine_t testeng_engine;
extern unsigned testeng_notes;                  /* testeng.c */
static const engine_t *const engines[] = { &testeng_engine, NULL };

#define PAGE       50
#define ST_RUNNING 0x18                         /* STATUS: dma_active_n = 1, halted_n = 1, busrq 00, no reset */

static uint8_t *sram, nr[256], status;
static link_t *lk;
static nb_opts_t opts;
static char sock_path[64], lock_path[64], args[160];
static pthread_t runner, app;
static atomic_int app_bump, app_quit;
static const char *app_fwid;
static int fail_at_start;

static uint8_t *pg(void) { return sram + PIDBG_PAGE_PHYS(PAGE); }

static uint64_t now_ms(void)
{
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u;
}

/* A v2 header with the given FWID (NULL: generic) and APP_HB = hb; the ring indexes are left as they are. */
static void header(const char *fwid, unsigned hb)
{
    uint8_t *p = pg();
    p[0] = SLNX_MAGIC0; p[1] = SLNX_MAGIC1; p[2] = SLNX_MAGIC2; p[3] = SLNX_MAGIC3;
    p[SLNX_OFF_VERSION] = SLNX_VERSION;
    p[SLNX_OFF_FLAGS] = 0;
    p[SLNX_OFF_APP_HB] = (uint8_t)hb; p[SLNX_OFF_APP_HB + 1] = (uint8_t)(hb >> 8);
    memset(p + SLNX_OFF_FWID, 0, SLNX_FWID_LEN);
    if (fwid) memcpy(p + SLNX_OFF_FWID, fwid, strlen(fwid) < SLNX_FWID_LEN ? strlen(fwid) : SLNX_FWID_LEN);
}

static void bump_hb(void)
{
    uint8_t *p = pg() + SLNX_OFF_APP_HB;
    unsigned hb = (unsigned)(p[0] | p[1] << 8) + 1;
    p[0] = (uint8_t)hb; p[1] = (uint8_t)(hb >> 8);
}

/* The Z80's side of the event ring: write entry `head`, then advance head. */
static void push_ev(uint8_t st, uint8_t d1, uint8_t d2)
{
    uint8_t *p = pg(), h = p[SLNX_OFF_EV_HEAD];
    uint8_t *e = p + SLNX_OFF_EVRING + h * 4;
    e[0] = st; e[1] = d1; e[2] = d2; e[3] = 0;
    atomic_thread_fence(memory_order_release);
    p[SLNX_OFF_EV_HEAD] = (uint8_t)(h + 1);
}

static void *app_main(void *arg)
{
    (void)arg;
    header(app_fwid, 1);
    atomic_thread_fence(memory_order_release);
    nr[0x7F] = PAGE;
    while (!atomic_load(&app_quit)) {
        usleep(20000);
        if (atomic_load(&app_bump)) bump_hb();
    }
    return NULL;
}

static int run_rc;
static void *runner_main(void *arg) { (void)arg; run_rc = nb_run_attach(&opts, lk); return NULL; }

/* A fresh Next (blank SRAM, nothing published) and a fresh nb_run_attach; the app publishes with `fwid`. */
static void start(const char *fwid)
{
    fail_at_start = t_fail;
    memset(sram, 0, PIDBG_SRAM_SIZE);
    memset(nr, 0, sizeof nr);
    nr[0x7F] = 0xFF;
    status = ST_RUNNING;
    lk = link_loopback_open(sram, nr, &status);
    CHECK(lk != NULL);
    snprintf(args, sizeof args, "--device null --link loopback --seconds 4 --sock %s", sock_path);
    CHECK(parse_with(engines, args, &opts) == 0);
    app_fwid = fwid;
    atomic_store(&app_bump, 1);
    atomic_store(&app_quit, 0);
    cap_begin(STDERR_FILENO);
    CHECK(pthread_create(&runner, NULL, runner_main, NULL) == 0);
    CHECK(pthread_create(&app, NULL, app_main, NULL) == 0);
}

/* Stop the daemon and the app; returns the daemon's stderr (shown if this test has failed). */
static const char *finish(void)
{
    nb_stop();
    pthread_join(runner, NULL);
    atomic_store(&app_quit, 1);
    pthread_join(app, NULL);
    lk->close(lk);
    const char *log = cap_end();
    CHECK(run_rc == 0);
    if (t_fail != fail_at_start) printf("--- nextboxd stderr ---\n%s--- end ---\n", log);
    return log;
}

/* Poll until nb_stats()->attached == want, at most `ms`; returns the ms it took, or -1. */
static long wait_attached(uint32_t want, long ms)
{
    uint64_t t0 = now_ms();
    for (;;) {
        long dt = (long)(now_ms() - t0);
        if (nb_stats()->attached == want) return dt;
        if (dt > ms) return -1;
        usleep(2000);
    }
}

/* Poll until nb_stats()->events == want, at most `ms`; returns the ms it took, or -1. */
static long wait_events(uint64_t want, long ms)
{
    uint64_t t0 = now_ms();
    for (;;) {
        long dt = (long)(now_ms() - t0);
        if (nb_stats()->events == want) return dt;
        if (dt > ms) return -1;
        usleep(2000);
    }
}

static int count(const char *text, const char *what)
{
    int n = 0;
    for (const char *p = strstr(text, what); p; p = strstr(p + 1, what)) n++;
    return n;
}

static void push_four(void)
{
    push_ev(SLNX_EV_ON | 0, 60, 100);
    push_ev(SLNX_EV_ON | 1, 64, 90);
    push_ev(SLNX_EV_OFF | 0, 60, 0);
    push_ev(SLNX_EV_OFF | 1, 64, 0);
}

static void test_attach_and_events(void)
{
    start(NULL);
    long t = wait_attached(1, 1000);
    CHECK(t >= 0);
    CHECK(nb_stats()->page == PAGE);
    unsigned notes = testeng_notes;
    push_four();
    CHECK(wait_events(4, 200) >= 0);
    CHECK(testeng_notes - notes == 4);
    const char *log = finish();
    CHECK(count(log, "attached page=50") == 1);
}

static void test_heartbeat_detach(void)
{
    start(NULL);
    CHECK(wait_attached(1, 1000) >= 0);
    atomic_store(&app_bump, 0);
    CHECK(wait_attached(0, 700) >= 0);
    const char *log = finish();
    CHECK(count(log, "detached (heartbeat)") == 1);
}

static void test_foreign_logged_once(void)
{
    start("zzz");
    usleep(1500000);
    CHECK(nb_stats()->attached == 0);
    const char *log = finish();
    CHECK(count(log, "refused page=50: firmware \"zzz\"") == 1);
    CHECK(count(log, "refused page=50: firmware \"zzz\", this nextboxd runs \"testeng\"") == 1);
    CHECK(count(log, "attached page=") == 0);
}

/* Detach, then a new header: a second attach (the daemon's attach number moves on). The events written to the
 * ring while detached belong to no attach and are never applied; the new attach's events are. */
static void test_reattach(void)
{
    start(NULL);
    CHECK(wait_attached(1, 1000) >= 0);
    push_ev(SLNX_EV_ON | 2, 48, 80);
    push_ev(SLNX_EV_OFF | 2, 48, 0);
    CHECK(wait_events(2, 200) >= 0);
    atomic_store(&app_bump, 0);
    CHECK(wait_attached(0, 700) >= 0);
    push_four();                                /* while detached: dropped by the next attach */
    usleep(50000);
    header(NULL, 1000);                         /* the app starts again */
    atomic_store(&app_bump, 1);
    CHECK(wait_attached(1, 1000) >= 0);
    usleep(100000);
    CHECK(nb_stats()->events == 2);
    push_ev(SLNX_EV_ON | 3, 36, 70);
    push_ev(SLNX_EV_OFF | 3, 36, 0);
    CHECK(wait_events(4, 200) >= 0);
    const char *log = finish();
    CHECK(count(log, "attached page=50") == 2);
    CHECK(count(log, "detached (heartbeat)") == 1);
}

int main(void)
{
    snprintf(sock_path, sizeof sock_path, "/tmp/nb-attach-%d.sock", (int)getpid());
    strcpy(lock_path, "/tmp/nb-attach-lock-XXXXXX");
    int fd = mkstemp(lock_path);
    if (fd >= 0) close(fd);
    spilock_set_path(lock_path);
    sram = calloc(1, PIDBG_SRAM_SIZE);
    if (!sram) return 1;
    uint64_t t0 = now_ms();
    RUN(test_attach_and_events);
    RUN(test_heartbeat_detach);
    RUN(test_foreign_logged_once);
    RUN(test_reattach);
    printf("test_attach: %llu ms\n", (unsigned long long)(now_ms() - t0));
    free(sram);
    unlink(lock_path);
    T_DONE();
}
