/* SPDX-License-Identifier: MIT */
/* The mailbox state machine on link_loopback, with a fake clock (now_us). The test plays the Z80: it writes
 * the header, the event and command rings and STATUS straight into the loopback's memory. The loopback's test
 * hook (LINK_LOOPBACK_HOOK) sees every raw read and write before the bytes move. */
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/wait.h>
#include <unistd.h>
#include "t.h"
#include "../../proto/nbnx.h"
#include "../../proto/crc32.h"
#include "../src/link.h"
#include "../src/mailbox.h"
#include "../src/spilock.h"

#define ST_RUNNING 0x18        /* STATUS: dma_active_n = 1, halted_n = 1, busrq 00, no reset */
#define ST_PAUSED  0x58        /* busrq 10 */
#define ST_RESET   0x80

static uint8_t *sram, nr[256], status;
static mb_cmd_t cmds[64];
static link_t *lk;
static mailbox_t *mb;
static uint64_t now;
static mb_event_t ev[256];
static char lock_path[64];

static uint32_t ph(int page) { return 0x040000u + (uint32_t)page * 0x2000u; }
static uint8_t *pg(int page) { return sram + ph(page); }
static unsigned u16(const uint8_t *p) { return p[0] | p[1] << 8; }

static unsigned hdr_session;                 /* what header() publishes in SESSION, BULK0 and BULK1 */
static uint8_t hdr_b0 = 0xFF, hdr_b1 = 0xFF;
static uint8_t hdr_f[3] = { 0xFF, 0xFF, 0xFF };    /* FILE0..FILE2 as header() publishes them */

static void header(int page, unsigned hb)
{
    uint8_t *p = pg(page);
    p[0] = NBNX_MAGIC0; p[1] = NBNX_MAGIC1; p[2] = NBNX_MAGIC2; p[3] = NBNX_MAGIC3;
    p[NBNX_OFF_VERSION] = NBNX_VERSION;
    p[NBNX_OFF_FLAGS] = 0;
    p[NBNX_OFF_APP_HB] = (uint8_t)hb; p[NBNX_OFF_APP_HB + 1] = (uint8_t)(hb >> 8);
    p[NBNX_OFF_SESSION] = (uint8_t)hdr_session; p[NBNX_OFF_SESSION + 1] = (uint8_t)(hdr_session >> 8);
    p[NBNX_OFF_BULK0] = hdr_b0; p[NBNX_OFF_BULK1] = hdr_b1;
    p[NBNX_OFF_FILE0] = hdr_f[0]; p[NBNX_OFF_FILE1] = hdr_f[1]; p[NBNX_OFF_FILE2] = hdr_f[2];
}
static void bump_hb(int page)            /* only APP_HB: the rest of the header is left as it is */
{
    uint8_t *p = pg(page) + NBNX_OFF_APP_HB;
    unsigned hb = u16(p) + 1;
    p[0] = (uint8_t)hb; p[1] = (uint8_t)(hb >> 8);
}

static void set_fwid(int page, const char *fw)    /* NULL: generic (all zero) */
{
    uint8_t *f = pg(page) + NBNX_OFF_FWID;
    size_t n = fw ? strlen(fw) : 0;
    memset(f, 0, NBNX_FWID_LEN);
    if (n) memcpy(f, fw, n < NBNX_FWID_LEN ? n : NBNX_FWID_LEN);
}

/* The Z80's side of the command ring: write entry `head` (sum right, or off by one), then advance head. */
static void push_cmd(int page, uint8_t seq, uint8_t op, uint8_t a0, int good)
{
    uint8_t *p = pg(page), h = p[NBNX_OFF_CMD_HEAD];
    uint8_t *e = p + NBNX_OFF_CMDRING + h * NBNX_CMD_LEN;
    e[0] = seq; e[1] = op; e[2] = a0; e[3] = 0; e[4] = 0; e[5] = 0; e[6] = 0;
    uint8_t sum = NBNX_CMD_SUM_SEED;
    for (int i = 0; i < NBNX_CMD_LEN - 1; i++) sum = (uint8_t)(sum + e[i]);
    e[7] = (uint8_t)(good ? sum : sum + 1);
    p[NBNX_OFF_CMD_HEAD] = (uint8_t)((h + 1) & (NBNX_CMD_N - 1));
}

/* The Z80's side of the ring: write entry `head`, then advance head. */
static void push_ev(int page, uint8_t st, uint8_t d1, uint8_t d2, uint8_t tick)
{
    uint8_t *p = pg(page), h = p[NBNX_OFF_EV_HEAD];
    uint8_t *e = p + NBNX_OFF_EVRING + h * 4;
    e[0] = st; e[1] = d1; e[2] = d2; e[3] = tick;
    p[NBNX_OFF_EV_HEAD] = (uint8_t)(h + 1);
}

/* The loopback hook: one mode at a time. */
enum { HK_NONE, HK_HEAD_RACE, HK_STATE, HK_STEAL };
static int hk_mode, hk_reads10, hk_ops, hk_steal_at, hk_fd2 = -1;
static int hk_data_writes, hk_data_n, hk_data_odd;    /* HK_STATE: writes into the state data, bytes of the last */
/* Bulk pages 100 and 101: every transaction that touches them is counted per tick; writes are logged. */
#define BP0 100
#define BP1 101
typedef struct { int slot; unsigned off, n; uint8_t seq_before; } bw_t;
static bw_t bw[256];
static int bw_n, bulk_ops_tick, bulk_ops_max;
static uint8_t *slot_p(int k) { return pg(k < 4 ? BP0 : BP1) + (k & 3) * NBNX_BULK_SLOT; }
/* File pages 102..104 and the file block of page 120: every transaction counts for the tick, writes are logged. */
#define FP0 102
#define FP1 103
#define FP2 104
typedef struct { int kind; uint32_t off; unsigned n; uint8_t seq_before; } fw_t;   /* kind 0 F_SEQ, 1 fields, 2 data */
static fw_t fw[512];
static int fw_n, fr_n, hk_move_at;
static void hk_file(int write, uint32_t phys, uint16_t n)
{
    uint32_t blk = ph(120) + NBNX_OFF_FILE0;
    int in_pages = phys >= ph(FP0) && phys < ph(FP2) + 0x2000u;
    int in_blk = phys >= blk && phys < ph(120) + 0x30u;
    if (!in_pages && !in_blk) return;
    bulk_ops_tick++;
    if (!write) {
        if (in_pages && ++fr_n == hk_move_at) pg(120)[NBNX_OFF_F_SEQ] = (uint8_t)(pg(120)[NBNX_OFF_F_SEQ] + 2);
        return;
    }
    if (fw_n >= 512) return;
    fw[fw_n].kind = in_pages ? 2 : phys == ph(120) + NBNX_OFF_F_SEQ ? 0 : 1;
    fw[fw_n].off = in_pages ? phys - ph(FP0) : phys - ph(120);
    fw[fw_n].n = n; fw[fw_n].seq_before = pg(120)[NBNX_OFF_F_SEQ];
    fw_n++;
}
static void hk_bulk(int write, uint32_t phys, uint16_t n)
{
    hk_file(write, phys, n);
    if (phys < ph(BP0) || phys >= ph(BP1) + 0x2000u) return;
    bulk_ops_tick++;
    if (!write) return;
    uint32_t o = phys - ph(BP0);
    int k = (int)(o / NBNX_BULK_SLOT);
    if (k > 7) return;
    if (bw_n < 256) {
        bw[bw_n].slot = k; bw[bw_n].off = o % NBNX_BULK_SLOT; bw[bw_n].n = n;
        bw[bw_n].seq_before = slot_p(k)[0];
        bw_n++;
    }
}
static void hk(void *ctx, int write, uint32_t phys, uint16_t n)
{
    (void)ctx;
    hk_bulk(write, phys, n);
    if (hk_mode == HK_HEAD_RACE && !write && phys == ph(120) + NBNX_OFF_EV_HEAD && ++hk_reads10 == 1) {   /* the poll reads from TICK; the re-read is the first read at EV_HEAD */
        push_ev(120, NBNX_EV_ON, 99, 100, 0);          /* the Z80 moves EV_HEAD between the poll and the re-read */
        hk_mode = HK_NONE;
    }
    if (hk_mode == HK_STATE && write && phys >= ph(120) + NBNX_OFF_STATE) {
        hk_data_writes++; hk_data_n = n;
        if (!(pg(120)[NBNX_OFF_STATE_SEQ] & 1)) hk_data_odd = 0;
    }
    if (hk_mode == HK_STEAL && ++hk_ops == hk_steal_at) {
        /* Another nextspi user takes the lock right after this op: the next op finds it busy. */
        spilock_release();
        hk_fd2 = open(lock_path, O_RDWR);
        CHECK(hk_fd2 >= 0 && flock(hk_fd2, LOCK_EX | LOCK_NB) == 0);
    }
}
static void hk_unsteal(void)
{
    if (hk_fd2 >= 0) { flock(hk_fd2, LOCK_UN); close(hk_fd2); hk_fd2 = -1; }
    hk_mode = HK_NONE;
}

static void fx_init(void)
{
    strcpy(lock_path, "/tmp/nextbox-spilock-XXXXXX");
    int fd = mkstemp(lock_path);
    if (fd >= 0) close(fd);
    spilock_set_path(lock_path);
    sram = calloc(1, 0x200000);
    memset(nr, 0, sizeof nr);
    nr[0x7F] = 0xFF;
    status = ST_RUNNING;
    lk = link_loopback_open(sram, nr, &status);
    hdr_session = 0; hdr_b0 = hdr_b1 = 0xFF; hdr_f[0] = hdr_f[1] = hdr_f[2] = 0xFF;
    fw_n = fr_n = 0; hk_move_at = 0; bw_n = 0; bulk_ops_tick = bulk_ops_max = 0;
    hk_mode = HK_NONE; hk_reads10 = 0; hk_ops = 0; hk_data_writes = 0; hk_data_n = 0; hk_data_odd = 1;
    link_loopback_hook(lk, hk, NULL);
    mb = mb_open(lk, NULL);
    now = 1000000;
}
static void fx_free(void)
{
    hk_unsteal();
    mb_close(mb); lk->close(lk); free(sram);
    spilock_release();
    unlink(lock_path);
}

static int tick(void)
{
    now += 1000;
    bulk_ops_tick = 0;
    int n = mb_tick(mb, now, ev, 256);
    if (bulk_ops_tick > bulk_ops_max) bulk_ops_max = bulk_ops_tick;
    return n;
}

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

/* M3: nextboxd starting while an old header is still valid (a soft reset left SRAM and NR 0x7F; the Next sits at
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
    pg(120)[NBNX_OFF_VERSION] = NBNX_VERSION + 1;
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
    push_ev(120, NBNX_EV_ON | 1, 60, 100, 7);
    push_ev(120, NBNX_EV_OFF | 1, 60, 0, 8);
    push_ev(120, NBNX_EV_ON | 3, 36, 90, 9);
    int n = tick();
    CHECK(n == 3);
    CHECK(ev[0].status == (NBNX_EV_ON | 1) && ev[0].data1 == 60 && ev[0].data2 == 100 && ev[0].tick == 7);
    CHECK(ev[1].status == (NBNX_EV_OFF | 1) && ev[1].tick == 8);
    CHECK(ev[2].status == (NBNX_EV_ON | 3) && ev[2].data1 == 36 && ev[2].tick == 9);
    CHECK(pg(120)[NBNX_OFF_EV_TAIL] == pg(120)[NBNX_OFF_EV_HEAD]);
    CHECK(tick() == 0);
    fx_free();
}

static void wraps_at_256(void)
{
    fx_init();
    pg(120)[NBNX_OFF_EV_HEAD] = 250;      /* the attach syncs tail to head: tail 250 */
    CHECK(attach(120) >= 0);
    CHECK(pg(120)[NBNX_OFF_EV_TAIL] == 250);
    for (int i = 0; i < 8; i++) push_ev(120, NBNX_EV_ON, (uint8_t)(40 + i), 100, (uint8_t)i);
    CHECK(pg(120)[NBNX_OFF_EV_HEAD] == 2);
    int n = tick();
    CHECK(n == 8);
    for (int i = 0; i < 8 && i < n; i++) CHECK(ev[i].data1 == 40 + i);
    CHECK(pg(120)[NBNX_OFF_EV_TAIL] == 2);
    fx_free();
}

static void max_limits_events_per_tick(void)
{
    fx_init();
    CHECK(attach(120) >= 0);
    for (int i = 0; i < 10; i++) push_ev(120, NBNX_EV_ON, (uint8_t)i, 100, 0);
    CHECK(mb_tick(mb, now += 1000, ev, 4) == 4);
    CHECK(ev[0].data1 == 0 && ev[3].data1 == 3);
    CHECK(pg(120)[NBNX_OFF_EV_TAIL] == 4);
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
    unsigned hb0 = u16(pg(120) + NBNX_OFF_PI_HB);
    for (int i = 0; i < 9; i++) tick();
    CHECK(u16(pg(120) + NBNX_OFF_PI_HB) == hb0);                      /* not yet */
    tick();
    CHECK(u16(pg(120) + NBNX_OFF_PI_HB) == ((hb0 + 1) & 0xFFFF));     /* the 10th poll */
    for (int i = 0; i < 90; i++) tick();
    CHECK(u16(pg(120) + NBNX_OFF_PI_HB) == ((hb0 + 10) & 0xFFFF));    /* 100 polls: 10 bumps */
    fx_free();
}

/* Busy ticks are not polls: the cadence pauses, then resumes with one bump, never two. */
static void pi_hb_busy_tick_keeps_cadence(void)
{
    fx_init();
    CHECK(attach(120) >= 0);
    unsigned hb0 = u16(pg(120) + NBNX_OFF_PI_HB);
    for (int i = 0; i < 9; i++) tick();                                /* one poll short of a bump */
    lock_hold();
    for (int i = 0; i < 5; i++) CHECK(tick() == 0);
    CHECK(u16(pg(120) + NBNX_OFF_PI_HB) == hb0);
    lock_free();
    tick();                                                            /* the 10th completed poll */
    CHECK(u16(pg(120) + NBNX_OFF_PI_HB) == ((hb0 + 1) & 0xFFFF));
    for (int i = 0; i < 9; i++) tick();
    CHECK(u16(pg(120) + NBNX_OFF_PI_HB) == ((hb0 + 1) & 0xFFFF));
    tick();
    CHECK(u16(pg(120) + NBNX_OFF_PI_HB) == ((hb0 + 2) & 0xFFFF));
    fx_free();
}

static void poll_skips_when_lock_busy(void)
{
    fx_init();
    CHECK(attach(120) >= 0);
    push_ev(120, NBNX_EV_ON, 60, 100, 0);
    push_ev(120, NBNX_EV_ON, 64, 100, 0);
    push_ev(120, NBNX_EV_ON, 67, 100, 0);
    lock_hold();
    for (int i = 0; i < 5; i++) CHECK(tick() == 0);
    CHECK(pg(120)[NBNX_OFF_EV_TAIL] == 0);
    CHECK(mb_state(mb) == MB_ATTACHED);
    lock_free();
    CHECK(tick() == 3);
    CHECK(pg(120)[NBNX_OFF_EV_TAIL] == 3);
    fx_free();
}

/* I1: persistent link errors while attached stop every check; they must not keep nextboxd attached for ever. */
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

/* ---- v2 ---- */

static void test_v1_refused(void)
{
    fx_init();
    header(120, 1);
    pg(120)[NBNX_OFF_VERSION] = 1;
    nr[0x7F] = 120;
    run(1000, 120);
    CHECK(mb_state(mb) == MB_IDLE);
    CHECK(strcmp(mb_reason(mb), "version") == 0);
    fx_free();
}

static void test_foreign_fwid_refused(void)
{
    fx_init();
    mb_close(mb); mb = mb_open(lk, "testeng");
    header(120, 1);
    set_fwid(120, "other");
    nr[0x7F] = 120;
    static uint8_t snap[0x2000];
    memcpy(snap, pg(120), sizeof snap);
    run(1000, 120);
    CHECK(mb_state(mb) == MB_IDLE);
    CHECK(strcmp(mb_reason(mb), "firmware") == 0);
    CHECK(strcmp(mb_foreign(mb), "other") == 0);
    CHECK(mb_foreign_page(mb) == 120);
    CHECK(mb_foreign_new(mb) == 1);
    CHECK(mb_foreign_new(mb) == 0);
    run(1000, 120);
    CHECK(mb_foreign_new(mb) == 0);
    CHECK(mb_state(mb) == MB_IDLE);
    memcpy(snap + NBNX_OFF_APP_HB, pg(120) + NBNX_OFF_APP_HB, 2);   /* the app bumped APP_HB; nothing else moved */
    CHECK(memcmp(snap, pg(120), sizeof snap) == 0);
    fx_free();
}

static void test_generic_fwid_accepted(void)
{
    fx_init();
    mb_close(mb); mb = mb_open(lk, "testeng");
    CHECK(attach(120) >= 0);                   /* the header helper leaves FWID all zero */
    CHECK(strcmp(mb_foreign(mb), "") == 0);
    mb_detach(mb, "test");
    set_fwid(120, "testeng");                  /* our own id, NUL-padded */
    CHECK(attach(120) >= 0);
    fx_free();
}

static void test_commands_in_order(void)
{
    fx_init();
    CHECK(attach(120) >= 0);
    push_cmd(120, 1, 0x10, 11, 1);
    push_cmd(120, 2, 0x11, 22, 1);
    push_cmd(120, 3, 0x12, 33, 1);
    CHECK(tick() == 0);
    CHECK(mb_commands(mb, cmds, 64) == 3);
    CHECK(cmds[0].b[0] == 1 && cmds[0].b[1] == 0x10 && cmds[0].b[2] == 11);
    CHECK(cmds[1].b[0] == 2 && cmds[1].b[1] == 0x11 && cmds[1].b[2] == 22);
    CHECK(cmds[2].b[0] == 3 && cmds[2].b[1] == 0x12 && cmds[2].b[2] == 33);
    CHECK(pg(120)[NBNX_OFF_CMD_TAIL] == pg(120)[NBNX_OFF_CMD_HEAD]);
    CHECK(mb_cmds(mb) == 3 && mb_bad(mb) == 0);
    CHECK(mb_commands(mb, cmds, 64) == 0);     /* popped */
    fx_free();
}

static void test_commands_wrap_and_max(void)
{
    fx_init();
    pg(120)[NBNX_OFF_CMD_HEAD] = 60;           /* the attach syncs the tail to the head: tail 60 */
    pg(120)[NBNX_OFF_CMD_TAIL] = 60;
    CHECK(attach(120) >= 0);
    for (int i = 0; i < 8; i++) push_cmd(120, (uint8_t)(i + 1), 0x10, (uint8_t)i, 1);
    CHECK(pg(120)[NBNX_OFF_CMD_HEAD] == 4);
    tick();
    CHECK(pg(120)[NBNX_OFF_CMD_TAIL] == 4);
    CHECK(mb_commands(mb, cmds, 5) == 5);
    CHECK(cmds[0].b[0] == 1 && cmds[4].b[0] == 5);
    CHECK(mb_commands(mb, cmds, 64) == 3);
    CHECK(cmds[0].b[0] == 6 && cmds[2].b[0] == 8);
    fx_free();
}

static void test_torn_command_counted_not_applied(void)
{
    fx_init();
    CHECK(attach(120) >= 0);
    push_cmd(120, 5, 0x10, 1, 0);
    tick();
    CHECK(mb_commands(mb, cmds, 64) == 0);
    CHECK(mb_bad(mb) == 1 && mb_cmds(mb) == 0);
    tick();
    CHECK(pg(120)[NBNX_OFF_REPLY_ST] == NBNX_RS_BADSUM);
    CHECK(pg(120)[NBNX_OFF_REPLY_SEQ] == 5);
    CHECK(pg(120)[NBNX_OFF_CMD_TAIL] == pg(120)[NBNX_OFF_CMD_HEAD]);   /* skipped, not retried */
    fx_free();
}

static void test_head_reread_mismatch_skips_tick(void)
{
    fx_init();
    CHECK(attach(120) >= 0);
    push_ev(120, NBNX_EV_ON, 60, 100, 0);
    push_ev(120, NBNX_EV_ON, 64, 100, 0);
    push_ev(120, NBNX_EV_ON, 67, 100, 0);
    hk_mode = HK_HEAD_RACE;
    CHECK(tick() == 0);
    CHECK(hk_reads10 == 1);                    /* the head moved since the attach: read again */
    CHECK(pg(120)[NBNX_OFF_EV_TAIL] == 0);
    int n = tick();
    CHECK(n == 4);
    CHECK(ev[0].data1 == 60 && ev[2].data1 == 67 && ev[3].data1 == 99);
    CHECK(pg(120)[NBNX_OFF_EV_TAIL] == 4);
    fx_free();
}

static void test_bad_event_skipped(void)
{
    fx_init();
    CHECK(attach(120) >= 0);
    push_ev(120, NBNX_EV_ON | 2, 60, 100, 1);
    push_ev(120, 0xA0, 60, 100, 2);            /* not a key status */
    push_ev(120, NBNX_EV_ON | 4, 60, 100, 3);  /* no track 4 */
    push_ev(120, NBNX_EV_CTL | 5, 0, 0x08, 4);
    push_ev(120, NBNX_EV_OFF | 3, 60, 0, 5);
    int n = tick();
    CHECK(n == 2);
    CHECK(ev[0].status == (NBNX_EV_ON | 2) && ev[0].tick == 1);
    CHECK(ev[1].status == (NBNX_EV_OFF | 3) && ev[1].tick == 5);
    CHECK(mb_bad(mb) == 3);
    CHECK(pg(120)[NBNX_OFF_EV_TAIL] == 5);
    fx_free();
}

/* The key events of a Next app: the hold key event (NBNX_EV_CTL), data1 with bit 7 (a key number, not a pitch)
 * and a flags byte with bit 7 in data2 all pass, unchanged. */
static void test_key_events_pass(void)
{
    fx_init();
    CHECK(attach(120) >= 0);
    push_ev(120, NBNX_EV_CTL | 1, 0, 0x18, 1);
    push_ev(120, NBNX_EV_ON | 2, 0x85, 0xC1, 2);
    push_ev(120, NBNX_EV_OFF | 2, 0x85, 0xC1, 3);
    int n = tick();
    CHECK(n == 3);
    CHECK(ev[0].status == (NBNX_EV_CTL | 1) && ev[0].data1 == 0 && ev[0].data2 == 0x18 && ev[0].tick == 1);
    CHECK(ev[1].status == (NBNX_EV_ON | 2) && ev[1].data1 == 0x85 && ev[1].data2 == 0xC1 && ev[1].tick == 2);
    CHECK(ev[2].status == (NBNX_EV_OFF | 2) && ev[2].data1 == 0x85 && ev[2].data2 == 0xC1 && ev[2].tick == 3);
    CHECK(mb_bad(mb) == 0);
    fx_free();
}

static void test_attach_drops_old_commands(void)
{
    fx_init();
    header(120, 1);
    push_cmd(120, 1, 0x10, 0, 1);
    push_cmd(120, 2, 0x10, 0, 1);
    CHECK(attach(120) >= 0);
    CHECK(pg(120)[NBNX_OFF_CMD_TAIL] == 2);
    CHECK(pg(120)[NBNX_OFF_REPLY_ST] == NBNX_RS_DROPPED);
    CHECK(pg(120)[NBNX_OFF_REPLY_SEQ] == 2);
    for (int i = 0; i < 5; i++) tick();
    CHECK(mb_commands(mb, cmds, 64) == 0);
    CHECK(mb_cmds(mb) == 0);
    fx_free();
}

static void test_reply_written(void)
{
    fx_init();
    CHECK(attach(120) >= 0);
    pg(120)[NBNX_OFF_REPLY_ST] = 0xEE; pg(120)[NBNX_OFF_REPLY_SEQ] = 0xEE;
    mb_reply(mb, 7, 0);
    tick();
    CHECK(pg(120)[NBNX_OFF_REPLY_ST] == 0);
    CHECK(pg(120)[NBNX_OFF_REPLY_SEQ] == 7);
    mb_reply(mb, 8, 1);
    mb_reply(mb, 9, 2);                        /* only the latest is kept */
    tick();
    CHECK(pg(120)[NBNX_OFF_REPLY_ST] == 2);
    CHECK(pg(120)[NBNX_OFF_REPLY_SEQ] == 9);
    fx_free();
}

static void test_state_seqlock(void)
{
    fx_init();
    CHECK(attach(120) >= 0);
    hk_mode = HK_STATE;
    mb_put_state(mb, (const uint8_t *)"ABCD", 4, 1);
    run(20, 120);
    uint8_t *p = pg(120);
    CHECK(p[NBNX_OFF_STATE_SEQ] != 0 && !(p[NBNX_OFF_STATE_SEQ] & 1));
    CHECK(u16(p + NBNX_OFF_STATE_LEN) == 4);
    CHECK(p[NBNX_OFF_STATE_VER] == 1);
    CHECK(memcmp(p + NBNX_OFF_STATE, "ABCD", 4) == 0);
    CHECK(hk_data_writes == 1 && hk_data_odd);
    CHECK(mb_state_writes(mb) == 1);
    fx_free();
}

static void test_state_rate_and_diff(void)
{
    fx_init();
    CHECK(attach(120) >= 0);
    hk_mode = HK_STATE;
    mb_put_state(mb, (const uint8_t *)"ABCD", 4, 1);
    tick();                                    /* written at once: none since the attach */
    CHECK(mb_state_writes(mb) == 1 && hk_data_n == 4);
    uint8_t seq1 = pg(120)[NBNX_OFF_STATE_SEQ];
    for (int i = 0; i < 5; i++) tick();        /* 5 ms later */
    mb_put_state(mb, (const uint8_t *)"ABXD", 4, 1);
    for (int i = 0; i < 14; i++) tick();       /* 19 ms after the first write */
    CHECK(mb_state_writes(mb) == 1);
    CHECK(memcmp(pg(120) + NBNX_OFF_STATE, "ABCD", 4) == 0);
    tick();                                    /* 20 ms */
    CHECK(mb_state_writes(mb) == 2);
    CHECK(memcmp(pg(120) + NBNX_OFF_STATE, "ABXD", 4) == 0);
    CHECK(hk_data_writes == 2 && hk_data_n == 1 && hk_data_odd);
    CHECK(pg(120)[NBNX_OFF_STATE_SEQ] == (uint8_t)(seq1 + 2));
    mb_put_state(mb, (const uint8_t *)"ABXD", 4, 1);   /* the same again: nothing to write */
    run(100, 120);
    CHECK(mb_state_writes(mb) == 2 && hk_data_writes == 2);
    mb_put_state(mb, (const uint8_t *)"ABX", 3, 2);    /* shorter, new version: LEN and VER only */
    run(100, 120);
    CHECK(mb_state_writes(mb) == 3 && hk_data_writes == 2);
    CHECK(u16(pg(120) + NBNX_OFF_STATE_LEN) == 3 && pg(120)[NBNX_OFF_STATE_VER] == 2);
    fx_free();
}

static void test_state_rewritten_after_reattach(void)
{
    fx_init();
    CHECK(attach(120) >= 0);
    hk_mode = HK_STATE;
    mb_put_state(mb, (const uint8_t *)"ABCD", 4, 1);
    tick();
    CHECK(hk_data_writes == 1);
    uint8_t seq1 = pg(120)[NBNX_OFF_STATE_SEQ];
    mb_detach(mb, "test");
    pg(120)[NBNX_OFF_STATE] = 'Z';             /* the page no longer holds what we wrote */
    CHECK(attach(120) >= 0);
    tick();
    CHECK(hk_data_writes == 2 && hk_data_n == 4 && hk_data_odd);   /* in full, though the state did not change */
    CHECK(memcmp(pg(120) + NBNX_OFF_STATE, "ABCD", 4) == 0);
    CHECK(pg(120)[NBNX_OFF_STATE_SEQ] == (uint8_t)(seq1 + 2));     /* the seq goes on from the page's */
    fx_free();
}

/* The lock is taken by someone else right after op k of a tick with events and commands waiting, for every k:
 * whichever op finds it busy, nothing is lost and nothing comes out twice. The tick's ops: 1 poll read,
 * 2 head re-read, 3 event read, 4 command read, 5 EV_TAIL write, 6 CMD_TAIL write, 7 reply write; 8 is the
 * next tick's poll read. */
static void test_busy_link_keeps_everything(void)
{
    for (int k = 1; k <= 8; k++) {
        int fails = t_fail;
        fx_init();
        CHECK(attach(120) >= 0);
        push_ev(120, NBNX_EV_ON, 60, 100, 0);
        push_ev(120, NBNX_EV_OFF, 60, 0, 1);
        push_cmd(120, 1, 0x10, 0, 1);
        push_cmd(120, 2, 0x10, 0, 1);
        push_cmd(120, 3, 0x10, 0, 0);          /* bad: counted once, answered once */
        push_cmd(120, 4, 0x10, 0, 1);
        hk_mode = HK_STEAL; hk_ops = 0; hk_steal_at = k;
        uint8_t evs[16], seqs[16];
        int nev = 0, ncmd = 0;
        for (int t = 0; t < 10; t++) {
            if (t == 3) hk_unsteal();
            int n = tick();
            for (int i = 0; i < n && nev < 16; i++) evs[nev++] = ev[i].tick;
            int c = mb_commands(mb, cmds, 64);
            for (int i = 0; i < c && ncmd < 16; i++) seqs[ncmd++] = cmds[i].b[0];
            if (t == 0) {                      /* what got through before the busy op */
                CHECK(nev == (k <= 4 ? 0 : 2));
                CHECK(ncmd == (k <= 5 ? 0 : 3));
                CHECK((pg(120)[NBNX_OFF_REPLY_SEQ] == 3) == (k >= 7));
            }
        }
        CHECK(nev == 2 && evs[0] == 0 && evs[1] == 1);
        CHECK(ncmd == 3 && seqs[0] == 1 && seqs[1] == 2 && seqs[2] == 4);
        CHECK(mb_cmds(mb) == 3 && mb_bad(mb) == 1);
        CHECK(pg(120)[NBNX_OFF_REPLY_ST] == NBNX_RS_BADSUM && pg(120)[NBNX_OFF_REPLY_SEQ] == 3);
        CHECK(mb_state(mb) == MB_ATTACHED);
        CHECK(mb_link_errors(mb, NULL, NULL) == 0);
        if (t_fail != fails) printf("  (lock taken after op %d)\n", k);
        fx_free();
    }
}

/* ---- v3 ---- */

static void test_v2_refused(void)
{
    fx_init();
    header(120, 1);
    pg(120)[NBNX_OFF_VERSION] = 2;
    nr[0x7F] = 120;
    run(1000, 120);
    CHECK(mb_state(mb) == MB_IDLE);
    CHECK(strcmp(mb_reason(mb), "version") == 0);
    fx_free();
}

/* Attach with `session`, detach, queue two commands, attach again with `session2`. */
static void reattach_with_commands(unsigned session, unsigned session2)
{
    hdr_session = session;
    CHECK(attach(120) >= 0);
    mb_detach(mb, "test");
    push_cmd(120, 1, 0x10, 0, 1);
    push_cmd(120, 2, 0x10, 0, 1);
    pg(120)[NBNX_OFF_REPLY_ST] = 0xEE; pg(120)[NBNX_OFF_REPLY_SEQ] = 0xEE;
    hdr_session = session2;
    CHECK(attach(120) >= 0);
}

static void test_same_session_keeps_commands(void)
{
    fx_init();
    reattach_with_commands(0x1234, 0x1234);
    CHECK(mb_same_session(mb) == 1);
    for (int i = 0; i < 5; i++) tick();
    CHECK(mb_commands(mb, cmds, 64) == 2);
    CHECK(cmds[0].b[0] == 1 && cmds[1].b[0] == 2);
    CHECK(pg(120)[NBNX_OFF_REPLY_ST] == 0xEE && pg(120)[NBNX_OFF_REPLY_SEQ] == 0xEE);   /* no RS_DROPPED */
    CHECK(pg(120)[NBNX_OFF_CMD_TAIL] == 2);
    fx_free();
}

/* A command read from the ring (CMD_TAIL already advanced) but not yet popped survives a same-session re-attach,
 * once; a new session forgets it. */
static void test_same_session_keeps_unpopped(void)
{
    fx_init();
    hdr_session = 0x1234;
    CHECK(attach(120) >= 0);
    push_cmd(120, 1, 0x10, 0, 1);
    for (int i = 0; i < 5; i++) tick();
    CHECK(pg(120)[NBNX_OFF_CMD_TAIL] == 1);          /* taken from the ring, not popped */
    mb_detach(mb, "test");
    CHECK(attach(120) >= 0);
    CHECK(mb_same_session(mb) == 1);
    push_cmd(120, 2, 0x10, 0, 1);
    for (int i = 0; i < 5; i++) tick();
    CHECK(mb_commands(mb, cmds, 64) == 2);
    CHECK(cmds[0].b[0] == 1 && cmds[1].b[0] == 2);
    CHECK(mb_commands(mb, cmds, 64) == 0);
    fx_free();
}

static void test_new_session_forgets_unpopped(void)
{
    fx_init();
    hdr_session = 0x1234;
    CHECK(attach(120) >= 0);
    push_cmd(120, 1, 0x10, 0, 1);
    for (int i = 0; i < 5; i++) tick();
    mb_detach(mb, "test");
    hdr_session = 0x4321;
    CHECK(attach(120) >= 0);
    for (int i = 0; i < 5; i++) tick();
    CHECK(mb_commands(mb, cmds, 64) == 0);
    fx_free();
}

static void test_new_session_drops_commands(void)
{
    fx_init();
    reattach_with_commands(0x1234, 0x4321);
    CHECK(mb_same_session(mb) == 0);
    for (int i = 0; i < 5; i++) tick();
    CHECK(mb_commands(mb, cmds, 64) == 0);
    CHECK(pg(120)[NBNX_OFF_REPLY_ST] == NBNX_RS_DROPPED && pg(120)[NBNX_OFF_REPLY_SEQ] == 2);
    fx_free();
}

static void test_session_zero_is_new(void)
{
    fx_init();
    reattach_with_commands(0, 0);
    CHECK(mb_same_session(mb) == 0);
    for (int i = 0; i < 5; i++) tick();
    CHECK(mb_commands(mb, cmds, 64) == 0);
    CHECK(pg(120)[NBNX_OFF_REPLY_ST] == NBNX_RS_DROPPED);
    fx_free();
}

static void test_event_key_time(void)
{
    fx_init();
    CHECK(attach(120) >= 0);
    pg(120)[NBNX_OFF_TICK] = 1000 & 0xFF; pg(120)[NBNX_OFF_TICK + 1] = 1000 >> 8;
    push_ev(120, NBNX_EV_ON, 60, 100, (1000 - 7) & 0xFF);
    CHECK(tick() == 1);
    CHECK(ev[0].key_us == now - 7000);
    push_ev(120, NBNX_EV_OFF, 60, 0, (1000 + 3) & 0xFF);   /* a tick ahead of the header's wraps: old */
    CHECK(tick() == 1);
    CHECK(now - ev[0].key_us == 253000);
    fx_free();
}

static void bulk_setup(void)
{
    fx_init();
    hdr_b0 = BP0; hdr_b1 = BP1;
    hdr_session = 7;
    CHECK(attach(120) >= 0);
    bw_n = 0;
}
static uint8_t img[2044];
static void fill(uint8_t base, unsigned n) { for (unsigned i = 0; i < n; i++) img[i] = (uint8_t)(base + i * 7); }

static void test_slot_written_in_chunks(void)
{
    bulk_setup();
    fill(1, 300);
    mb_put_slot(mb, 0, img, 300, 9);
    run(30, 120);
    /* (read seq: no write), odd, 128, 128, 44, ver+len, even */
    CHECK(bw_n == 6);
    CHECK(bw[0].off == 0 && bw[0].n == 1);
    CHECK(bw[1].off == 4 && bw[1].n == 128);
    CHECK(bw[2].off == 132 && bw[2].n == 128);
    CHECK(bw[3].off == 260 && bw[3].n == 44);
    CHECK(bw[4].off == 1 && bw[4].n == 3);
    CHECK(bw[5].off == 0 && bw[5].n == 1);
    uint8_t *s = slot_p(0);
    CHECK(s[NBNX_SLOT_SEQ] == 2 && s[NBNX_SLOT_VER] == 9 && u16(s + NBNX_SLOT_LEN) == 300);
    CHECK(memcmp(s + NBNX_BULK_HDR, img, 300) == 0);
    CHECK(mb_slot_writes(mb) == 1);
    CHECK(bulk_ops_max <= 1);
    fx_free();
}

static void test_slot_seq_odd_while_data(void)
{
    bulk_setup();
    fill(3, 300);
    mb_put_slot(mb, 1, img, 300, 1);
    run(30, 120);
    CHECK(bw_n == 6);
    for (int i = 1; i < bw_n; i++) CHECK(bw[i].seq_before & 1);   /* odd until the last write, which makes it even */
    CHECK(bw[0].seq_before == 0);
    CHECK(!(slot_p(1)[0] & 1));
    fx_free();
}

static void test_slot_put_mid_write_restarts(void)
{
    bulk_setup();
    fill(0x10, 300);
    mb_put_slot(mb, 0, img, 300, 1);
    for (int i = 0; i < 10 && bw_n < 2; i++) tick();   /* odd seq and the first data piece are out */
    CHECK(bw_n == 2);
    uint8_t img2[200];
    memset(img2, 0xBB, sizeof img2);
    mb_put_slot(mb, 0, img2, 200, 2);
    run(30, 120);
    uint8_t *s = slot_p(0);
    CHECK(memcmp(s + NBNX_BULK_HDR, img2, 200) == 0);
    CHECK(u16(s + NBNX_SLOT_LEN) == 200 && s[NBNX_SLOT_VER] == 2 && !(s[0] & 1));
    for (int i = 1; i < bw_n; i++) CHECK(bw[i].seq_before & 1);   /* never even in between */
    CHECK(mb_slot_writes(mb) == 1);
    fx_free();
}

static void test_slot_seq_continues_from_page(void)
{
    fx_init();
    hdr_b0 = BP0; hdr_b1 = BP1; hdr_session = 7;
    slot_p(0)[0] = 6; slot_p(1)[0] = 255; slot_p(2)[0] = 254; slot_p(3)[0] = 7;
    CHECK(attach(120) >= 0);
    bw_n = 0;
    fill(1, 10);
    for (int k = 0; k < 4; k++) mb_put_slot(mb, (uint8_t)k, img, 10, 1);
    run(60, 120);
    CHECK(slot_p(0)[0] == 8 && slot_p(1)[0] == 2 && slot_p(2)[0] == 2 && slot_p(3)[0] == 10);
    for (int i = 0; i < bw_n; i++) {            /* the odd value the first write left: seen by the write after it */
        if (bw[i].slot == 0 && bw[i].off == 4) CHECK(bw[i].seq_before == 7);
        if (bw[i].slot == 1 && bw[i].off == 4) CHECK(bw[i].seq_before == 1);
        if (bw[i].slot == 2 && bw[i].off == 4) CHECK(bw[i].seq_before == 1);
        if (bw[i].slot == 3 && bw[i].off == 4) CHECK(bw[i].seq_before == 9);
    }
    mb_put_slot(mb, 0, img, 10, 1);             /* the next write goes on from what this process wrote */
    run(30, 120);
    CHECK(slot_p(0)[0] == 10);
    fx_free();
}

static void test_reattach_rewrites_slots(void)
{
    bulk_setup();
    fill(5, 100);
    mb_put_slot(mb, 0, img, 100, 3);
    mb_put_slot(mb, 5, img, 100, 3);
    run(60, 120);
    CHECK(mb_slot_writes(mb) == 2 && slot_p(0)[0] == 2 && slot_p(5)[0] == 2);
    mb_detach(mb, "test");
    memset(slot_p(0) + NBNX_BULK_HDR, 0, 100); memset(slot_p(5) + NBNX_BULK_HDR, 0, 100);
    CHECK(attach(120) >= 0);
    CHECK(mb_slot_writes(mb) == 0 && mb_same_session(mb) == 1);
    run(60, 120);
    CHECK(mb_slot_writes(mb) == 2);
    CHECK(slot_p(0)[0] == 4 && slot_p(5)[0] == 4);
    CHECK(memcmp(slot_p(0) + NBNX_BULK_HDR, img, 100) == 0 && memcmp(slot_p(5) + NBNX_BULK_HDR, img, 100) == 0);
    fx_free();
}

static void test_no_bulk_page_no_write(void)
{
    fx_init();
    hdr_b0 = BP0; hdr_b1 = 0xFF; hdr_session = 7;
    CHECK(attach(120) >= 0);
    bw_n = 0;
    fill(1, 20);
    mb_put_slot(mb, 4, img, 20, 1);
    mb_put_slot(mb, 7, img, 20, 1);
    mb_put_slot(mb, 3, img, 20, 1);
    run(100, 120);
    CHECK(mb_slot_writes(mb) == 1);
    CHECK(slot_p(3)[0] == 2 && memcmp(slot_p(3) + NBNX_BULK_HDR, img, 20) == 0);
    CHECK(bw_n > 0);
    for (int i = 0; i < bw_n; i++) CHECK(bw[i].slot == 3);
    fx_free();
}

static void test_slots_in_order(void)
{
    bulk_setup();
    fill(1, 20);
    mb_put_slot(mb, 5, img, 20, 1);
    mb_put_slot(mb, 2, img, 20, 1);
    run(60, 120);
    CHECK(mb_slot_writes(mb) == 2);
    CHECK(bw[0].slot == 2 && bw[bw_n - 1].slot == 5);
    int swap = 0;
    for (int i = 1; i < bw_n; i++) if (bw[i].slot < bw[i - 1].slot) swap = 1;
    CHECK(!swap);
    CHECK(bulk_ops_max <= 1);
    fx_free();
}

/* ---- v4: the file area ---- */

static void test_v3_refused(void)
{
    fx_init();
    header(120, 1);
    pg(120)[NBNX_OFF_VERSION] = 3;
    nr[0x7F] = 120;
    run(1000, 120);
    CHECK(mb_state(mb) == MB_IDLE);
    CHECK(strcmp(mb_reason(mb), "version") == 0);
    fx_free();
}

static uint8_t fimg[NBNX_FILE_MAX];
static void ffill(unsigned n, uint8_t base) { for (unsigned i = 0; i < n; i++) fimg[i] = (uint8_t)(base + i * 13 + (i >> 8)); }
static uint8_t *fbyte(unsigned i) { return pg(i >> 13 == 0 ? FP0 : i >> 13 == 1 ? FP1 : FP2) + (i & 8191); }
static uint32_t crc_of(const uint8_t *p, unsigned n) { return crc32_final(crc32_update(CRC32_INIT, p, (uint16_t)n)); }
static unsigned u32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (unsigned)p[3] << 24; }

static void file_setup(void)
{
    fx_init();
    hdr_b0 = BP0; hdr_b1 = BP1; hdr_session = 7;
    hdr_f[0] = FP0; hdr_f[1] = FP1; hdr_f[2] = FP2;
    CHECK(attach(120) >= 0);
    bw_n = 0; fw_n = 0; fr_n = 0;
}

/* The Next's side of a write: image, fields, then F_SEQ even. */
static void next_write(unsigned n, uint8_t kind, uint8_t who, uint8_t seq)
{
    uint8_t *p = pg(120);
    p[NBNX_OFF_F_SEQ] = (uint8_t)(seq - 1);
    for (unsigned i = 0; i < n; i++) *fbyte(i) = fimg[i];
    p[NBNX_OFF_F_WHO] = who; p[NBNX_OFF_F_KIND] = kind;
    p[NBNX_OFF_F_LEN] = (uint8_t)n; p[NBNX_OFF_F_LEN + 1] = (uint8_t)(n >> 8);
    uint32_t c = crc_of(fimg, n);
    for (int i = 0; i < 4; i++) p[NBNX_OFF_F_CRC + i] = (uint8_t)(c >> (8 * i));
    p[NBNX_OFF_F_SEQ] = seq;
}

static void test_file_put_in_pieces(void)
{
    file_setup();
    ffill(1000, 5);
    CHECK(mb_file_put(mb, fimg, 1000, 2) == 1);
    CHECK(!mb_file_put_done(mb));
    run(40, 120);
    int data = 0, last = -1;
    for (int i = 0; i < fw_n; i++) if (fw[i].kind == 2) { data++; CHECK(fw[i].n <= NBNX_FILE_CHUNK); last = i; }
    CHECK(data == 8);
    /* odd F_SEQ, 8 data pieces, the fields, F_SEQ even last */
    CHECK(fw[0].kind == 0 && fw[1].kind == 2);
    CHECK(fw[fw_n - 2].kind == 1 && fw[fw_n - 1].kind == 0 && last == fw_n - 3);
    uint8_t *p = pg(120);
    CHECK(p[NBNX_OFF_F_WHO] == NBNX_FW_PI && p[NBNX_OFF_F_KIND] == 2 && u16(p + NBNX_OFF_F_LEN) == 1000);
    CHECK(u32(p + NBNX_OFF_F_CRC) == crc_of(fimg, 1000));
    CHECK(!(p[NBNX_OFF_F_SEQ] & 1) && p[NBNX_OFF_F_SEQ] != 0);
    CHECK(memcmp(fbyte(0), fimg, 1000) == 0);
    CHECK(mb_file_put_done(mb) == 1);
    fx_free();
}

static void test_file_put_seq_odd_while_data(void)
{
    file_setup();
    pg(120)[NBNX_OFF_F_SEQ] = 8;
    ffill(1000, 9);
    mb_file_put(mb, fimg, 1000, 1);
    run(40, 120);
    CHECK(fw_n == 11);
    CHECK(fw[0].kind == 0 && fw[0].seq_before == 8);
    for (int i = 1; i < fw_n; i++) CHECK(fw[i].seq_before & 1);   /* odd until the last write, which makes it even */
    CHECK(pg(120)[NBNX_OFF_F_SEQ] == 10);
    fx_free();
}

static void test_file_put_across_pages(void)
{
    file_setup();
    ffill(20000, 3);
    mb_file_put(mb, fimg, 20000, 1);
    run(400, 120);
    CHECK(mb_file_put_done(mb) == 1);
    CHECK(memcmp(pg(FP0), fimg, 8192) == 0);
    CHECK(memcmp(pg(FP1), fimg + 8192, 8192) == 0);
    CHECK(memcmp(pg(FP2), fimg + 16384, 20000 - 16384) == 0);
    CHECK(pg(FP2)[20000 - 16384] == 0);
    CHECK(u16(pg(120) + NBNX_OFF_F_LEN) == 20000);
    for (int i = 0; i < fw_n; i++)               /* no piece straddles a page */
        if (fw[i].kind == 2) CHECK(fw[i].off / 8192 == (fw[i].off + fw[i].n - 1) / 8192);
    fx_free();
}

static void test_file_put_continues_from_next_write(void)
{
    file_setup();
    pg(120)[NBNX_OFF_F_SEQ] = 4;
    ffill(100, 1);
    mb_file_put(mb, fimg, 100, 1);
    run(30, 120);
    CHECK(mb_file_put_done(mb) == 1 && pg(120)[NBNX_OFF_F_SEQ] == 6);
    ffill(200, 2);
    next_write(200, 1, NBNX_FW_NEXT, 10);        /* the Next writes: F_SEQ 9 then 10 */
    fw_n = 0;
    mb_file_put(mb, fimg, 100, 1);
    run(30, 120);
    CHECK(mb_file_put_done(mb) == 1);
    CHECK(fw[0].kind == 0 && fw[0].seq_before == 10);                 /* read from the page, not the old 6 */
    CHECK(pg(120)[NBNX_OFF_F_SEQ] == 12);                              /* 11 odd, 12 even: never back, never 10 */
    for (int i = 1; i < fw_n; i++) CHECK(fw[i].seq_before == 11);
    fx_free();
}

static void test_file_put_seq_wraps_skipping_zero(void)
{
    file_setup();
    pg(120)[NBNX_OFF_F_SEQ] = 254;
    ffill(10, 1);
    mb_file_put(mb, fimg, 10, 1);
    run(20, 120);
    CHECK(mb_file_put_done(mb) == 1 && pg(120)[NBNX_OFF_F_SEQ] == 2);
    fx_free();
}

static void test_file_put_no_page_none(void)
{
    file_setup();
    mb_detach(mb, "test");
    hdr_f[1] = 0xFF;                             /* FILE1 none: a 10,000-byte put cannot land */
    CHECK(attach(120) >= 0);
    fw_n = 0;
    ffill(10000, 1);
    CHECK(mb_file_put(mb, fimg, 10000, 1) == 0); /* dropped, and it says so */
    run(100, 120);
    CHECK(!mb_file_put_done(mb) && fw_n == 0);
    CHECK(mb_file_put(mb, fimg, 100, 1) == 1);   /* one page is enough */
    run(40, 120);
    CHECK(mb_file_put_done(mb) == 1);
    fx_free();
}

static void test_file_take_ok(void)
{
    file_setup();
    ffill(5000, 0x40);
    next_write(5000, 1, NBNX_FW_NEXT, 6);
    const uint8_t *img = NULL; uint16_t len = 0; uint8_t kind = 0;
    CHECK(mb_file_taken(mb, &img, &len, &kind) == 0);
    mb_file_take(mb);
    int r = 0;
    for (int i = 0; i < 100 && !(r = mb_file_taken(mb, &img, &len, &kind)); i++) run(1, 120);
    CHECK(r == 1 && len == 5000 && kind == 1 && memcmp(img, fimg, 5000) == 0);
    CHECK(bulk_ops_max <= 1);
    fx_free();
}

static int take_result(void)
{
    const uint8_t *img; uint16_t len; uint8_t kind;
    int r = 0;
    for (int i = 0; i < 100 && !(r = mb_file_taken(mb, &img, &len, &kind)); i++) run(1, 120);
    return r;
}

static void test_file_take_bad_crc(void)
{
    file_setup();
    ffill(3000, 0x41);
    next_write(3000, 1, NBNX_FW_NEXT, 4);
    pg(120)[NBNX_OFF_F_CRC] ^= 1;
    mb_file_take(mb);
    CHECK(take_result() == -1);
    fx_free();
}

static void test_file_take_not_next(void)
{
    file_setup();
    ffill(3000, 0x42);
    next_write(3000, 1, NBNX_FW_PI, 4);
    mb_file_take(mb);
    CHECK(take_result() == -1);
    next_write(3000, 1, NBNX_FW_NEXT, 5);
    pg(120)[NBNX_OFF_F_SEQ] = 5 | 1;             /* odd: mid-write */
    mb_file_take(mb);
    CHECK(take_result() == -1);
    fx_free();
}

static void test_file_take_seq_moved(void)
{
    file_setup();
    ffill(3000, 0x43);
    next_write(3000, 1, NBNX_FW_NEXT, 4);
    hk_move_at = 5;                              /* the fake Next moves F_SEQ during the fifth data read */
    mb_file_take(mb);
    CHECK(take_result() == -1);
    fx_free();
}

static void test_file_take_too_long(void)
{
    file_setup();
    ffill(100, 0x44);
    next_write(100, 1, NBNX_FW_NEXT, 4);
    pg(120)[NBNX_OFF_F_LEN] = (uint8_t)((NBNX_FILE_MAX + 1) & 0xFF);
    pg(120)[NBNX_OFF_F_LEN + 1] = (uint8_t)((NBNX_FILE_MAX + 1) >> 8);
    mb_file_take(mb);
    CHECK(take_result() == -1);
    fx_free();
}

static void test_file_take_page_none(void)
{
    file_setup();
    mb_detach(mb, "test");
    hdr_f[0] = 0xFF;
    CHECK(attach(120) >= 0);
    ffill(100, 0x45);
    next_write(100, 1, NBNX_FW_NEXT, 4);
    mb_file_take(mb);
    CHECK(take_result() == -1);
    fx_free();
}

static void test_slots_before_file(void)
{
    file_setup();
    fill(1, 600);
    ffill(1000, 1);
    mb_file_put(mb, fimg, 1000, 1);
    mb_put_slot(mb, 0, img, 600, 1);
    int slot_done_at = -1, file_started_at = -1;
    for (int t = 0; t < 60; t++) {
        int before_f = fw_n;
        run(1, 120);
        if (fw_n > before_f && file_started_at < 0) file_started_at = t;
        if (slot_done_at < 0 && mb_slot_writes(mb) == 1) slot_done_at = t;
    }
    CHECK(mb_slot_writes(mb) == 1 && mb_file_put_done(mb) == 1);
    CHECK(slot_done_at >= 0 && file_started_at > slot_done_at);
    CHECK(bulk_ops_max <= 1);
    CHECK(memcmp(slot_p(0) + NBNX_BULK_HDR, img, 600) == 0 && memcmp(fbyte(0), fimg, 1000) == 0);
    fx_free();
}

static void test_fbusy_keeps_attached(void)
{
    fx_init();
    CHECK(attach(120) >= 0);
    CHECK(run(200, 120) < 0);
    pg(120)[NBNX_OFF_FLAGS] = NBNX_FLAG_FBUSY;
    CHECK(run(2500, -1) < 0);
    CHECK(mb_state(mb) == MB_ATTACHED);
    long t = run(1000, -1);
    CHECK(t >= 1 && t <= 700);
    CHECK(strcmp(mb_reason(mb), "heartbeat") == 0);
    fx_free();
}

/* FBUSY set, APP_HB still for 2 s, then FBUSY cleared with APP_HB still (the app has not reached its next frame): the
 * clear restarts the heartbeat clock, so it is still attached 400 ms later and detached once 500 ms pass with no move. */
static void test_fbusy_cleared_restarts_hb_clock(void)
{
    fx_init();
    CHECK(attach(120) >= 0);
    pg(120)[NBNX_OFF_FLAGS] = NBNX_FLAG_FBUSY;
    CHECK(run(2000, -1) < 0);
    pg(120)[NBNX_OFF_FLAGS] = 0;
    CHECK(run(400, -1) < 0);
    CHECK(mb_state(mb) == MB_ATTACHED);
    long t = run(1000, -1);
    CHECK(t >= 100 && t <= 300);                 /* 500-700 ms after the clear (the clear is seen at a check) */
    CHECK(strcmp(mb_reason(mb), "heartbeat") == 0);
    fx_free();
}

static void test_no_fbusy_detaches_at_500ms(void)
{
    fx_init();
    CHECK(attach(120) >= 0);
    long t = run(2000, -1);
    CHECK(t >= 500 && t <= 700);
    CHECK(strcmp(mb_reason(mb), "heartbeat") == 0);
    fx_free();
}

static void test_detach_drops_file_job(void)
{
    file_setup();
    ffill(5000, 7);
    CHECK(mb_file_put(mb, fimg, 5000, 1) == 1);
    run(5, 120);
    mb_detach(mb, "test");
    CHECK(mb_file_put_done(mb) == 0);
    CHECK(mb_file_put(mb, fimg, 5000, 1) == 0);  /* idle: dropped */
    CHECK(attach(120) >= 0);
    int n = fw_n;
    run(100, 120);
    CHECK(fw_n == n && mb_file_put_done(mb) == 0);
    ffill(5000, 8);
    next_write(5000, 1, NBNX_FW_NEXT, 4);
    mb_file_take(mb);
    run(5, 120);
    mb_detach(mb, "test");
    const uint8_t *im; uint16_t len; uint8_t kind;
    CHECK(mb_file_taken(mb, &im, &len, &kind) == -1);
    fx_free();
}

/* ---- NBNX v5 ---- */

static void test_old_magic_never_attached(void)
{
    int v;
    for (v = 4; v <= 5; v++) {            /* the retired magic (S, L, N, X): no attach, whatever the version */
        fx_init();
        header(120, 1);
        pg(120)[0] = 'S'; pg(120)[1] = 'L'; pg(120)[2] = 'N'; pg(120)[3] = 'X';
        pg(120)[NBNX_OFF_VERSION] = (uint8_t)v;
        nr[0x7F] = 120;
        run(1000, 120);
        CHECK(mb_state(mb) == MB_IDLE);
        fx_free();
    }
}

static void test_version_4_refused(void)
{
    fx_init();
    header(120, 1);
    pg(120)[NBNX_OFF_VERSION] = 4;
    nr[0x7F] = 120;
    run(1000, 120);
    CHECK(mb_state(mb) == MB_IDLE);
    CHECK(strcmp(mb_reason(mb), "version") == 0);
    CHECK(NBNX_VERSION == 5);
    fx_free();
}

int main(void)
{
    RUN(test_old_magic_never_attached);
    RUN(test_version_4_refused);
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
    RUN(test_v1_refused);
    RUN(test_foreign_fwid_refused);
    RUN(test_generic_fwid_accepted);
    RUN(test_commands_in_order);
    RUN(test_commands_wrap_and_max);
    RUN(test_torn_command_counted_not_applied);
    RUN(test_head_reread_mismatch_skips_tick);
    RUN(test_bad_event_skipped);
    RUN(test_key_events_pass);
    RUN(test_attach_drops_old_commands);
    RUN(test_reply_written);
    RUN(test_state_seqlock);
    RUN(test_state_rate_and_diff);
    RUN(test_state_rewritten_after_reattach);
    RUN(test_busy_link_keeps_everything);
    RUN(test_v2_refused);
    RUN(test_same_session_keeps_commands);
    RUN(test_same_session_keeps_unpopped);
    RUN(test_new_session_forgets_unpopped);
    RUN(test_new_session_drops_commands);
    RUN(test_session_zero_is_new);
    RUN(test_event_key_time);
    RUN(test_slot_written_in_chunks);
    RUN(test_slot_seq_odd_while_data);
    RUN(test_slot_put_mid_write_restarts);
    RUN(test_slot_seq_continues_from_page);
    RUN(test_reattach_rewrites_slots);
    RUN(test_no_bulk_page_no_write);
    RUN(test_slots_in_order);
    RUN(test_v3_refused);
    RUN(test_file_put_in_pieces);
    RUN(test_file_put_seq_odd_while_data);
    RUN(test_file_put_across_pages);
    RUN(test_file_put_continues_from_next_write);
    RUN(test_file_put_seq_wraps_skipping_zero);
    RUN(test_file_put_no_page_none);
    RUN(test_file_take_ok);
    RUN(test_file_take_bad_crc);
    RUN(test_file_take_not_next);
    RUN(test_file_take_seq_moved);
    RUN(test_file_take_too_long);
    RUN(test_file_take_page_none);
    RUN(test_slots_before_file);
    RUN(test_fbusy_keeps_attached);
    RUN(test_fbusy_cleared_restarts_hb_clock);
    RUN(test_no_fbusy_detaches_at_500ms);
    RUN(test_detach_drops_file_job);
    T_DONE();
}
