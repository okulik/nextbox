/* SPDX-License-Identifier: GPL-3.0-only */
/* The mailbox state machine on link_loopback, with a fake clock (now_us). The test plays the Z80: it writes
 * the header, the event ring and STATUS straight into the loopback's memory. */
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/wait.h>
#include <unistd.h>
#include "t.h"
#include "../../proto/slnx.h"
#include "../src/link.h"
#include "../src/mailbox.h"
#include "../src/spilock.h"

#define ST_RUNNING 0x18        /* STATUS: dma_active_n = 1, halted_n = 1, busrq 00, no reset */
#define ST_PAUSED  0x58        /* busrq 10 */
#define ST_RESET   0x80

static uint8_t *sram, nr[256], status;
static link_t *lk;
static mailbox_t *mb;
static uint64_t now;
static mb_event_t ev[256];
static char lock_path[64];

static uint32_t ph(int page) { return 0x040000u + (uint32_t)page * 0x2000u; }
static uint8_t *pg(int page) { return sram + ph(page); }
static unsigned u16(const uint8_t *p) { return p[0] | p[1] << 8; }

static void header(int page, unsigned hb)
{
    uint8_t *p = pg(page);
    p[0] = SLNX_MAGIC0; p[1] = 'L'; p[2] = 'N'; p[3] = 'X';
    p[SLNX_OFF_VERSION] = SLNX_VERSION;
    p[SLNX_OFF_FLAGS] = 0;
    p[SLNX_OFF_APP_HB] = (uint8_t)hb; p[SLNX_OFF_APP_HB + 1] = (uint8_t)(hb >> 8);
}
static void bump_hb(int page)            /* only APP_HB: the rest of the header is left as it is */
{
    uint8_t *p = pg(page) + SLNX_OFF_APP_HB;
    unsigned hb = u16(p) + 1;
    p[0] = (uint8_t)hb; p[1] = (uint8_t)(hb >> 8);
}

/* The Z80's side of the ring: write entry `head`, then advance head. */
static void push_ev(int page, uint8_t st, uint8_t d1, uint8_t d2, uint8_t tick)
{
    uint8_t *p = pg(page), h = p[SLNX_OFF_EV_HEAD];
    uint8_t *e = p + SLNX_OFF_EVRING + h * 4;
    e[0] = st; e[1] = d1; e[2] = d2; e[3] = tick;
    p[SLNX_OFF_EV_HEAD] = (uint8_t)(h + 1);
}

static void fx_init(void)
{
    strcpy(lock_path, "/tmp/sloop-spilock-XXXXXX");
    int fd = mkstemp(lock_path);
    if (fd >= 0) close(fd);
    spilock_set_path(lock_path);
    sram = calloc(1, 0x200000);
    memset(nr, 0, sizeof nr);
    nr[0x7F] = 0xFF;
    status = ST_RUNNING;
    lk = link_loopback_open(sram, nr, &status);
    mb = mb_open(lk);
    now = 1000000;
}
static void fx_free(void)
{
    mb_close(mb); lk->close(lk); free(sram);
    spilock_release();
    unlink(lock_path);
}

static int tick(void) { now += 1000; return mb_tick(mb, now, ev, 256); }

/* Run `ms` 1 ms ticks; if `hb_page` >= 0, the Z80 bumps APP_HB every 20 ms. Returns the ms at which mb_tick
 * returned -1, or -1 if it never did. */
static long run(long ms, int hb_page)
{
    for (long t = 1; t <= ms; t++) {
        if (hb_page >= 0 && t % 20 == 0) bump_hb(hb_page);
        if (tick() < 0) return t;
    }
    return -1;
}

/* Publish a header at `page` and tick until attached (the app bumps APP_HB every 20 ms, as the Z80 does every
 * frame); returns the ms it took, or -1. */
static long attach(int page)
{
    header(page, 1);
    nr[0x7F] = (uint8_t)page;
    for (long t = 1; t <= 1000; t++) {
        if (t % 20 == 0) bump_hb(page);
        tick();
        if (mb_state(mb) == MB_ATTACHED) return t;
    }
    return -1;
}

static void attaches_on_valid_magic(void)
{
    fx_init();
    long t = attach(120);
    CHECK(t >= 0 && t <= 250);
    CHECK(mb_state(mb) == MB_ATTACHED);
    CHECK(mb_page(mb) == 120);
    fx_free();
}

/* M3: sloopd starting while an old header is still valid (a soft reset left SRAM and NR 0x7F; the Next sits at
 * the NextZXOS welcome screen) must not attach until APP_HB moves. */
static void fresh_start_ignores_stale_header(void)
{
    fx_init();
    header(120, 77);
    nr[0x7F] = 120;
    CHECK(run(2000, -1) < 0);
    CHECK(mb_state(mb) == MB_IDLE);
    long t;
    for (t = 1; t <= 1000 && mb_state(mb) == MB_IDLE; t++) {
        if (t % 20 == 0) bump_hb(120);
        tick();
    }
    CHECK(mb_state(mb) == MB_ATTACHED);
    CHECK(t <= 350);
    fx_free();
}

static void stays_idle_on(int page)
{
    header(page, 1);
    nr[0x7F] = (uint8_t)page;
    run(1000, page);
    CHECK(mb_state(mb) == MB_IDLE);
}

static void ignores_reserved_page(void)
{
    fx_init();
    stays_idle_on(32);           /* AlpineNext doorbell */
    stays_idle_on(40);           /* .xspi staging, 40-43 */
    stays_idle_on(43);
    fx_free();
}

static void ignores_bram_page(void)
{
    fx_init();
    stays_idle_on(10);           /* bank 5 and page 14 live in the ULA BRAM: their SRAM is not what the CPU sees */
    stays_idle_on(11);
    stays_idle_on(14);
    fx_free();
}

static void ignores_bad_magic_or_version(void)
{
    fx_init();
    header(120, 1);
    pg(120)[SLNX_OFF_VERSION] = SLNX_VERSION + 1;
    nr[0x7F] = 120;
    run(1000, -1);
    CHECK(mb_state(mb) == MB_IDLE);
    header(120, 1);
    pg(120)[3] = 'Y';
    run(1000, -1);
    CHECK(mb_state(mb) == MB_IDLE);
    fx_free();
}

static void reads_events_in_order_and_advances_tail(void)
{
    fx_init();
    CHECK(attach(120) >= 0);
    push_ev(120, SLNX_EV_ON | 1, 60, 100, 7);
    push_ev(120, SLNX_EV_OFF | 1, 60, 0, 8);
    push_ev(120, SLNX_EV_ON | 3, 36, 90, 9);
    int n = tick();
    CHECK(n == 3);
    CHECK(ev[0].status == (SLNX_EV_ON | 1) && ev[0].data1 == 60 && ev[0].data2 == 100 && ev[0].tick == 7);
    CHECK(ev[1].status == (SLNX_EV_OFF | 1) && ev[1].tick == 8);
    CHECK(ev[2].status == (SLNX_EV_ON | 3) && ev[2].data1 == 36 && ev[2].tick == 9);
    CHECK(pg(120)[SLNX_OFF_EV_TAIL] == pg(120)[SLNX_OFF_EV_HEAD]);
    CHECK(tick() == 0);
    fx_free();
}

static void wraps_at_256(void)
{
    fx_init();
    pg(120)[SLNX_OFF_EV_HEAD] = 250;      /* the attach syncs tail to head: tail 250 */
    CHECK(attach(120) >= 0);
    CHECK(pg(120)[SLNX_OFF_EV_TAIL] == 250);
    for (int i = 0; i < 8; i++) push_ev(120, SLNX_EV_ON, (uint8_t)(40 + i), 100, (uint8_t)i);
    CHECK(pg(120)[SLNX_OFF_EV_HEAD] == 2);
    int n = tick();
    CHECK(n == 8);
    for (int i = 0; i < 8 && i < n; i++) CHECK(ev[i].data1 == 40 + i);
    CHECK(pg(120)[SLNX_OFF_EV_TAIL] == 2);
    fx_free();
}

static void max_limits_events_per_tick(void)
{
    fx_init();
    CHECK(attach(120) >= 0);
    for (int i = 0; i < 10; i++) push_ev(120, SLNX_EV_ON, (uint8_t)i, 100, 0);
    CHECK(mb_tick(mb, now += 1000, ev, 4) == 4);
    CHECK(ev[0].data1 == 0 && ev[3].data1 == 3);
    CHECK(pg(120)[SLNX_OFF_EV_TAIL] == 4);
    CHECK(mb_tick(mb, now += 1000, ev, 4) == 4);
    CHECK(ev[0].data1 == 4);
    CHECK(mb_tick(mb, now += 1000, ev, 4) == 2);
    CHECK(ev[1].data1 == 9);
    fx_free();
}

/* Another nextspi user holding the lock: a real child process with flock(LOCK_EX) on the lock path. */
static pid_t holder_pid;
static int holder_go[2];
static void lock_hold(void)
{
    int ready[2];
    CHECK(pipe(ready) == 0 && pipe(holder_go) == 0);
    holder_pid = fork();
    if (holder_pid == 0) {
        int fd = open(lock_path, O_RDWR);
        char c = flock(fd, LOCK_EX) == 0 ? 'y' : 'n';
        if (write(ready[1], &c, 1) != 1) _exit(2);
        if (read(holder_go[0], &c, 1) < 0) _exit(3);  /* until the parent says so (or closes the pipe) */
        _exit(0);
    }
    char c = 0;
    CHECK(read(ready[0], &c, 1) == 1 && c == 'y');
    close(ready[0]); close(ready[1]);
}
static void lock_free(void)
{
    char c = 'x';
    CHECK(write(holder_go[1], &c, 1) == 1);
    int ws = 0;
    CHECK(waitpid(holder_pid, &ws, 0) == holder_pid && WIFEXITED(ws) && WEXITSTATUS(ws) == 0);
    close(holder_go[0]); close(holder_go[1]);
}

static void pi_hb_every_10_polls(void)
{
    fx_init();
    CHECK(attach(120) >= 0);
    unsigned hb0 = u16(pg(120) + SLNX_OFF_PI_HB);
    for (int i = 0; i < 9; i++) tick();
    CHECK(u16(pg(120) + SLNX_OFF_PI_HB) == hb0);                      /* not yet */
    tick();
    CHECK(u16(pg(120) + SLNX_OFF_PI_HB) == ((hb0 + 1) & 0xFFFF));     /* the 10th poll */
    for (int i = 0; i < 90; i++) tick();
    CHECK(u16(pg(120) + SLNX_OFF_PI_HB) == ((hb0 + 10) & 0xFFFF));    /* 100 polls: 10 bumps */
    fx_free();
}

/* Busy ticks are not polls: the cadence pauses, then resumes with one bump, never two. */
static void pi_hb_busy_tick_keeps_cadence(void)
{
    fx_init();
    CHECK(attach(120) >= 0);
    unsigned hb0 = u16(pg(120) + SLNX_OFF_PI_HB);
    for (int i = 0; i < 9; i++) tick();                                /* one poll short of a bump */
    lock_hold();
    for (int i = 0; i < 5; i++) CHECK(tick() == 0);
    CHECK(u16(pg(120) + SLNX_OFF_PI_HB) == hb0);
    lock_free();
    tick();                                                            /* the 10th completed poll */
    CHECK(u16(pg(120) + SLNX_OFF_PI_HB) == ((hb0 + 1) & 0xFFFF));
    for (int i = 0; i < 9; i++) tick();
    CHECK(u16(pg(120) + SLNX_OFF_PI_HB) == ((hb0 + 1) & 0xFFFF));
    tick();
    CHECK(u16(pg(120) + SLNX_OFF_PI_HB) == ((hb0 + 2) & 0xFFFF));
    fx_free();
}

static void poll_skips_when_lock_busy(void)
{
    fx_init();
    CHECK(attach(120) >= 0);
    push_ev(120, SLNX_EV_ON, 60, 100, 0);
    push_ev(120, SLNX_EV_ON, 64, 100, 0);
    push_ev(120, SLNX_EV_ON, 67, 100, 0);
    lock_hold();
    for (int i = 0; i < 5; i++) CHECK(tick() == 0);
    CHECK(pg(120)[SLNX_OFF_EV_TAIL] == 0);
    CHECK(mb_state(mb) == MB_ATTACHED);
    lock_free();
    CHECK(tick() == 3);
    CHECK(pg(120)[SLNX_OFF_EV_TAIL] == 3);
    fx_free();
}

/* I1: persistent link errors while attached stop every check; they must not keep sloopd attached for ever. */
static void link_errors_while_attached_detach(void)
{
    fx_init();
    CHECK(attach(120) >= 0);
    CHECK(run(300, 120) < 0);
    link_loopback_fail(lk, -5);
    long t = run(2000, 120);
    CHECK(t >= 500 && t <= 700);
    CHECK(mb_state(mb) == MB_IDLE);
    CHECK(strcmp(mb_reason(mb), "link") == 0);
    int first = 0, last = 0;
    CHECK(mb_link_errors(mb, &first, &last) > 0);
    CHECK(first == -5 && last == -5);
    fx_free();
}

/* Busy is a legitimate other user (push, debugger): never a detach, however long. Chosen: no limit, because
 * once the lock is free the next check compares APP_HB with the last value seen (next test). */
static void busy_never_detaches(void)
{
    fx_init();
    CHECK(attach(120) >= 0);
    lock_hold();
    CHECK(run(3000, 120) < 0);
    lock_free();
    CHECK(run(1000, 120) < 0);
    CHECK(mb_state(mb) == MB_ATTACHED);
    int first, last;
    CHECK(mb_link_errors(mb, &first, &last) == 0);
    fx_free();
}

static void app_died_under_busy_detaches_at_first_check(void)
{
    fx_init();
    CHECK(attach(120) >= 0);
    lock_hold();
    CHECK(run(2000, -1) < 0);                  /* the app stops while the lock is held */
    lock_free();
    long t = run(1000, -1);
    CHECK(t >= 0 && t <= 110);                 /* the next check: APP_HB unchanged for 2 s */
    CHECK(strcmp(mb_reason(mb), "heartbeat") == 0);
    fx_free();
}

/* One transient error, then the lock is busy for a long time: busy holds the link detach off. */
static void transient_error_then_busy_stays_attached(void)
{
    fx_init();
    CHECK(attach(120) >= 0);
    link_loopback_fail(lk, -5);
    CHECK(tick() == 0);
    link_loopback_fail(lk, 0);
    lock_hold();
    CHECK(run(2000, 120) < 0);
    lock_free();
    CHECK(run(1000, 120) < 0);
    CHECK(mb_state(mb) == MB_ATTACHED);
    fx_free();
}

static void idle_link_errors_are_counted(void)
{
    fx_init();
    header(120, 1);
    nr[0x7F] = 120;
    link_loopback_fail(lk, -110);
    run(1000, 120);
    CHECK(mb_state(mb) == MB_IDLE);
    int first = 0, last = 0;
    uint32_t n = mb_link_errors(mb, &first, &last);
    CHECK(n >= 4 && n <= 5);                   /* one per idle check (every 250 ms), not one per tick */
    CHECK(first == -110);
    link_loopback_fail(lk, 0);
    CHECK(run(1000, 120) < 0);
    CHECK(mb_state(mb) == MB_ATTACHED);
    fx_free();
}

static void detach_on_magic_cleared(void)
{
    fx_init();
    CHECK(attach(120) >= 0);
    CHECK(run(300, 120) < 0);
    pg(120)[0] = 0;                            /* the app quits: clears the magic */
    long t = run(1000, 120);
    CHECK(t >= 0 && t <= 500);
    CHECK(mb_state(mb) == MB_IDLE);
    CHECK(strcmp(mb_reason(mb), "magic") == 0);
    fx_free();
}

static void detach_on_had_reset(void)
{
    fx_init();
    CHECK(attach(120) >= 0);
    CHECK(run(300, 120) < 0);
    status |= ST_RESET;
    long t = run(1000, 120);
    CHECK(t >= 0 && t <= 500);
    CHECK(strcmp(mb_reason(mb), "had_reset") == 0);
    fx_free();
}

/* had_reset can be left at 1 by a reset before we attached (nothing clears it): only a 0 -> 1 change is a
 * reset (as tools/nxdev/dzrp.py does). */
static void had_reset_already_set_at_attach_is_not_detach(void)
{
    fx_init();
    status = ST_RUNNING | ST_RESET;
    CHECK(attach(120) >= 0);
    CHECK(run(2000, 120) < 0);
    status = ST_RUNNING;
    CHECK(run(300, 120) < 0);
    status = ST_RUNNING | ST_RESET;
    long t = run(1000, 120);
    CHECK(t >= 0 && t <= 500);
    CHECK(strcmp(mb_reason(mb), "had_reset") == 0);
    fx_free();
}

static void paused_cpu_is_not_detach(void)
{
    fx_init();
    CHECK(attach(120) >= 0);
    status = ST_PAUSED;                        /* the debugger paused the Z80: APP_HB stops */
    CHECK(run(5000, -1) < 0);
    CHECK(mb_state(mb) == MB_ATTACHED);
    status = ST_RUNNING;                       /* resumed, but the heartbeat still does not move */
    long t = run(2000, -1);
    CHECK(t >= 400 && t <= 700);
    CHECK(strcmp(mb_reason(mb), "heartbeat") == 0);
    fx_free();
}

static void heartbeat_timeout_detaches(void)
{
    fx_init();
    CHECK(attach(120) >= 0);
    long t = run(2000, -1);
    CHECK(t >= 500 && t <= 700);
    CHECK(mb_state(mb) == MB_IDLE);
    CHECK(strcmp(mb_reason(mb), "heartbeat") == 0);
    fx_free();
}

/* The heartbeat detach comes within 500 ms of the app's last APP_HB bump, not up to a check interval later. */
static void heartbeat_detach_within_500ms_of_last_bump(void)
{
    fx_init();
    CHECK(attach(120) >= 0);
    for (int phase = 0; phase < 100; phase += 7) {   /* the app stops at different points between two checks */
        CHECK(run(1000 + phase, 120) < 0);           /* live; the last bump is at the run's last multiple of 20 */
        long since = (1000 + phase) % 20;            /* ms from that bump to the end of the live run */
        long t = run(2000, -1);
        CHECK(t > 0 && since + t <= 500 && since + t >= 400);   /* 400..500 ms after the last bump */
        CHECK(strcmp(mb_reason(mb), "heartbeat") == 0);
        long a = attach(120);                        /* back for the next phase */
        CHECK(a >= 0);
    }
    fx_free();
}

static void live_heartbeat_stays_attached(void)
{
    fx_init();
    CHECK(attach(120) >= 0);
    CHECK(run(5000, 120) < 0);
    CHECK(mb_state(mb) == MB_ATTACHED);
    fx_free();
}

/* After a detach, the old header can still be valid in SRAM (SRAM and NR 0x7F survive a soft reset): attach
 * again only once APP_HB moves. */
static void no_reattach_to_stale_header(void)
{
    fx_init();
    CHECK(attach(120) >= 0);
    CHECK(run(2000, -1) >= 0);                 /* heartbeat detach; header and NR 0x7F still there */
    run(2000, -1);
    CHECK(mb_state(mb) == MB_IDLE);
    long t;
    for (t = 1; t <= 1000 && mb_state(mb) == MB_IDLE; t++) {
        if (t % 20 == 0) bump_hb(120);         /* the app is back */
        tick();
    }
    CHECK(mb_state(mb) == MB_ATTACHED);
    CHECK(t <= 600);
    fx_free();
}

static void forced_detach_returns_to_idle(void)
{
    fx_init();
    CHECK(attach(120) >= 0);
    mb_detach(mb, "player lock busy");
    CHECK(mb_state(mb) == MB_IDLE);
    CHECK(strcmp(mb_reason(mb), "player lock busy") == 0);
    fx_free();
}

int main(void)
{
    RUN(attaches_on_valid_magic);
    RUN(ignores_reserved_page);
    RUN(ignores_bram_page);
    RUN(ignores_bad_magic_or_version);
    RUN(reads_events_in_order_and_advances_tail);
    RUN(wraps_at_256);
    RUN(max_limits_events_per_tick);
    RUN(pi_hb_every_10_polls);
    RUN(pi_hb_busy_tick_keeps_cadence);
    RUN(poll_skips_when_lock_busy);
    RUN(detach_on_magic_cleared);
    RUN(detach_on_had_reset);
    RUN(had_reset_already_set_at_attach_is_not_detach);
    RUN(paused_cpu_is_not_detach);
    RUN(heartbeat_timeout_detaches);
    RUN(heartbeat_detach_within_500ms_of_last_bump);
    RUN(live_heartbeat_stays_attached);
    RUN(no_reattach_to_stale_header);
    RUN(forced_detach_returns_to_idle);
    RUN(fresh_start_ignores_stale_header);
    RUN(link_errors_while_attached_detach);
    RUN(busy_never_detaches);
    RUN(app_died_under_busy_detaches_at_first_check);
    RUN(transient_error_then_busy_stays_attached);
    RUN(idle_link_errors_are_counted);
    T_DONE();
}
