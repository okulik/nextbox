/* SPDX-License-Identifier: MIT */
/* nextboxd's attach mode end to end, in real time: nextboxd.c built with -DNB_NO_MAIN runs nb_run_attach on a
 * thread over a loopback link, with testeng and the null audio device. A fake app thread plays the Next: it
 * publishes a v5 header in page 50 (bulk pages 60, 61; file pages 70-72), sets NR 0x7F and bumps APP_HB every 20 ms. Each test runs its own
 * nb_run_attach; the daemon's stderr is captured and shown when a test fails. The time bounds are generous.
 * Commands go through the app's command ring (seq from 1 in each test) and come back in REPLY_ST/REPLY_SEQ; the
 * engine's state comes back in the state block. File images go through the file area and testeng's file hooks. */
#include <fcntl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <time.h>
#include <unistd.h>
#include "t.h"
#include "capture.h"
#include "parse.h"
#include "../../proto/crc32.h"
#include "../../proto/nbnx.h"
#include "../src/link.h"
#include "../src/pidbg.h"
#include "../src/spilock.h"
#include "../src/stats.h"

/* nextboxd.c, built with -DNB_NO_MAIN */
int nb_run_attach(const nb_opts_t *o, link_t *link);
void nb_stop(void);
const stats_t *nb_stats(void);

extern const engine_t testeng_engine, testdemo_engine, testev_engine;
extern _Atomic unsigned testeng_demo_inits, testeng_demo_ticks;
extern unsigned testeng_notes;                  /* testeng.c */
extern _Atomic unsigned testeng_counter;
extern atomic_int testeng_hold, testeng_held;
extern _Atomic unsigned testeng_blocks, testeng_cmd_n, testeng_bulk_mask, testeng_dirty_calls, testeng_bulk_calls[8],
                        testeng_detached_calls;
extern unsigned testeng_cmd_a0[256], testeng_cmd_blk[256];
extern _Atomic unsigned testeng_file_ask, testeng_file_polls, testeng_taken_n;
extern unsigned testeng_taken_len, testeng_taken_kind, testeng_taken_ok, testeng_taken_det;
extern uint8_t testeng_taken_buf[NBNX_FILE_MAX];
uint8_t testeng_file_byte(unsigned i);
extern uint8_t testeng_ev[64][4];               /* testev: the events its hook got */
extern _Atomic unsigned testeng_ev_n;
#define TESTENG_FILE_LEN  10000                 /* testeng.c: its image */
#define TESTENG_FILE_KIND 0x5C
static const engine_t *const engines[] = { &testeng_engine, &testdemo_engine, &testev_engine, NULL };

#define PAGE       50
#define BULK_P0    60                           /* the app's bulk pages */
#define BULK_P1    61
#define FILE_P0    70                           /* the app's file pages: 70, 71, 72 */
#define ST_RUNNING 0x18                         /* STATUS: dma_active_n = 1, halted_n = 1, busrq 00, no reset */

static uint8_t *sram, nr[256], status;
static link_t *lk;
static nb_opts_t opts;
static char sock_path[64], lock_path[64], args[160];
static pthread_t runner, app;
static atomic_int app_bump, app_quit;
static const char *app_fwid;
static int fail_at_start;
static unsigned app_session;                    /* SESSION the header carries: 0 = none (every attach is new) */
static uint8_t app_fpage1 = FILE_P0 + 1;        /* FILE1 the header carries (0xFF: none) */
static uint8_t app_seq;                         /* the app's last command seq */

static uint8_t *pg(void) { return sram + PIDBG_PAGE_PHYS(PAGE); }

static uint64_t now_ms(void)
{
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u;
}

/* A v5 header with the given FWID (NULL: generic) and APP_HB = hb; the ring indexes are left as they are. */
static void header(const char *fwid, unsigned hb)
{
    uint8_t *p = pg();
    p[0] = NBNX_MAGIC0; p[1] = NBNX_MAGIC1; p[2] = NBNX_MAGIC2; p[3] = NBNX_MAGIC3;
    p[NBNX_OFF_VERSION] = NBNX_VERSION;
    p[NBNX_OFF_FLAGS] = 0;
    p[NBNX_OFF_SESSION] = (uint8_t)app_session; p[NBNX_OFF_SESSION + 1] = (uint8_t)(app_session >> 8);
    p[NBNX_OFF_BULK0] = BULK_P0; p[NBNX_OFF_BULK1] = BULK_P1;
    for (int i = 0; i < NBNX_FILE_PAGES; i++) p[NBNX_OFF_FILE0 + i] = (uint8_t)(FILE_P0 + i);
    p[NBNX_OFF_FILE1] = app_fpage1;
    p[NBNX_OFF_APP_HB] = (uint8_t)hb; p[NBNX_OFF_APP_HB + 1] = (uint8_t)(hb >> 8);
    memset(p + NBNX_OFF_FWID, 0, NBNX_FWID_LEN);
    if (fwid) memcpy(p + NBNX_OFF_FWID, fwid, strlen(fwid) < NBNX_FWID_LEN ? strlen(fwid) : NBNX_FWID_LEN);
}

static void bump_hb(void)
{
    uint8_t *p = pg() + NBNX_OFF_APP_HB;
    unsigned hb = (unsigned)(p[0] | p[1] << 8) + 1;
    p[0] = (uint8_t)hb; p[1] = (uint8_t)(hb >> 8);
}

/* The Z80's side of the event ring: write entry `head`, then advance head. */
static void push_ev_tick(uint8_t st, uint8_t d1, uint8_t d2, uint8_t tick)
{
    uint8_t *p = pg(), h = p[NBNX_OFF_EV_HEAD];
    uint8_t *e = p + NBNX_OFF_EVRING + h * 4;
    e[0] = st; e[1] = d1; e[2] = d2; e[3] = tick;
    atomic_thread_fence(memory_order_release);
    p[NBNX_OFF_EV_HEAD] = (uint8_t)(h + 1);
}
static void push_ev(uint8_t st, uint8_t d1, uint8_t d2) { push_ev_tick(st, d1, d2, 0); }

/* The Z80's side of the command ring: entry at CMD_HEAD (seq, op, a0..a4, sum), then advance head. */
static uint8_t cmd_sum(const uint8_t *e)
{
    unsigned s = NBNX_CMD_SUM_SEED;
    for (int i = 0; i < NBNX_CMD_LEN - 1; i++) s += e[i];
    return (uint8_t)s;
}
static uint8_t send_cmd(uint8_t op, uint8_t a0)
{
    uint8_t *p = pg(), h = p[NBNX_OFF_CMD_HEAD];
    uint8_t *e = p + NBNX_OFF_CMDRING + (h & (NBNX_CMD_N - 1)) * NBNX_CMD_LEN;
    uint8_t seq = ++app_seq;
    e[0] = seq; e[1] = op; e[2] = a0; e[3] = e[4] = e[5] = e[6] = 0;
    e[7] = cmd_sum(e);
    atomic_thread_fence(memory_order_release);
    p[NBNX_OFF_CMD_HEAD] = (uint8_t)((h + 1) & (NBNX_CMD_N - 1));
    return seq;
}

/* Poll until REPLY_SEQ == seq, at most `ms`; returns REPLY_ST, or -1. */
static int wait_reply(uint8_t seq, long ms)
{
    uint64_t t0 = now_ms();
    for (;;) {
        volatile uint8_t *p = pg();
        if (p[NBNX_OFF_REPLY_SEQ] == seq) { atomic_thread_fence(memory_order_acquire); return p[NBNX_OFF_REPLY_ST]; }
        if ((long)(now_ms() - t0) > ms) return -1;
        usleep(1000);
    }
}

/* Poll until the state block is complete (STATE_SEQ even) with LEN 4, VER 1 and counter byte c; at most `ms`.
 * Returns the ms it took, or -1. */
static long wait_state(uint8_t c, long ms)
{
    uint64_t t0 = now_ms();
    for (;;) {
        volatile uint8_t *p = pg();
        uint8_t s1 = p[NBNX_OFF_STATE_SEQ];
        atomic_thread_fence(memory_order_acquire);
        int ok = !(s1 & 1) && s1 != 0 && p[NBNX_OFF_STATE_LEN] == 4 && p[NBNX_OFF_STATE_LEN + 1] == 0 &&
                 p[NBNX_OFF_STATE_VER] == 1 && p[NBNX_OFF_STATE] == c && p[NBNX_OFF_STATE + 1] == 0xA5 &&
                 p[NBNX_OFF_STATE + 2] == 0x5A;
        atomic_thread_fence(memory_order_acquire);
        long dt = (long)(now_ms() - t0);
        if (ok && p[NBNX_OFF_STATE_SEQ] == s1) return dt;
        if (dt > ms) return -1;
        usleep(1000);
    }
}

/* Poll until nb_stats()->cmds == want, at most `ms`; returns the ms it took, or -1. */
static long wait_cmds(uint32_t want, long ms)
{
    uint64_t t0 = now_ms();
    for (;;) {
        long dt = (long)(now_ms() - t0);
        if (nb_stats()->cmds == want) return dt;
        if (dt > ms) return -1;
        usleep(1000);
    }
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
static const char *start_extra = "";
static void start(const char *fwid)
{
    fail_at_start = t_fail;
    memset(sram, 0, PIDBG_SRAM_SIZE);
    memset(nr, 0, sizeof nr);
    nr[0x7F] = 0xFF;
    status = ST_RUNNING;
    lk = link_loopback_open(sram, nr, &status);
    CHECK(lk != NULL);
    snprintf(args, sizeof args, "--device null --link loopback --seconds 4 --sock %s %s", sock_path, start_extra);
    CHECK(parse_with(engines, args, &opts) == 0);
    app_fwid = fwid;
    app_seq = 0;
    atomic_store(&testeng_cmd_n, 0); atomic_store(&testeng_bulk_mask, 0); atomic_store(&testeng_counter, 0);
    atomic_store(&testeng_hold, 0);
    atomic_store(&testeng_file_ask, NB_FILE_NONE); atomic_store(&testeng_taken_n, 0);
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
    app_session = 0;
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
    push_ev(NBNX_EV_ON | 0, 60, 100);
    push_ev(NBNX_EV_ON | 1, 64, 90);
    push_ev(NBNX_EV_OFF | 0, 60, 0);
    push_ev(NBNX_EV_OFF | 1, 64, 0);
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

/* An engine with the event hook gets every event as its 4 bytes (status, d1, d2, tick), in ring order, the
 * hold key event (NBNX_EV_CTL) and a key number (data1 bit 7) included, and the daemon decodes no note for it. */
static void test_event_hook_gets_raw_events(void)
{
    static const uint8_t want[5][4] = {
        { NBNX_EV_ON | 1, 60, 0x6C, 7 }, { NBNX_EV_CTL | 1, 0, 0x7C, 8 }, { NBNX_EV_OFF | 1, 60, 0x74, 9 },
        { NBNX_EV_ON | 2, 0x85, 0xC1, 10 }, { NBNX_EV_CTL | 2, 0, 0xC1, 11 },
    };
    start_extra = "--engine testev";
    atomic_store(&testeng_ev_n, 0);
    start(NULL);
    CHECK(wait_attached(1, 1000) >= 0);
    unsigned notes = testeng_notes;
    for (int i = 0; i < 5; i++) push_ev_tick(want[i][0], want[i][1], want[i][2], want[i][3]);
    CHECK(wait_events(5, 200) >= 0);
    CHECK(atomic_load(&testeng_ev_n) == 5);
    for (int i = 0; i < 5; i++) CHECK(!memcmp(testeng_ev[i], want[i], 4));
    CHECK(testeng_notes == notes);
    finish();
    start_extra = "";
}

/* With no hook the daemon decodes the notes as before: the note on and off reach note, NBNX_EV_CTL is ignored. */
static void test_no_hook_keeps_note_decode(void)
{
    atomic_store(&testeng_ev_n, 0);
    start(NULL);
    CHECK(wait_attached(1, 1000) >= 0);
    unsigned notes = testeng_notes;
    push_ev(NBNX_EV_CTL | 0, 0, 0x6C);
    push_ev(NBNX_EV_ON | 0, 60, 0x6C);
    push_ev(NBNX_EV_OFF | 0, 60, 0x64);
    CHECK(wait_events(2, 200) >= 0);
    usleep(20000);
    CHECK(nb_stats()->events == 2);
    CHECK(testeng_notes - notes == 2);
    CHECK(atomic_load(&testeng_ev_n) == 0);
    finish();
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
    push_ev(NBNX_EV_ON | 2, 48, 80);
    push_ev(NBNX_EV_OFF | 2, 48, 0);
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
    push_ev(NBNX_EV_ON | 3, 36, 70);
    push_ev(NBNX_EV_OFF | 3, 36, 0);
    CHECK(wait_events(4, 200) >= 0);
    const char *log = finish();
    CHECK(count(log, "attached page=50") == 2);
    CHECK(count(log, "detached (heartbeat)") == 1);
}

static void test_ping_reply(void)
{
    start(NULL);
    CHECK(wait_attached(1, 1000) >= 0);
    uint64_t t0 = now_ms();
    uint8_t seq = send_cmd(NBNX_OP_PING, 0);
    CHECK(seq == 1);
    CHECK(wait_reply(seq, 50) == NBNX_RS_OK);
    CHECK(now_ms() - t0 <= 50);
    CHECK(wait_cmds(1, 50) >= 0);
    finish();
}

static void test_engine_command(void)
{
    start(NULL);
    CHECK(wait_attached(1, 1000) >= 0);
    uint64_t t0 = now_ms();
    uint8_t seq = send_cmd(0x10, 9);
    CHECK(wait_state(9, 100) >= 0);
    CHECK(now_ms() - t0 <= 100);
    CHECK(wait_reply(seq, 50) == NBNX_RS_OK);
    CHECK(nb_stats()->state_writes >= 1);
    finish();
}

static void test_badop_badarg(void)
{
    start(NULL);
    CHECK(wait_attached(1, 1000) >= 0);
    uint8_t seq = send_cmd(0x33, 1);
    CHECK(wait_reply(seq, 50) == NBNX_RS_BADOP);
    seq = send_cmd(0x10, 0xFF);
    CHECK(wait_reply(seq, 50) == NBNX_RS_BADARG);
    CHECK(wait_cmds(2, 50) >= 0);
    finish();
}

static void test_fwid_matches_engine(void)
{
    start("testeng");
    CHECK(wait_attached(1, 1000) >= 0);
    uint8_t seq = send_cmd(NBNX_OP_PING, 0);
    CHECK(wait_reply(seq, 50) == NBNX_RS_OK);
    const char *log = finish();
    CHECK(count(log, "attached page=50") == 1);
    CHECK(count(log, "refused page=") == 0);
}

/* A command the mailbox thread has queued for attach N, still unapplied when attach N+1 starts, is dropped:
 * testeng parks the audio thread in render, the command goes into the queue, the app stops and starts again
 * (the mailbox detaches and attaches anew), then the audio thread goes on. */
static void test_old_attach_commands_dropped(void)
{
    start(NULL);
    CHECK(wait_attached(1, 1000) >= 0);
    uint8_t seq = send_cmd(0x10, 3);
    CHECK(wait_reply(seq, 50) == NBNX_RS_OK);
    CHECK(atomic_load(&testeng_counter) == 3);
    atomic_store(&testeng_hold, 1);
    uint64_t t0 = now_ms();
    while (!atomic_load(&testeng_held) && now_ms() - t0 < 200) usleep(1000);
    CHECK(atomic_load(&testeng_held));
    send_cmd(0x10, 7);
    CHECK(wait_cmds(2, 50) >= 0);               /* read by the mailbox thread, so queued for this attach */
    usleep(20000);
    atomic_store(&app_bump, 0);                 /* the app stops: heartbeat detach */
    usleep(700000);
    header(NULL, 1000);                         /* the app starts again: a new attach clears the counters */
    atomic_store(&app_bump, 1);
    CHECK(wait_cmds(0, 1000) >= 0);
    atomic_store(&testeng_hold, 0);             /* the audio thread goes on */
    usleep(100000);
    CHECK(wait_attached(1, 500) >= 0);
    CHECK(atomic_load(&testeng_counter) == 3);  /* the queued a0 = 7 was not applied */
    seq = send_cmd(0x10, 11);
    CHECK(wait_reply(seq, 50) == NBNX_RS_OK);
    CHECK(wait_state(11, 100) >= 0);
    const char *log = finish();
    CHECK(count(log, "detached (heartbeat)") == 1);
    CHECK(count(log, "attached page=50") == 2);
}

/* --attach-demo: demo_init once per attach (a re-attach runs it again), demo_tick every block, notes and commands
 * still applied */
static void test_attach_demo_ticks(void)
{
    start_extra = "--engine testdemo --attach-demo";
    atomic_store(&testeng_demo_inits, 0); atomic_store(&testeng_demo_ticks, 0);
    start("testeng");
    CHECK(atomic_load(&testeng_demo_inits) == 0);       /* not before an attach */
    CHECK(wait_attached(1, 1000) >= 0);
    usleep(100000);
    CHECK(atomic_load(&testeng_demo_inits) == 1);
    CHECK(atomic_load(&testeng_demo_ticks) > 0);
    uint8_t seq = send_cmd(0x10, 9);
    CHECK(wait_reply(seq, 50) == NBNX_RS_OK);
    CHECK(wait_state(9, 100) >= 0);
    unsigned notes = testeng_notes;
    push_ev(0x90, 60, 100);
    usleep(100000);
    CHECK(testeng_notes - notes == 1);
    usleep(700000);                                      /* the app stops: detach */
    atomic_store(&app_bump, 0);
    CHECK(wait_attached(0, 2000) >= 0);
    unsigned ticks = atomic_load(&testeng_demo_ticks);
    usleep(100000);
    CHECK(atomic_load(&testeng_demo_ticks) == ticks);    /* no ticks while detached */
    atomic_store(&app_bump, 1);                          /* ... and again */
    CHECK(wait_attached(1, 2000) >= 0);
    usleep(100000);
    CHECK(atomic_load(&testeng_demo_inits) == 2);
    CHECK(atomic_load(&testeng_demo_ticks) > ticks);
    finish();
    start_extra = "";
}


/* ---- Plan 3: bulk, detach hook, command cap, re-attach ---- */
static volatile uint8_t *slot_at(int k) { return sram + PIDBG_PAGE_PHYS(k < 4 ? BULK_P0 : BULK_P1) + (k & 3) * NBNX_BULK_SLOT; }

/* Poll until every slot holds a complete image of testeng (seq even and == seq, len 16, ver 3, data[0] == slot,
 * data[1] == counter c); at most `ms`. Returns the ms it took, or -1. */
static long wait_slots(unsigned seq, uint8_t c, long ms)
{
    uint64_t t0 = now_ms();
    for (;;) {
        int ok = 1;
        for (int k = 0; k < 8; k++) {
            volatile uint8_t *s = slot_at(k);
            ok &= s[0] == seq && s[1] == 3 && s[2] == 16 && s[3] == 0 && s[4] == k && s[5] == c;
        }
        long dt = (long)(now_ms() - t0);
        if (ok) return dt;
        if (dt > ms) return -1;
        usleep(2000);
    }
}

/* The app stops (heartbeat detach, 400-500 ms) and starts again with `session`. While it is down `during` (if any)
 * runs, e.g. to write commands. */
static void stall(unsigned session, void (*during)(void))
{
    atomic_store(&app_bump, 0);
    usleep(750000);
    if (during) during();
    app_session = session;
    header(NULL, 1000);
    atomic_store(&app_bump, 1);
}

static void queue3(void) { send_cmd(0x10, 21); send_cmd(0x10, 22); send_cmd(0x10, 23); }

/* Same session after a stall: a command the Pi had read before the detach (the audio thread was parked, so it was
 * not applied) and the ones written during the stall are each applied once, in order; the replies come. */
static void test_reattach_same_session_applies_once(void)
{
    app_session = 0x1234;
    start(NULL);
    CHECK(wait_attached(1, 1000) >= 0);
    atomic_store(&testeng_hold, 1);
    uint64_t t0 = now_ms();
    while (!atomic_load(&testeng_held) && now_ms() - t0 < 200) usleep(1000);
    CHECK(atomic_load(&testeng_held));
    send_cmd(0x10, 20);
    CHECK(wait_cmds(1, 100) >= 0);              /* read before the detach, tail advanced, not applied */
    stall(0x1234, queue3);
    usleep(400000);                             /* the mailbox attaches again while the audio thread is parked */
    atomic_store(&testeng_hold, 0);
    CHECK(wait_reply(app_seq, 1000) == NBNX_RS_OK);
    usleep(150000);
    CHECK(atomic_load(&testeng_cmd_n) == 4);
    CHECK(testeng_cmd_a0[0] == 20 && testeng_cmd_a0[1] == 21 && testeng_cmd_a0[2] == 22 && testeng_cmd_a0[3] == 23);
    CHECK(wait_state(23, 200) >= 0);
    finish();
}

/* A new session: the same, and the engine sees none of them. */
static void test_new_session_drops(void)
{
    app_session = 0x1234;
    start(NULL);
    CHECK(wait_attached(1, 1000) >= 0);
    atomic_store(&testeng_hold, 1);
    uint64_t t0 = now_ms();
    while (!atomic_load(&testeng_held) && now_ms() - t0 < 200) usleep(1000);
    CHECK(atomic_load(&testeng_held));
    send_cmd(0x10, 20);
    CHECK(wait_cmds(1, 100) >= 0);
    stall(0x4321, queue3);
    usleep(400000);
    atomic_store(&testeng_hold, 0);
    usleep(300000);
    CHECK(atomic_load(&testeng_cmd_n) == 0);
    uint8_t seq = send_cmd(0x10, 30);           /* the new app works */
    CHECK(wait_reply(seq, 200) == NBNX_RS_OK);
    CHECK(atomic_load(&testeng_cmd_n) == 1 && testeng_cmd_a0[0] == 30);
    finish();
}

static void test_state_rewritten_after_reattach_daemon(void)
{
    app_session = 0x1234;
    start(NULL);
    CHECK(wait_attached(1, 1000) >= 0);
    send_cmd(0x10, 5);
    CHECK(wait_state(5, 200) >= 0);
    atomic_store(&app_bump, 0);
    usleep(750000);
    memset(pg() + NBNX_OFF_STATE, 0, 4);        /* the page loses the state data (len and seq stay) */
    app_session = 0x1234;
    header(NULL, 1000);
    atomic_store(&app_bump, 1);
    CHECK(wait_state(5, 1000) >= 0);            /* written again in full */
    finish();
}

/* A reply from before the stall is never taken as the answer to a command of the new app: the command the audio
 * thread had not applied when the app restarted with a new session is dropped, unanswered, and nothing replaces the
 * page's reply bytes until the new app's own first command is answered. */
static void test_stale_reply_ignored(void)
{
    app_session = 0x1234;
    start(NULL);
    CHECK(wait_attached(1, 1000) >= 0);
    uint8_t seq = send_cmd(0x10, 3);
    CHECK(wait_reply(seq, 100) == NBNX_RS_OK);  /* the page's REPLY_SEQ = 1, REPLY_ST = OK: the old answer */
    atomic_store(&testeng_hold, 1);
    uint64_t t0 = now_ms();
    while (!atomic_load(&testeng_held) && now_ms() - t0 < 200) usleep(1000);
    CHECK(atomic_load(&testeng_held));
    send_cmd(0x10, 7);                          /* seq 2: read, not applied */
    CHECK(wait_cmds(2, 100) >= 0);
    atomic_store(&app_bump, 0);
    usleep(750000);
    pg()[NBNX_OFF_REPLY_SEQ] = 0xEE; pg()[NBNX_OFF_REPLY_ST] = 0xEE;   /* the new app's clean reply area */
    app_session = 0x4321;
    header(NULL, 1000);
    atomic_store(&app_bump, 1);
    usleep(400000);
    atomic_store(&testeng_hold, 0);             /* the audio thread goes on: seq 2 is not applied or answered */
    usleep(300000);
    CHECK(pg()[NBNX_OFF_REPLY_SEQ] == 0xEE && pg()[NBNX_OFF_REPLY_ST] == 0xEE);
    CHECK(atomic_load(&testeng_counter) == 3);
    app_seq = 0xF0;
    seq = send_cmd(0x10, 4);
    CHECK(wait_reply(seq, 200) == NBNX_RS_OK);
    finish();
}

/* A fresh nextboxd process against a page whose slots hold seq 6 (a Z80 that last copied seq 6): all 8 are
 * written again, with seq 8. */
static void test_restart_rewrites_all_slots(void)
{
    app_session = 0x1234;
    start(NULL);
    for (int k = 0; k < 8; k++) slot_at(k)[0] = 6;
    CHECK(wait_attached(1, 1000) >= 0);
    CHECK(wait_slots(8, 0, 1500) >= 0);
    CHECK(nb_stats()->slot_writes >= 8);
    unsigned calls[8];
    for (int k = 0; k < 8; k++) calls[k] = atomic_load(&testeng_bulk_calls[k]);
    CHECK(calls[0] >= 1 && calls[7] >= 1);
    finish();
}

/* A dirty bit: that slot only is asked for and rewritten. */
static void test_bulk_dirty_rewrites_slot(void)
{
    app_session = 0x1234;
    start(NULL);
    CHECK(wait_attached(1, 1000) >= 0);
    CHECK(wait_slots(2, 0, 1500) >= 0);
    unsigned c2 = atomic_load(&testeng_bulk_calls[2]), c3 = atomic_load(&testeng_bulk_calls[3]);
    send_cmd(0x10, 9);
    CHECK(wait_state(9, 200) >= 0);
    atomic_store(&testeng_bulk_mask, 1u << 2);
    uint64_t t0 = now_ms();
    while ((slot_at(2)[0] != 4 || slot_at(2)[5] != 9) && now_ms() - t0 < 500) usleep(1000);
    CHECK(slot_at(2)[0] == 4 && slot_at(2)[5] == 9);
    CHECK(slot_at(3)[0] == 2 && slot_at(3)[5] == 0);
    CHECK(atomic_load(&testeng_bulk_calls[2]) == c2 + 1 && atomic_load(&testeng_bulk_calls[3]) == c3);
    CHECK(atomic_load(&testeng_dirty_calls) > 0);
    finish();
}

static void test_detached_called_once(void)
{
    start(NULL);
    atomic_store(&testeng_detached_calls, 0);
    CHECK(wait_attached(1, 1000) >= 0);
    CHECK(atomic_load(&testeng_detached_calls) == 0);
    atomic_store(&app_bump, 0);
    CHECK(wait_attached(0, 1000) >= 0);
    uint64_t t0 = now_ms();
    while (atomic_load(&testeng_detached_calls) == 0 && now_ms() - t0 < 200) usleep(1000);
    CHECK(atomic_load(&testeng_detached_calls) == 1);
    usleep(150000);
    CHECK(atomic_load(&testeng_detached_calls) == 1);
    finish();
}

/* 40 commands queued while the audio thread is parked: 16, 16 and 8 over three periods, in order. */
static void test_command_cap(void)
{
    start(NULL);
    CHECK(wait_attached(1, 1000) >= 0);
    atomic_store(&testeng_hold, 1);
    uint64_t t0 = now_ms();
    while (!atomic_load(&testeng_held) && now_ms() - t0 < 200) usleep(1000);
    CHECK(atomic_load(&testeng_held));
    atomic_store(&testeng_cmd_n, 0);
    for (int i = 1; i <= 40; i++) send_cmd(0x10, (uint8_t)i);
    CHECK(wait_cmds(40, 500) >= 0);
    atomic_store(&testeng_hold, 0);
    t0 = now_ms();
    while (atomic_load(&testeng_cmd_n) < 40 && now_ms() - t0 < 500) usleep(1000);
    CHECK(atomic_load(&testeng_cmd_n) == 40);
    int groups = 0, sizes[8] = {0}, ordered = 1;
    for (unsigned i = 0; i < 40; i++) {
        if (testeng_cmd_a0[i] != i + 1) ordered = 0;
        if (i && testeng_cmd_blk[i] != testeng_cmd_blk[i - 1]) groups++;
        if (groups < 8) sizes[groups]++;
    }
    CHECK(ordered);
    CHECK(groups == 2 && sizes[0] == 16 && sizes[1] == 16 && sizes[2] == 8);
    finish();
}

/* ---- Plan 4: the file area and the engine's file hooks ---- */
static volatile uint8_t *farea(unsigned i) { return sram + PIDBG_PAGE_PHYS(FILE_P0 + i / NBNX_FILE_PAGE) + i % NBNX_FILE_PAGE; }
static uint8_t timg[NBNX_FILE_MAX];             /* the fake Next's image */
static void fill_timg(void) { for (unsigned i = 0; i < NBNX_FILE_MAX; i++) timg[i] = (uint8_t)((i * 13u + 5u) ^ (i >> 8)); }
static uint32_t crc_of(const uint8_t *b, unsigned n)
{
    uint32_t c = CRC32_INIT;
    for (unsigned i = 0; i < n; i += 4096) c = crc32_update(c, b + i, (uint16_t)(n - i < 4096 ? n - i : 4096));
    return crc32_final(c);
}

/* The Next writes timg's first len bytes into the file area as it would (F_SEQ odd, the image, WHO NEXT + KIND + LEN +
 * CRC, F_SEQ even last); crc_xor spoils the CRC. */
static void next_put_image(unsigned len, uint8_t kind, uint32_t crc_xor)
{
    volatile uint8_t *p = pg();
    uint8_t odd = (uint8_t)(p[NBNX_OFF_F_SEQ] | 1u), even = (uint8_t)(odd + 1u);
    if (!even) even = 2;
    p[NBNX_OFF_F_SEQ] = odd;
    atomic_thread_fence(memory_order_release);
    for (unsigned i = 0; i < len; i++) *farea(i) = timg[i];
    uint32_t crc = crc_of(timg, len) ^ crc_xor;
    p[NBNX_OFF_F_WHO] = NBNX_FW_NEXT; p[NBNX_OFF_F_KIND] = kind;
    p[NBNX_OFF_F_LEN] = (uint8_t)len; p[NBNX_OFF_F_LEN + 1] = (uint8_t)(len >> 8);
    for (int i = 0; i < 4; i++) p[NBNX_OFF_F_CRC + i] = (uint8_t)(crc >> (8 * i));
    atomic_thread_fence(memory_order_release);
    p[NBNX_OFF_F_SEQ] = even;
}

/* Poll until v reads want, at most `ms`; returns the ms it took, or -1. */
static long wait_atomic(_Atomic unsigned *v, unsigned want, long ms)
{
    uint64_t t0 = now_ms();
    for (;;) {
        long dt = (long)(now_ms() - t0);
        if (atomic_load(v) == want) return dt;
        if (dt > ms) return -1;
        usleep(1000);
    }
}

/* The engine asks (testeng_file_ask); returns once its file_poll has taken the ask, with the poll count then. */
static unsigned engine_asks(unsigned what)
{
    atomic_store(&testeng_file_ask, what);
    CHECK(wait_atomic(&testeng_file_ask, NB_FILE_NONE, 500) >= 0);
    return atomic_load(&testeng_file_polls);
}

/* The engine's image lands in the file area, WHO PI, F_SEQ even, the CRC right. file_poll is not called while the
 * send is in flight (the poll count is read before the area: an incomplete area means no poll since the ask), and
 * is called again after it. */
static void test_engine_image_reaches_area(void)
{
    start(NULL);
    CHECK(wait_attached(1, 1000) >= 0);
    unsigned c1 = engine_asks(NB_FILE_SEND), early = 0;
    volatile uint8_t *p = pg();
    uint64_t t0 = now_ms();
    for (;;) {
        unsigned polls = atomic_load(&testeng_file_polls);
        uint8_t seq = p[NBNX_OFF_F_SEQ];
        atomic_thread_fence(memory_order_acquire);
        if (seq && !(seq & 1) && p[NBNX_OFF_F_WHO] == NBNX_FW_PI) break;
        if (polls != c1) early = 1;
        if (now_ms() - t0 > 1000) break;
        usleep(1000);
    }
    CHECK(early == 0);
    CHECK(p[NBNX_OFF_F_SEQ] == 2 && p[NBNX_OFF_F_WHO] == NBNX_FW_PI && p[NBNX_OFF_F_KIND] == TESTENG_FILE_KIND);
    CHECK((p[NBNX_OFF_F_LEN] | p[NBNX_OFF_F_LEN + 1] << 8) == TESTENG_FILE_LEN);
    static uint8_t want[TESTENG_FILE_LEN];
    int same = 1;
    for (unsigned i = 0; i < TESTENG_FILE_LEN; i++) { want[i] = testeng_file_byte(i); same &= *farea(i) == want[i]; }
    CHECK(same);
    uint32_t crc = (uint32_t)p[NBNX_OFF_F_CRC] | (uint32_t)p[NBNX_OFF_F_CRC + 1] << 8 |
                   (uint32_t)p[NBNX_OFF_F_CRC + 2] << 16 | (uint32_t)p[NBNX_OFF_F_CRC + 3] << 24;
    CHECK(crc == crc_of(want, TESTENG_FILE_LEN));
    t0 = now_ms();
    while (atomic_load(&testeng_file_polls) == c1 && now_ms() - t0 < 200) usleep(1000);
    CHECK(atomic_load(&testeng_file_polls) > c1);   /* polled again once the send ended */
    finish();
}

static void test_take_reaches_engine(void)
{
    start(NULL);
    CHECK(wait_attached(1, 1000) >= 0);
    fill_timg();
    next_put_image(20000, 0x33, 0);
    engine_asks(NB_FILE_TAKE);
    CHECK(wait_atomic(&testeng_taken_n, 1, 1000) >= 0);
    CHECK(testeng_taken_ok == 1 && testeng_taken_len == 20000 && testeng_taken_kind == 0x33);
    CHECK(!memcmp(testeng_taken_buf, timg, 20000));
    usleep(100000);
    CHECK(atomic_load(&testeng_taken_n) == 1);
    finish();
}

static void test_take_bad_crc_reaches_engine_not_ok(void)
{
    start(NULL);
    CHECK(wait_attached(1, 1000) >= 0);
    fill_timg();
    next_put_image(5000, 0x33, 1);
    engine_asks(NB_FILE_TAKE);
    CHECK(wait_atomic(&testeng_taken_n, 1, 1000) >= 0);
    CHECK(testeng_taken_ok == 0 && testeng_taken_len == 0);
    usleep(100000);
    CHECK(atomic_load(&testeng_taken_n) == 1);
    finish();
}

/* Mid-take the app goes into a file call: FBUSY set, APP_HB still for 2 s (a 500 ms timeout would detach), then it
 * goes on. Still attached, the take completes, and file_poll is not called while it is in flight. 24 KB in 128-byte pieces, one per 1 ms tick, take about 200 ms: the stall starts while it is in flight. */
static void test_slow_file_call_stays_attached(void)
{
    start(NULL);
    CHECK(wait_attached(1, 1000) >= 0);
    fill_timg();
    next_put_image(NBNX_FILE_MAX, 0x33, 0);
    unsigned c1 = engine_asks(NB_FILE_TAKE);
    pg()[NBNX_OFF_FLAGS] |= NBNX_FLAG_FBUSY;
    atomic_store(&app_bump, 0);
    unsigned polls = atomic_load(&testeng_file_polls);
    CHECK(atomic_load(&testeng_taken_n) == 0);  /* still in flight ... */
    CHECK(polls == c1);                         /* ... and file_poll not called since the ask */
    usleep(2000000);
    CHECK(nb_stats()->attached == 1);
    CHECK(atomic_load(&testeng_taken_n) == 1);
    CHECK(testeng_taken_ok == 1 && testeng_taken_len == NBNX_FILE_MAX && testeng_taken_kind == 0x33);
    CHECK(!memcmp(testeng_taken_buf, timg, NBNX_FILE_MAX));
    CHECK(atomic_load(&testeng_file_polls) > c1);
    /* The call returns: FBUSY clears first and APP_HB moves only later (here after 150 ms, more than a header check
     * interval, so a check always finds FBUSY clear with APP_HB still: the clear restarts the heartbeat clock). */
    pg()[NBNX_OFF_FLAGS] &= (uint8_t)~NBNX_FLAG_FBUSY;
    usleep(150000);
    atomic_store(&app_bump, 1);
    usleep(500000);
    CHECK(nb_stats()->attached == 1);
    const char *log = finish();
    CHECK(count(log, "detached") == 0);
}

/* A put the mailbox drops while attached (FILE1 none: the 10,000-byte image needs it) ends the send: file_poll is
 * called again, and nothing is written into the area. */
static void test_dropped_put_ends_send(void)
{
    app_fpage1 = 0xFF;
    start(NULL);
    CHECK(wait_attached(1, 1000) >= 0);
    unsigned c1 = engine_asks(NB_FILE_SEND);
    uint64_t t0 = now_ms();
    while (atomic_load(&testeng_file_polls) == c1 && now_ms() - t0 < 200) usleep(1000);
    CHECK(atomic_load(&testeng_file_polls) > c1);
    usleep(50000);
    CHECK(pg()[NBNX_OFF_F_SEQ] == 0 && pg()[NBNX_OFF_F_WHO] == NBNX_FW_NONE && *farea(0) == 0);
    CHECK(nb_stats()->attached == 1);
    finish();
    app_fpage1 = FILE_P0 + 1;
}

/* A detach cuts a take: the test holds the SPI lock (the link is busy, the mailbox stands still) while the engine asks,
 * clears the magic, and lets go; the next tick reads the area header, then the header check detaches. file_taken comes
 * once, ok 0, before the detached hook of that attach, and not again after a new attach. */
static void test_take_cut_by_detach(void)
{
    start(NULL);
    CHECK(wait_attached(1, 1000) >= 0);
    fill_timg();
    next_put_image(NBNX_FILE_MAX, 0x33, 0);
    unsigned det = atomic_load(&testeng_detached_calls);
    int fd = open(lock_path, O_RDWR | O_CLOEXEC);
    CHECK(fd >= 0 && flock(fd, LOCK_EX) == 0);
    engine_asks(NB_FILE_TAKE);
    usleep(20000);                              /* the mailbox thread has asked for the take (no link needed) */
    pg()[0] = 0;                                /* the magic goes */
    flock(fd, LOCK_UN);
    close(fd);
    CHECK(wait_attached(0, 1000) >= 0);
    CHECK(wait_atomic(&testeng_taken_n, 1, 500) >= 0);
    CHECK(testeng_taken_ok == 0 && testeng_taken_len == 0);
    CHECK(testeng_taken_det == det);            /* before the detached hook */
    header(NULL, 1000);                         /* the app publishes again: a new attach */
    CHECK(wait_attached(1, 1000) >= 0);
    usleep(200000);
    CHECK(atomic_load(&testeng_taken_n) == 1);
    const char *log = finish();
    CHECK(count(log, "detached (magic)") == 1);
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
    RUN(test_event_hook_gets_raw_events);
    RUN(test_no_hook_keeps_note_decode);
    RUN(test_heartbeat_detach);
    RUN(test_foreign_logged_once);
    RUN(test_reattach);
    RUN(test_ping_reply);
    RUN(test_engine_command);
    RUN(test_badop_badarg);
    RUN(test_fwid_matches_engine);
    RUN(test_old_attach_commands_dropped);
    RUN(test_attach_demo_ticks);
    RUN(test_reattach_same_session_applies_once);
    RUN(test_new_session_drops);
    RUN(test_state_rewritten_after_reattach_daemon);
    RUN(test_stale_reply_ignored);
    RUN(test_restart_rewrites_all_slots);
    RUN(test_bulk_dirty_rewrites_slot);
    RUN(test_detached_called_once);
    RUN(test_command_cap);
    RUN(test_engine_image_reaches_area);
    RUN(test_take_reaches_engine);
    RUN(test_take_bad_crc_reaches_engine_not_ok);
    RUN(test_slow_file_call_stays_attached);
    RUN(test_take_cut_by_detach);
    RUN(test_dropped_put_ends_send);
    printf("test_attach: %llu ms\n", (unsigned long long)(now_ms() - t0));
    free(sram);
    unlink(lock_path);
    T_DONE();
}
