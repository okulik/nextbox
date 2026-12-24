/* SPDX-License-Identifier: MIT */
/* nextboxd: synth daemon for the Pi inside the Next.
 * Default (attach mode, Task 12): idle until a Next app publishes an NBNX mailbox (spec 5.2), then take the
 * player lock, open ALSA and play the app's note events and commands; on detach silence, release, go back to idle.
 * --demo (Task 11): the engine's fixed heavy load on ALSA, for the soak.
 * The sound comes from an engine (engine.h), --engine NAME, default nb_engines[0]; the arguments the daemon does
 * not know go to the engine (nbopts.c), e.g. the SLOOP engine's --preset ENGINE:N.
 * ALSA defaults: --period 64 --periods 4 (spike 1c: 3 x 128 missed the 15 ms latency gate; 4 x 64 passed a
 * 30-minute demo soak, where 3 x 64 crept up to 88 % of the period). Both modes.
 * Built with -DNB_NO_MAIN (tests/test_attach.c) there is no main, no --demo and no link creation: the test calls
 * nb_run_attach with its own link, nb_stop and nb_stats. */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include "../../proto/piusb.h"
#include "audio.h"
#include "cmdq.h"
#include "engine.h"
#include "evq.h"
#include "gov.h"
#include "link.h"
#include "mailbox.h"
#include "nbopts.h"
#include "onelock.h"
#include "pidbg.h"
#include "stats.h"
#include "stlock.h"

#define PLAYER_LOCK "/run/nextpi-player.lock"
#define SPI_DEV     "/dev/spidev0.0"

static volatile sig_atomic_t g_stop;
static void on_signal(int s) { (void)s; g_stop = 1; }

static uint64_t now_ns(void)
{
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ULL + (uint64_t)t.tv_nsec;
}

/* CPU governor: while playing on a real device, run `performance` (the Pi may reach 1000 MHz, see
 * /boot/usercfg.txt arm_freq) so ondemand never ramps late in the middle of a period. The previous governor is
 * saved and restored from atexit, so every exit path (end of main, error returns, SIGINT/SIGTERM which only set
 * g_stop) puts it back. A failure to read or write it is only a warning: it is an optimisation, not a need. */
#define GOV_PATH "/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor"
static char g_gov_prev[32];
static int g_gov_atexit;

static int gov_write(const char *v)
{
    FILE *f = fopen(GOV_PATH, "w");
    if (!f) return -1;
    int ok = fputs(v, f) >= 0;
    return (fclose(f) == 0 && ok) ? 0 : -1;
}
static void gov_restore(void)
{
    if (!g_gov_prev[0]) return;
    if (gov_write(g_gov_prev) == 0) fprintf(stderr, "cpu: governor restored to %s\n", g_gov_prev);
    else fprintf(stderr, "cpu: WARNING: could not restore governor %s\n", g_gov_prev);
    g_gov_prev[0] = 0;
}
static void gov_performance(void)
{
#ifdef __APPLE__
    static int said;
    if (!said) { said = 1; fprintf(stderr, "cpu: macOS: governor left alone\n"); }
    return;
#endif
    FILE *f = fopen(GOV_PATH, "r");
    if (!f || !fgets(g_gov_prev, sizeof g_gov_prev, f)) {
        fprintf(stderr, "cpu: WARNING: cannot read governor, leaving it alone\n");
        g_gov_prev[0] = 0; if (f) fclose(f); return;
    }
    fclose(f);
    g_gov_prev[strcspn(g_gov_prev, "\r\n")] = 0;
    const char *target = gov_restore_target(g_gov_prev);
    if (target != g_gov_prev) {
        fprintf(stderr, "cpu: governor already %s (left by a " NB_DAEMON " that did not exit cleanly?); will restore %s\n",
                g_gov_prev, target);
        snprintf(g_gov_prev, sizeof g_gov_prev, "%s", target);
    }
    if (gov_write("performance") != 0) {
        fprintf(stderr, "cpu: WARNING: cannot set governor performance (%s), continuing\n", strerror(errno));
        g_gov_prev[0] = 0; return;
    }
    fprintf(stderr, "cpu: governor %s -> performance\n", g_gov_prev);
    if (!g_gov_atexit) { atexit(gov_restore); g_gov_atexit = 1; }
}

static int take_player_lock(int quiet)
{
#ifdef __APPLE__
    static int said;                   /* the Mac has no /run and no other player: a descriptor to close later */
    if (!said) { said = 1; fprintf(stderr, "lock: macOS: no player lock\n"); }
    (void)quiet;
    return open("/dev/null", O_RDONLY | O_CLOEXEC);
#endif
    int fd = open(PLAYER_LOCK, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (fd < 0) { if (!quiet) fprintf(stderr, NB_DAEMON ": cannot open %s: %s\n", PLAYER_LOCK, strerror(errno)); return -1; }
    if (flock(fd, LOCK_EX | LOCK_NB) < 0) {
        if (!quiet) fprintf(stderr, NB_DAEMON ": another player is using the audio (%s is locked)\n", PLAYER_LOCK);
        close(fd); return -1;
    }
    return fd;
}

static int go_realtime(void)     /* 0 ok, -1 failed (each failure is reported) */
{
#ifdef __APPLE__
    fprintf(stderr, "rt: macOS: normal priority\n");
    return 0;
#endif
    int bad = 0;
    if (mlockall(MCL_CURRENT | MCL_FUTURE) < 0) { fprintf(stderr, "rt: mlockall failed: %s\n", strerror(errno)); bad = 1; }
    struct sched_param sp = { .sched_priority = 80 };
    int e = pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp);
    if (e) { fprintf(stderr, "rt: SCHED_FIFO 80 failed: %s\n", strerror(e)); bad = 1; }
    if (!bad) fprintf(stderr, "rt: SCHED_FIFO 80 ok, mlockall ok\n");
    return bad ? -1 : 0;
}

static stats_t g_st;
static const engine_t *g_eng;              /* the selected engine; set by main before anything runs */

static uint32_t clamp32(uint64_t v) { return v > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)v; }

/* One ALSA period, shared by --demo and attach mode: before each engine block call before(ctx, f, p0_ns)
 * (p0_ns: when the period started), render it and time it; then the period gate (see stats.h; `skip` periods
 * after start-up and after an xrun are not counted) and audio_write, counting a recovered xrun. Returns 0, or
 * audio_write's error (<0). */
typedef void (*block_fn)(void *ctx, unsigned f, uint64_t p0_ns);
static int play_period(audio_t *au, int16_t *buf, unsigned period, unsigned periods, unsigned *skip,
                       block_fn before, void *ctx)
{
    uint64_t p0 = now_ns();
    for (unsigned f = 0; f < period; f += g_eng->block_frames) {
        before(ctx, f, p0);
        uint64_t t0 = now_ns();
        g_eng->render(buf + (size_t)f * 2);
        stats_block(&g_st, clamp32(now_ns() - t0));
    }
    uint64_t pd = now_ns() - p0;   /* events + render of the whole period; gate: see stats.h */
    if (*skip) (*skip)--;
    else stats_period(&g_st, clamp32(pd));
    int r = audio_write(au, buf, period);
    if (r > 0) { g_st.xruns++; *skip = periods; return 0; }
    return r < 0 ? r : 0;
}

#ifndef NB_NO_MAIN
static void demo_block(void *ctx, unsigned f, uint64_t p0_ns) { (void)ctx; (void)f; (void)p0_ns; g_eng->demo_tick(); }

/* --demo: the engine's demo load (SLOOP's: the spike 1b load, Task 11), unchanged. */
static int run_demo(const nb_opts_t *o)
{
    const engine_t *eng = o->eng;
    int null_dev = !strcmp(o->dev, "null");
    int lock = -1;
    if (!null_dev && (lock = take_player_lock(0)) < 0) return 3;

    stats_t *st = &g_st;
    if (stats_serve(o->sock, st) < 0) { fprintf(stderr, NB_DAEMON ": stats socket %s: %s\n", o->sock, strerror(errno)); return 1; }
    signal(SIGINT, on_signal); signal(SIGTERM, on_signal);

    audio_t *au = audio_open(o->dev, eng->rate, o->period, o->periods);
    if (!au) return 1;
    if (eng->init() != 0) return 1;
    if (eng->demo_init(st) < 0) return 1;
    /* after stats_serve, so the stats thread does not inherit SCHED_FIFO. Fatal on the Pi: a soak at normal
     * priority would prove nothing. The null device (Mac, tests) may run without it. */
    if (go_realtime() < 0 && !null_dev) return 1;
    if (!null_dev) gov_performance();

    unsigned period = o->period, periods = o->periods;
    int16_t *buf = malloc((size_t)period * 2 * sizeof(int16_t));
    if (!buf) return 1;
    uint64_t end = o->seconds ? now_ns() + (uint64_t)o->seconds * 1000000000ULL : 0;
    int rc = 0;
    unsigned skip = periods;   /* periods whose timing is not counted: start-up and xrun recovery */
    fprintf(stderr, NB_DAEMON " %s: demo on %s, %u x %u frames\n", NEXTBOXD_VERSION, o->dev, periods, period);
    while (!g_stop && (!end || now_ns() < end)) {
        int r = play_period(au, buf, period, periods, &skip, demo_block, NULL);
        if (r < 0) {
            if (g_stop) break;
            fprintf(stderr, NB_DAEMON ": audio write failed: %d\n", r);
            rc = 1;
            break;
        }
    }
    eng->panic();
    audio_close(au);
    unlink(o->sock);
    if (lock >= 0) close(lock);
    free(buf);
    return rc;
}
#endif

/* ---- attach mode ----
 * Threads: the main thread (SCHED_FIFO 80) owns the engine, ALSA, the player lock and the governor; the mailbox
 * thread (SCHED_FIFO 70) owns the link and the mailbox, and hands events over in g_q and commands in g_cq, each
 * tagged with the attach number g_gen, so those read before the main thread has the audio open are kept but none
 * from an earlier attach is applied. The main thread applies the commands at the start of each period (PING is
 * answered here, the rest by the engine's command hook), leaves the latest answer in g_reply (seq << 8 | status |
 * 1 << 16, taken and cleared by the mailbox thread, which passes it to mb_reply) and then publishes the engine's
 * state in the seqlock g_stl (read by the mailbox thread into mb_put_state) and the bulk images in the per-slot
 * seqlocks g_slot (each one the engine reports dirty, and all of them once after each attach; the mailbox thread
 * hands a slot to mb_put_slot only when its snapshot is newer than the last it handed over, never every tick, since
 * the mailbox writes the lowest slot with work first and a put restarts that slot). At most NB_CMDS_PER_PERIOD
 * commands are applied per period, the rest wait in g_cq in order.
 * Commands have their own epoch, g_cgen: it moves on when an attach starts a new session (mb_same_session is 0)
 * and not on a same-session attach, so a command the Pi took from the app's ring before a stall is applied once
 * after the app comes back, and one from an earlier session is dropped unanswered. The mailbox thread reads
 * commands only while attached, and g_cq is not emptied between attaches (the audio thread drops the stale ones).
 * g_attached (written by the mailbox thread) tells the main thread to start or stop playing; g_refuse (written by the main thread) asks the mailbox
 * thread to drop an attach it cannot serve (player lock busy, or audio failing: then for AUDIO_BACKOFF_NS). The
 * mailbox re-attaches once APP_HB moves, and the refusal is logged once per streak. stats_t fields each have one writer: the main thread (blocks,
 * xruns, events, render/period, key_to_dac_us_max, attached, page), the mailbox thread (ev_dropped, poll_us_max, spi_us_max,
 * link_errors, bad, cmds, state_writes).
 * Files (the engine's file_poll and file_taken): one NBNX_FILE_MAX hand-off buffer each way and two flags, g_fsend and
 * g_ftake, each set by the audio thread (a send or a take asked) and cleared by the mailbox thread (it has ended), as
 * the slots go from one thread to the other without either waiting. A send: file_poll fills g_fsend_buf, the audio
 * thread writes g_fsend_len, g_fsend_kind and the attach number g_fsend_gen, then sets g_fsend; the mailbox thread
 * hands the buffer to mb_file_put (which copies it) and clears g_fsend once mb_file_put_done says the image landed.
 * A take: the audio thread writes g_ftake_gen and sets g_ftake; the mailbox thread calls mb_file_take, and when
 * mb_file_taken gives 1 or -1 it copies the image into g_ftake_buf, writes g_ftake_len, g_ftake_kind and g_ftake_ok,
 * and clears g_ftake. The audio thread, seeing g_ftake clear for the take it asked (g_ftake_out), calls file_taken.
 * The plain fields are written only by the side that is about to set (audio) or clear (mailbox) the flag, before
 * it does, and read by the other side only after it sees that. file_poll is called only while both flags are clear
 * and no take result is waiting. A send or take ends unfinished (a take with ok 0) when the mailbox is idle as it is
 * picked up, when it belongs to an earlier attach, or at a detach; the mailbox thread ends it before it clears
 * g_attached, so the audio thread hands the failed take to the engine before the detached hook (after it when the
 * audio thread itself had the attach refused, in refuse_attach). A put the mailbox drops (mb_file_put 0: a file page
 * the image needs is none) ends the send at once, so file_poll is called again on the next period. */
#define AUDIO_BACKOFF_NS 5000000000ULL
static evq_t g_q;
static cmdq_t g_cq;
static stlock_t g_stl;
static slotlock_t g_slot[NBNX_BULK_SLOTS];
static atomic_int g_attached, g_refuse, g_page, g_dev;
static atomic_uint g_gen, g_cgen, g_reply;
#define NB_CMDS_PER_PERIOD 16                  /* commands applied per period; the rest wait for the next one */
#define K2S_KNOWN_US 200000u                   /* a key older than this when read: its time is unknown */
#define REPLY_SET (1u << 16)                   /* g_reply holds an answer (0 = none) */
static uint8_t g_fsend_buf[NBNX_FILE_MAX], g_ftake_buf[NBNX_FILE_MAX];
static uint16_t g_fsend_len, g_ftake_len;
static uint8_t g_fsend_kind, g_ftake_kind;
static unsigned g_fsend_gen, g_ftake_gen;
static int g_ftake_ok;
static atomic_int g_fsend, g_ftake;            /* set by the audio thread, cleared by the mailbox thread */
static int g_ftake_out;                        /* audio thread only: a take asked, file_taken not called yet */

static uint64_t now_us(void) { return now_ns() / 1000u; }

static void log_ts(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void log_ts(const char *fmt, ...)
{
    struct timespec t; clock_gettime(CLOCK_REALTIME, &t);
    char msg[160];
    va_list ap; va_start(ap, fmt); vsnprintf(msg, sizeof msg, fmt, ap); va_end(ap);
    fprintf(stderr, NB_DAEMON ": [%lld.%03ld] %s\n", (long long)t.tv_sec, t.tv_nsec / 1000000L, msg);
}

typedef struct { mailbox_t *mb; link_t *link; int need_rt; } mbt_args_t;

/* The mailbox thread's side of the file hand-off: put and take say whether the mailbox has been handed the send or
 * the take that g_fsend or g_ftake asks for. */
typedef struct { int put, take; } fhand_t;

static void ftake_end(fhand_t *f, const uint8_t *img, uint16_t len, uint8_t kind, int ok)
{
    if (ok) memcpy(g_ftake_buf, img, len);
    g_ftake_len = ok ? len : 0; g_ftake_kind = kind; g_ftake_ok = ok;
    f->take = 0;
    atomic_store(&g_ftake, 0);
}

/* At a detach, before g_attached is cleared: a send or a take asked ends now (the mailbox has dropped its own). */
static void file_detached(fhand_t *f)
{
    if (atomic_load(&g_fsend)) { f->put = 0; atomic_store(&g_fsend, 0); }
    if (atomic_load(&g_ftake)) ftake_end(f, NULL, 0, 0, 0);
}

/* Each tick, after mb_tick: start what the audio thread asked (gen: this thread's attach number), end what is done. */
static void file_handoff(mailbox_t *mb, fhand_t *f, unsigned gen)
{
    int live = mb_state(mb) == MB_ATTACHED;
    if (atomic_load(&g_fsend)) {
        if (f->put) {
            if (mb_file_put_done(mb)) { f->put = 0; atomic_store(&g_fsend, 0); }
        } else if (!live || g_fsend_gen != gen) {
            atomic_store(&g_fsend, 0);               /* asked of an attach that has ended */
        } else if (mb_file_put(mb, g_fsend_buf, g_fsend_len, g_fsend_kind)) {
            f->put = 1;
        } else {
            atomic_store(&g_fsend, 0);               /* dropped (a file page it needs is none): the send ends */
        }
    }
    if (atomic_load(&g_ftake)) {
        if (!f->take) {
            if (!live || g_ftake_gen != gen) { ftake_end(f, NULL, 0, 0, 0); return; }
            mb_file_take(mb);                        /* also resets what mb_file_taken gives */
            f->take = 1;
        }
        const uint8_t *img = NULL; uint16_t len = 0; uint8_t kind = 0;
        int r = mb_file_taken(mb, &img, &len, &kind);
        if (r) ftake_end(f, img, len, kind, r > 0);
    }
}

static void *mailbox_thread(void *arg)
{
    mbt_args_t *a = arg;
#ifndef __APPLE__                      /* on the Mac go_realtime said it: normal priority */
    struct sched_param sp = { .sched_priority = 70 };
    int e = pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp);
    if (e) fprintf(stderr, "rt: mailbox thread SCHED_FIFO 70 failed: %s%s\n", strerror(e), a->need_rt ? "" : " (ignored)");
    else fprintf(stderr, "rt: mailbox thread SCHED_FIFO 70 ok\n");
#endif
    mb_event_t ev[64];
    static uint8_t sbuf[STLOCK_MAX];
    uint16_t slen; uint8_t sver;
    static uint8_t slbuf[SLOTLOCK_MAX];
    uint32_t z80_dropped = 0, gen = 0, cgen = 0, sseq = 0, slseq[NBNX_BULK_SLOTS] = {0};
    int handed[NBNX_BULK_SLOTS] = {0};
    fhand_t fh = {0, 0};
    struct timespec next; clock_gettime(CLOCK_MONOTONIC, &next);
    while (!g_stop) {
        mb_state_t before = mb_state(a->mb);
        if (atomic_exchange(&g_refuse, 0) && before == MB_ATTACHED) {
            mb_detach(a->mb, "refused");
            file_detached(&fh);
            atomic_store(&g_attached, 0);
            before = MB_IDLE;
        }
        uint64_t t0 = now_us();            /* the ring is read at the start of the tick: key_to_dac starts here */
        int n = mb_tick(a->mb, t0, ev, (int)(sizeof ev / sizeof ev[0]));
        uint64_t t1 = now_us();
        if (t1 - t0 > g_st.poll_us_max) g_st.poll_us_max = (uint32_t)(t1 - t0);
        if (a->link->xfer_us_max > g_st.spi_us_max) g_st.spi_us_max = a->link->xfer_us_max;
        for (int i = 0; i < n; i++) {
            evq_item_t it = { ev[i], t0, gen };
            if (!evq_push(&g_q, &it)) g_st.ev_dropped++;
        }
        int first_err, last_err;
        uint32_t errs = mb_link_errors(a->mb, &first_err, &last_err);
        if (errs != g_st.link_errors) {
            if (!g_st.link_errors)
                log_ts("link error %d (%s); later ones are only counted (stats link_errors)", first_err, strerror(-first_err));
            g_st.link_errors = errs;
        }
        g_st.bad = mb_bad(a->mb); g_st.cmds = mb_cmds(a->mb); g_st.state_writes = mb_state_writes(a->mb);
        g_st.slot_writes = mb_slot_writes(a->mb);
        if (mb_foreign_new(a->mb))         /* "runs": the engine's firmware id, or its name if it has none */
            log_ts("refused page=%d: firmware \"%s\", this " NB_DAEMON " runs \"%s\"",
                   mb_foreign_page(a->mb), mb_foreign(a->mb), g_eng->fwid ? g_eng->fwid : g_eng->name);
        if (n < 0) {
            file_detached(&fh);
            atomic_store(&g_attached, 0);
            if (!strcmp(mb_reason(a->mb), "link")) log_ts("detached (link: last error %d, %s)", last_err, strerror(-last_err));
            else log_ts("detached (%s)", mb_reason(a->mb));
        } else if (before == MB_IDLE && mb_state(a->mb) == MB_ATTACHED) {
            z80_dropped = 0;
            gen = atomic_fetch_add(&g_gen, 1) + 1;
            if (!mb_same_session(a->mb)) cgen = atomic_fetch_add(&g_cgen, 1) + 1;   /* else: its commands stay good */
            atomic_store(&g_reply, 0);          /* an answer from the earlier attach is not this app's */
            atomic_store(&g_page, mb_page(a->mb));
            atomic_store(&g_dev, mb_dev(a->mb));
            atomic_store(&g_attached, 1);       /* the main thread logs "attached" once it has the audio */
        }
        /* Commands go to the audio thread while g_cq has room; the rest wait in the mailbox and then in the app's
         * ring, which the app sees as full: nothing is lost. */
        mb_cmd_t cmd;
        while (mb_state(a->mb) == MB_ATTACHED && !cmdq_full(&g_cq) && mb_commands(a->mb, &cmd, 1) == 1) {
            cmdq_item_t it = { cmd, cgen };
            cmdq_push(&g_cq, &it);
        }
        /* The latest answer, written by the next tick. Not held back when its seq is older than a BADSUM answer
         * mb_tick wrote meanwhile: that seq comes from an entry whose sum failed, so it may be anything, and
         * ordering against it could hold back up to 128 good answers; an app keeping one command outstanding (the
         * only way cr_done is reliable) never has a later entry in the ring before the earlier one is answered. */
        unsigned rep = atomic_exchange(&g_reply, 0);
        if (rep) mb_reply(a->mb, (uint8_t)(rep >> 8), (uint8_t)rep);
        if (stl_read(&g_stl, sbuf, &slen, &sver, &sseq)) mb_put_state(a->mb, sbuf, slen, sver);
        for (int k = 0; k < NBNX_BULK_SLOTS; k++) {
            uint16_t blen; uint8_t bver;
            if (!sll_read(&g_slot[k], slbuf, &blen, &bver, &slseq[k])) continue;
            if (!blen && !handed[k]) continue;      /* no image and never had one: nothing to write */
            mb_put_slot(a->mb, (uint8_t)k, slbuf, blen, bver);
            handed[k] = 1;
        }
        file_handoff(a->mb, &fh, gen);
        if (mb_state(a->mb) == MB_ATTACHED && mb_z80_dropped(a->mb) != z80_dropped) {
            g_st.ev_dropped += mb_z80_dropped(a->mb) - z80_dropped;
            z80_dropped = mb_z80_dropped(a->mb);
        }
        /* 1 ms while attached; idle checks are due every 60-250 ms, so 10 ms is plenty */
        long step = mb_state(a->mb) == MB_ATTACHED ? 1000000L : 10000000L;
        next.tv_nsec += step;
        while (next.tv_nsec >= 1000000000L) { next.tv_nsec -= 1000000000L; next.tv_sec++; }
        struct timespec now; clock_gettime(CLOCK_MONOTONIC, &now);
        if (now.tv_sec > next.tv_sec + 1) next = now;   /* far behind (stopped, suspended): do not catch up */
#ifdef __APPLE__
        long long ns = (long long)(next.tv_sec - now.tv_sec) * 1000000000LL + (next.tv_nsec - now.tv_nsec);
        if (ns > 0) { struct timespec r = { ns / 1000000000LL, ns % 1000000000LL }; nanosleep(&r, NULL); }
#else
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL);
#endif
    }
    return NULL;
}

static void note_cb(void *ctx, uint32_t k, uint32_t note, uint32_t on) { (void)ctx; g_eng->note(k, note, on); }

typedef struct { audio_t *au; uint32_t gen; long delay; int demo; } attach_ctx_t;

/* The engine's images of the slots in mask into their seqlocks (an image that did not change is not republished). */
static void bulk_snapshot(unsigned mask)
{
    static uint8_t buf[SLOTLOCK_MAX];
    for (unsigned k = 0; k < NBNX_BULK_SLOTS; k++) {
        if (!(mask >> k & 1u)) continue;
        uint8_t ver = 0;
        uint16_t n = g_eng->bulk((uint8_t)k, buf, SLOTLOCK_MAX, &ver);
        sll_write(&g_slot[k], buf, n > SLOTLOCK_MAX ? SLOTLOCK_MAX : n, ver);
    }
}

/* Audio thread: a take it asked has ended (the mailbox thread cleared g_ftake): hand the result to the engine. */
static void file_taken_check(void)
{
    if (!g_ftake_out || atomic_load(&g_ftake)) return;
    g_ftake_out = 0;
    if (g_eng->file_taken) g_eng->file_taken(g_ftake_buf, g_ftake_len, g_ftake_kind, g_ftake_ok);
}

/* Audio thread, once per period after the bulk images: an ended take to the engine, then, with nothing in flight,
 * file_poll; a send or a take it asks for goes to the mailbox thread (see the note on g_fsend). gen: this attach. */
static void file_service(unsigned gen)
{
    file_taken_check();
    if (!g_eng->file_poll || g_ftake_out || atomic_load(&g_fsend)) return;
    uint16_t len = 0; uint8_t kind = 0;
    int r = g_eng->file_poll(g_fsend_buf, NBNX_FILE_MAX, &len, &kind);
    if (r == NB_FILE_SEND) {
        g_fsend_len = len > NBNX_FILE_MAX ? NBNX_FILE_MAX : len; g_fsend_kind = kind; g_fsend_gen = gen;
        atomic_store(&g_fsend, 1);
    } else if (r == NB_FILE_TAKE) {
        g_ftake_gen = gen; g_ftake_out = 1;
        atomic_store(&g_ftake, 1);
    }
}

/* Once per period, before its first block: at most NB_CMDS_PER_PERIOD of the commands of this session (PING is the
 * platform's), in ring order, the latest answer into g_reply; then the engine's state into g_stl, its dirty
 * bulk images into g_slot and its file hooks (file_service). A command from an earlier session is dropped unanswered
 * (it does not count). */
static void apply_commands(unsigned gen)
{
    static uint8_t buf[STLOCK_MAX];
    cmdq_item_t it;
    unsigned cgen = atomic_load(&g_cgen), applied = 0;
    while (applied < NB_CMDS_PER_PERIOD && cmdq_pop(&g_cq, &it)) {
        if (it.gen != cgen) continue;
        const uint8_t *b = it.c.b;
        uint8_t st = b[1] == NBNX_OP_PING ? NBNX_RS_OK : g_eng->command ? g_eng->command(b) : NBNX_RS_BADOP;
        atomic_store(&g_reply, (unsigned)b[0] << 8 | st | REPLY_SET);
        applied++;
    }
    if (g_eng->state) {
        uint8_t ver = 0;
        uint16_t n = g_eng->state(buf, STLOCK_MAX, &ver);
        stl_write(&g_stl, buf, n, ver);
    }
    if (g_eng->bulk && g_eng->bulk_dirty) bulk_snapshot(g_eng->bulk_dirty());
    file_service(gen);
}

/* Before each block: at the period start the commands and state (apply_commands); then the events that
 * arrived (this attach's only), stamping key_to_dac. */
static void attach_block(void *ctx, unsigned f, uint64_t p0_ns)
{
    attach_ctx_t *c = ctx;
    if (c->demo) g_eng->demo_tick();           /* --attach-demo: the demo load, on top of the app's notes */
    if (f == 0) { c->delay = audio_delay_frames(c->au); apply_commands(c->gen); }
    evq_item_t it;
    while (evq_pop(&g_q, &it)) {
        if (it.gen != c->gen) continue;
        if (g_eng->event) {                    /* the engine decodes every event itself (engine.h) */
            const uint8_t ev[4] = { it.ev.status, it.ev.data1, it.ev.data2, it.ev.tick };
            g_eng->event(ev);
            g_st.events++;
            if ((it.ev.status & 0xF0) != NBNX_EV_ON) continue;   /* the latency figures follow the key downs */
        } else {
            if (!evq_apply(&it.ev, note_cb, NULL)) continue;
            g_st.events++;
        }
        uint32_t k2d = evq_key_to_dac_us(it.t_read_us, p0_ns / 1000u, c->delay, f, g_eng->rate);
        if (k2d > g_st.key_to_dac_us_max) g_st.key_to_dac_us_max = k2d;
        if (it.ev.key_us && it.t_read_us >= it.ev.key_us && it.t_read_us - it.ev.key_us <= K2S_KNOWN_US)
            stats_k2s(&g_st, clamp32((it.t_read_us - it.ev.key_us) + k2d));
    }
}

static void drain_queue(void)                  /* events only: see the note on g_cgen for the commands */
{
    evq_item_t it; while (evq_pop(&g_q, &it)) ;
}

enum { PLAY_DONE, PLAY_REFUSED, PLAY_FAILED };

/* One attach: play until the mailbox detaches, we are stopped or `end` (ns, 0 = none) passes.
 * PLAY_DONE, PLAY_REFUSED (player lock busy) or PLAY_FAILED (audio open or write failed: back off). */
static int play_attached(const nb_opts_t *o, int null_dev, int16_t *buf, uint64_t end)
{
    static int refused;
    int lock = -1;
    attach_ctx_t c = { NULL, atomic_load(&g_gen), 0, o->attach_demo };   /* g_gen is set before g_attached */
    if (!null_dev && (lock = take_player_lock(refused)) < 0) {
        if (!refused) log_ts("attach refused (page=%d): player lock busy; retrying quietly", atomic_load(&g_page));
        refused = 1;
        return PLAY_REFUSED;
    }
    c.au = audio_open(o->dev, o->eng->rate, o->period, o->periods);
    if (!c.au) {
        if (!refused) log_ts("attach refused (page=%d): audio open failed; next attempt in 5 s", atomic_load(&g_page));
        refused = 1;
        if (lock >= 0) close(lock);
        return PLAY_FAILED;
    }
    refused = 0;
    log_ts("attached page=%d %s", atomic_load(&g_page), atomic_load(&g_dev) ? "dev" : "release");
    g_st.page = atomic_load(&g_page);
    g_st.attached = 1;                     /* stats: attached=1 page=N (make smoke checks it) */
    if (!null_dev) gov_performance();
    if (g_eng->bulk) bulk_snapshot(0xFFu);   /* every slot once per attach: a fresh process has handed over none */
    unsigned skip = o->periods;
    int rc = PLAY_DONE;
    /* --attach-demo: once per attach, here on the audio thread before its first block, never during a render */
    if (c.demo && o->eng->demo_init(&g_st) < 0) {
        log_ts("--attach-demo: demo_init failed; releasing the audio and detaching, next attempt in 5 s");
        c.demo = 0;
        rc = PLAY_FAILED;
    }
    /* ... and while it is the same attach: one that ended and was followed by another during a stalled period
     * must not go on under the old attach number */
    while (rc == PLAY_DONE && !g_stop && atomic_load(&g_attached) && atomic_load(&g_gen) == c.gen && (!end || now_ns() < end)) {
        int r = play_period(c.au, buf, o->period, o->periods, &skip, attach_block, &c);
        if (r < 0) {
            if (g_stop) break;
            log_ts("audio write failed: %d; releasing the audio and detaching, next attempt in 5 s", r);
            rc = PLAY_FAILED;
            break;
        }
        if (nb_usbrole_reboot_due()) break;   /* a PI USB flip: leave cleanly, then reboot below */
    }
    g_st.attached = 0;
    o->eng->panic();                       /* all notes off */
    file_taken_check();                    /* a take the detach cut (the mailbox thread ended it first) */
    if (o->eng->detached) o->eng->detached();
    audio_close(c.au);
    if (lock >= 0) close(lock);
    gov_restore();
    log_ts("audio released");
    if (nb_usbrole_reboot_due()) {
        log_ts("usb role flip: rebooting the Pi to apply the new port role");
        if (nb_usbrole_reboot() != 0)      /* the reboot command: the shutdown then stops this process too */
            log_ts("usb role flip: reboot failed, continuing with the config written");
    }
    return rc;
}

/* Ask the mailbox thread to drop the current attach and wait until it has. */
static void refuse_attach(void)
{
    atomic_store(&g_refuse, 1);
    while (!g_stop && atomic_load(&g_attached)) usleep(1000);
    drain_queue();
    file_taken_check();                    /* a take this refusal cut */
}

#ifdef NB_NO_MAIN
#define NB_TESTED                          /* called by tests/test_attach.c */
#else
#define NB_TESTED static
#endif

/* Attach mode over `link` (the caller opens and closes it) until stopped or --seconds pass. The globals are
 * reset first, so a test can run it more than once in one process. */
NB_TESTED int nb_run_attach(const nb_opts_t *o, link_t *link)
{
    const engine_t *eng = o->eng;
    int null_dev = !strcmp(o->dev, "null");
    g_stop = 0;
    g_eng = eng;
    memset(&g_st, 0, sizeof g_st);
    drain_queue();
    { cmdq_item_t ci; while (cmdq_pop(&g_cq, &ci)) ; }
    atomic_store(&g_cgen, 0);
    memset(&g_stl, 0, sizeof g_stl);
    memset(g_slot, 0, sizeof g_slot);
    atomic_store(&g_fsend, 0); atomic_store(&g_ftake, 0); g_ftake_out = 0;
    atomic_store(&g_attached, 0); atomic_store(&g_refuse, 0); atomic_store(&g_page, 0); atomic_store(&g_reply, 0);
    mailbox_t *mb = mb_open(link, eng->fwid);   /* NULL: generic apps only */
    if (!mb) return 1;
    if (stats_serve(o->sock, &g_st) < 0) { fprintf(stderr, NB_DAEMON ": stats socket %s: %s\n", o->sock, strerror(errno)); return 1; }
    signal(SIGINT, on_signal); signal(SIGTERM, on_signal);
    if (eng->init() != 0) return 1;
    if (eng->attach_setup && eng->attach_setup() != 0) return 1;
    if (go_realtime() < 0 && !null_dev) return 1;   /* after stats_serve: see run_demo */
    int16_t *buf = malloc((size_t)o->period * 2 * sizeof(int16_t));
    if (!buf) return 1;

    static mbt_args_t args;
    args.mb = mb; args.link = link; args.need_rt = !null_dev;
    pthread_t mt;
    if (pthread_create(&mt, NULL, mailbox_thread, &args) != 0) { fprintf(stderr, NB_DAEMON ": mailbox thread failed\n"); free(buf); return 1; }
    const char *what = eng->describe ? eng->describe() : NULL;   /* e.g. "track 0 default sound" */
    fprintf(stderr, NB_DAEMON " %s: attach mode, link %s (%u Hz), audio %s %u x %u frames%s%s; waiting for a Next app\n",
            NEXTBOXD_VERSION, o->link, o->spi_hz, o->dev, o->periods, o->period, what ? ", " : "", what ? what : "");
    uint64_t end = o->seconds ? now_ns() + (uint64_t)o->seconds * 1000000000ULL : 0, backoff_until = 0;
    while (!g_stop && (!end || now_ns() < end)) {
        if (!atomic_load(&g_attached)) { drain_queue(); usleep(5000); continue; }
        if (now_ns() < backoff_until) { refuse_attach(); continue; }      /* audio failed recently: quietly */
        int r = play_attached(o, null_dev, buf, end);
        if (r == PLAY_FAILED) backoff_until = now_ns() + AUDIO_BACKOFF_NS;
        if (r != PLAY_DONE) refuse_attach();
    }
    g_stop = 1;
    pthread_join(mt, NULL);
    mb_close(mb);
    unlink(o->sock);
    free(buf);
    return 0;
}

#ifdef NB_NO_MAIN
void nb_stop(void) { g_stop = 1; }
const stats_t *nb_stats(void) { return &g_st; }
#else
static int run_attach(const nb_opts_t *o)
{
    static uint8_t lb_nr[256], lb_status;
    link_t *link;
    spilock_set_path(o->spilock);
    if (!strcmp(o->link, "spi")) link = link_spi_open(SPI_DEV, o->spi_hz);
    else if (!strcmp(o->link, "dzrp")) {
        char host[NB_DZRP_HOST_MAX];
        uint16_t port = 0;
        link = nb_dzrp_split(o->dzrp, host, sizeof host, &port) == 0 ? link_dzrp_open(host, port) : NULL;
        if (!link) fprintf(stderr, NB_DAEMON ": cannot reach CSpect's DeZog plugin at %s\n", o->dzrp);
    } else {                                 /* nothing writes this memory: nextboxd stays idle (host smoke test) */
        static uint8_t *lb_sram;
        lb_sram = calloc(1, PIDBG_SRAM_SIZE);
        lb_nr[0x7F] = 0xFF;
        link = lb_sram ? link_loopback_open(lb_sram, lb_nr, &lb_status) : NULL;
    }
    if (!link) return 1;
    int rc = nb_run_attach(o, link);
    link->close(link);
    return rc;
}

/* One nextboxd per Pi (/run/nextboxd.lock). The fd stays open until the process ends. */
static int take_one_lock(const nb_opts_t *o)
{
    char who[32];
    int fd = nb_onelock(o->lock, who, sizeof who);
    if (fd == -1) {
        fprintf(stderr, NB_DAEMON ": another " NB_DAEMON " runs (pid %s, %s)\n", who, o->lock);
        return 4;
    }
    if (fd == -2)
        fprintf(stderr, NB_DAEMON ": WARNING: cannot open %s (%s), not locked\n", o->lock, strerror(errno));
    return 0;
}

int main(int argc, char **argv)
{
    nb_opts_t o;
    int r = nb_parse_args(argc, argv, nb_engines, &o);
    if (r) return r == 1 ? 0 : 2;
    if (take_one_lock(&o)) return 4;
    g_eng = o.eng;
    /* a USB sound card on the port (a stock Pi runs it as a host): its driver, before any audio opens, so auto
     * finds it (piusb.c); once, on this thread, before the audio thread exists */
    if (!strcmp(o.dev, AUDIO_DEV_AUTO)) {
        int card = nb_usbcard_driver();
        if (card) log_ts(card > 0 ? "usb: a device on the port, snd-usb-audio loaded"
                                  : "usb: a device on the port, but modprobe snd-usb-audio failed");
    }
    return o.demo ? run_demo(&o) : run_attach(&o);
}
#endif
