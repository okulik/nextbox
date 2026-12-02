/* SPDX-License-Identifier: GPL-3.0-only */
/* sloopd: SLOOP synth daemon for the Pi inside the Next.
 * Default (attach mode, Task 12): idle until a Next app publishes an SLNX mailbox (spec 5.2), then take the
 * player lock, open ALSA and play the app's note events; on detach silence, release, go back to idle.
 * --demo (Task 11): the fixed heavy load on ALSA, for the soak.
 * --preset ENGINE:N (Task 13): attach mode plays track 0 with that preset (spike 1c used ANALOG:17, FAT LEAD).
 * ALSA defaults: --period 64 --periods 4 (spike 1c: 3 x 128 missed the 15 ms latency gate; 4 x 64 passed a
 * 30-minute demo soak, where 3 x 64 crept up to 88 % of the period). Both modes. */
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
#include "audio.h"
#include "demo.h"
#include "evq.h"
#include "gov.h"
#include "link.h"
#include "mailbox.h"
#include "pidbg.h"
#include "sloop_core.h"
#include "stats.h"

#ifndef SLOOPD_VERSION
#define SLOOPD_VERSION "unknown"
#endif

#define PLAYER_LOCK "/run/nextpi-player.lock"
#define STATS_SOCK  "/run/sloopd.sock"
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
    FILE *f = fopen(GOV_PATH, "r");
    if (!f || !fgets(g_gov_prev, sizeof g_gov_prev, f)) {
        fprintf(stderr, "cpu: WARNING: cannot read governor, leaving it alone\n");
        g_gov_prev[0] = 0; if (f) fclose(f); return;
    }
    fclose(f);
    g_gov_prev[strcspn(g_gov_prev, "\r\n")] = 0;
    const char *target = gov_restore_target(g_gov_prev);
    if (target != g_gov_prev) {
        fprintf(stderr, "cpu: governor already %s (left by a sloopd that did not exit cleanly?); will restore %s\n",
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
    int fd = open(PLAYER_LOCK, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (fd < 0) { if (!quiet) fprintf(stderr, "sloopd: cannot open %s: %s\n", PLAYER_LOCK, strerror(errno)); return -1; }
    if (flock(fd, LOCK_EX | LOCK_NB) < 0) {
        if (!quiet) fprintf(stderr, "sloopd: another player is using the audio (%s is locked)\n", PLAYER_LOCK);
        close(fd); return -1;
    }
    return fd;
}

static int go_realtime(void)     /* 0 ok, -1 failed (each failure is reported) */
{
    int bad = 0;
    if (mlockall(MCL_CURRENT | MCL_FUTURE) < 0) { fprintf(stderr, "rt: mlockall failed: %s\n", strerror(errno)); bad = 1; }
    struct sched_param sp = { .sched_priority = 80 };
    int e = pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp);
    if (e) { fprintf(stderr, "rt: SCHED_FIFO 80 failed: %s\n", strerror(e)); bad = 1; }
    if (!bad) fprintf(stderr, "rt: SCHED_FIFO 80 ok, mlockall ok\n");
    return bad ? -1 : 0;
}

typedef struct {
    const char *dev, *sock, *link, *preset;   /* preset: attach mode track 0 sound, "ENGINE:N" or NULL */
    uint32_t preset_engine, preset_index;     /* parsed from preset by main */
    unsigned period, periods;
    long seconds;
    uint32_t spi_hz;
} opts_t;

static stats_t g_st;

static uint32_t clamp32(uint64_t v) { return v > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)v; }

/* One ALSA period, shared by --demo and attach mode: before each 32-frame block call before(ctx, f, p0_ns)
 * (p0_ns: when the period started), render it and time it; then the period gate (see stats.h; `skip` periods
 * after start-up and after an xrun are not counted) and audio_write, counting a recovered xrun. Returns 0, or
 * audio_write's error (<0). */
typedef void (*block_fn)(void *ctx, unsigned f, uint64_t p0_ns);
static int play_period(audio_t *au, int16_t *buf, unsigned period, unsigned periods, unsigned *skip,
                       block_fn before, void *ctx)
{
    uint64_t p0 = now_ns();
    for (unsigned f = 0; f < period; f += CORE_FRAMES) {
        before(ctx, f, p0);
        uint64_t t0 = now_ns();
        core_render(buf + (size_t)f * 2);
        stats_block(&g_st, clamp32(now_ns() - t0));
    }
    uint64_t pd = now_ns() - p0;   /* events + render of the whole period; gate: see stats.h */
    if (*skip) (*skip)--;
    else stats_period(&g_st, clamp32(pd));
    int r = audio_write(au, buf, period);
    if (r > 0) { g_st.xruns++; *skip = periods; return 0; }
    return r < 0 ? r : 0;
}

static void demo_block(void *ctx, unsigned f, uint64_t p0_ns) { (void)f; (void)p0_ns; demo_tick(ctx); }

/* --demo: the spike 1b load (Task 11), unchanged. */
static int run_demo(const opts_t *o)
{
    int null_dev = !strcmp(o->dev, "null");
    int lock = -1;
    if (!null_dev && (lock = take_player_lock(0)) < 0) return 3;

    stats_t *st = &g_st;
    if (stats_serve(o->sock, st) < 0) { fprintf(stderr, "sloopd: stats socket %s: %s\n", o->sock, strerror(errno)); return 1; }
    signal(SIGINT, on_signal); signal(SIGTERM, on_signal);

    audio_t *au = audio_open(o->dev, CORE_RATE, o->period, o->periods);
    if (!au) return 1;
    core_init();
    demo_t d;
    if (demo_init(&d, st) < 0) return 1;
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
    fprintf(stderr, "sloopd %s: demo on %s, %u x %u frames\n", SLOOPD_VERSION, o->dev, periods, period);
    while (!g_stop && (!end || now_ns() < end)) {
        int r = play_period(au, buf, period, periods, &skip, demo_block, &d);
        if (r < 0) {
            if (g_stop) break;
            fprintf(stderr, "sloopd: audio write failed: %d\n", r);
            rc = 1;
            break;
        }
    }
    core_panic();
    audio_close(au);
    unlink(o->sock);
    if (lock >= 0) close(lock);
    free(buf);
    return rc;
}

/* ---- attach mode ----
 * Threads: the main thread (SCHED_FIFO 80) owns the core, ALSA, the player lock and the governor; the mailbox
 * thread (SCHED_FIFO 70) owns the link and the mailbox, and hands events over in g_q, each tagged with the
 * attach number g_gen, so events read before the main thread has the audio open are kept but none from an
 * earlier attach is played. g_attached (written by the mailbox thread) tells the main thread to start or stop
 * playing; g_refuse (written by the main thread) asks the mailbox thread to drop an attach it cannot serve
 * (player lock busy, or audio failing: then for AUDIO_BACKOFF_NS). The mailbox re-attaches once APP_HB moves,
 * and the refusal is logged once per streak. stats_t fields each have one writer: the main thread (blocks,
 * xruns, events, render/period, key_to_dac_us_max, attached, page), the mailbox thread (ev_dropped, poll_us_max, spi_us_max,
 * link_errors). */
#define AUDIO_BACKOFF_NS 5000000000ULL
static evq_t g_q;
static atomic_int g_attached, g_refuse, g_page;
static atomic_uint g_gen;

static uint64_t now_us(void) { return now_ns() / 1000u; }

static void log_ts(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void log_ts(const char *fmt, ...)
{
    struct timespec t; clock_gettime(CLOCK_REALTIME, &t);
    char msg[160];
    va_list ap; va_start(ap, fmt); vsnprintf(msg, sizeof msg, fmt, ap); va_end(ap);
    fprintf(stderr, "sloopd: [%lld.%03ld] %s\n", (long long)t.tv_sec, t.tv_nsec / 1000000L, msg);
}

typedef struct { mailbox_t *mb; link_t *link; int need_rt; } mbt_args_t;

static void *mailbox_thread(void *arg)
{
    mbt_args_t *a = arg;
    struct sched_param sp = { .sched_priority = 70 };
    int e = pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp);
    if (e) fprintf(stderr, "rt: mailbox thread SCHED_FIFO 70 failed: %s%s\n", strerror(e), a->need_rt ? "" : " (ignored)");
    else fprintf(stderr, "rt: mailbox thread SCHED_FIFO 70 ok\n");
    mb_event_t ev[64];
    uint32_t z80_dropped = 0, gen = 0;
    struct timespec next; clock_gettime(CLOCK_MONOTONIC, &next);
    while (!g_stop) {
        mb_state_t before = mb_state(a->mb);
        if (atomic_exchange(&g_refuse, 0) && before == MB_ATTACHED) {
            mb_detach(a->mb, "refused");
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
        if (n < 0) {
            atomic_store(&g_attached, 0);
            if (!strcmp(mb_reason(a->mb), "link")) log_ts("detached (link: last error %d, %s)", last_err, strerror(-last_err));
            else log_ts("detached (%s)", mb_reason(a->mb));
        } else if (before == MB_IDLE && mb_state(a->mb) == MB_ATTACHED) {
            z80_dropped = 0;
            gen = atomic_fetch_add(&g_gen, 1) + 1;
            atomic_store(&g_page, mb_page(a->mb));
            atomic_store(&g_attached, 1);       /* the main thread logs "attached" once it has the audio */
        }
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

static void core_note_cb(void *ctx, uint32_t k, uint32_t note, uint32_t on) { (void)ctx; core_note(k, note, on); }

typedef struct { audio_t *au; uint32_t gen; long delay; } attach_ctx_t;

/* Before each block: apply the events that arrived (this attach's only), stamping key_to_dac. */
static void attach_block(void *ctx, unsigned f, uint64_t p0_ns)
{
    attach_ctx_t *c = ctx;
    if (f == 0) c->delay = audio_delay_frames(c->au);
    evq_item_t it;
    while (evq_pop(&g_q, &it)) {
        if (it.gen != c->gen || !evq_apply(&it.ev, core_note_cb, NULL)) continue;
        g_st.events++;
        uint32_t k2d = evq_key_to_dac_us(it.t_read_us, p0_ns / 1000u, c->delay, f, CORE_RATE);
        if (k2d > g_st.key_to_dac_us_max) g_st.key_to_dac_us_max = k2d;
    }
}

static void drain_queue(void) { evq_item_t it; while (evq_pop(&g_q, &it)) ; }

enum { PLAY_DONE, PLAY_REFUSED, PLAY_FAILED };

/* One attach: play until the mailbox detaches, we are stopped or `end` (ns, 0 = none) passes.
 * PLAY_DONE, PLAY_REFUSED (player lock busy) or PLAY_FAILED (audio open or write failed: back off). */
static int play_attached(const opts_t *o, int null_dev, int16_t *buf, uint64_t end)
{
    static int refused;
    int lock = -1;
    attach_ctx_t c = { NULL, atomic_load(&g_gen), 0 };   /* g_gen is set before g_attached */
    if (!null_dev && (lock = take_player_lock(refused)) < 0) {
        if (!refused) log_ts("attach refused (page=%d): player lock busy; retrying quietly", atomic_load(&g_page));
        refused = 1;
        return PLAY_REFUSED;
    }
    c.au = audio_open(o->dev, CORE_RATE, o->period, o->periods);
    if (!c.au) {
        if (!refused) log_ts("attach refused (page=%d): audio open failed; next attempt in 5 s", atomic_load(&g_page));
        refused = 1;
        if (lock >= 0) close(lock);
        return PLAY_FAILED;
    }
    refused = 0;
    log_ts("attached page=%d", atomic_load(&g_page));
    g_st.page = atomic_load(&g_page);
    g_st.attached = 1;                     /* stats: attached=1 page=N (make smoke checks it) */
    if (!null_dev) gov_performance();
    unsigned skip = o->periods;
    int rc = PLAY_DONE;
    while (!g_stop && atomic_load(&g_attached) && (!end || now_ns() < end)) {
        int r = play_period(c.au, buf, o->period, o->periods, &skip, attach_block, &c);
        if (r < 0) {
            if (g_stop) break;
            log_ts("audio write failed: %d; releasing the audio and detaching, next attempt in 5 s", r);
            rc = PLAY_FAILED;
            break;
        }
    }
    g_st.attached = 0;
    core_panic();                          /* all notes off */
    audio_close(c.au);
    if (lock >= 0) close(lock);
    gov_restore();
    log_ts("audio released");
    return rc;
}

/* Ask the mailbox thread to drop the current attach and wait until it has. */
static void refuse_attach(void)
{
    atomic_store(&g_refuse, 1);
    while (!g_stop && atomic_load(&g_attached)) usleep(1000);
    drain_queue();
}

static int run_attach(const opts_t *o)
{
    int null_dev = !strcmp(o->dev, "null");
    static uint8_t lb_nr[256], lb_status;
    link_t *link;
    if (!strcmp(o->link, "spi")) link = link_spi_open(SPI_DEV, o->spi_hz);
    else {                                 /* nothing writes this memory: sloopd stays idle (host smoke test) */
        static uint8_t *lb_sram;
        lb_sram = calloc(1, PIDBG_SRAM_SIZE);
        lb_nr[0x7F] = 0xFF;
        link = lb_sram ? link_loopback_open(lb_sram, lb_nr, &lb_status) : NULL;
    }
    if (!link) return 1;
    mailbox_t *mb = mb_open(link);
    if (!mb) return 1;
    if (stats_serve(o->sock, &g_st) < 0) { fprintf(stderr, "sloopd: stats socket %s: %s\n", o->sock, strerror(errno)); return 1; }
    signal(SIGINT, on_signal); signal(SIGTERM, on_signal);
    core_init();
    if (o->preset) core_track(0, o->preset_engine, o->preset_index);
    if (go_realtime() < 0 && !null_dev) return 1;   /* after stats_serve: see run_demo */
    int16_t *buf = malloc((size_t)o->period * 2 * sizeof(int16_t));
    if (!buf) return 1;

    static mbt_args_t args;
    args.mb = mb; args.link = link; args.need_rt = !null_dev;
    pthread_t mt;
    if (pthread_create(&mt, NULL, mailbox_thread, &args) != 0) { fprintf(stderr, "sloopd: mailbox thread failed\n"); free(buf); return 1; }
    fprintf(stderr, "sloopd %s: attach mode, link %s (%u Hz), audio %s %u x %u frames, track 0 %s; waiting for a Next app\n",
            SLOOPD_VERSION, o->link, o->spi_hz, o->dev, o->periods, o->period, o->preset ? o->preset : "default sound");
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
    link->close(link);
    unlink(o->sock);
    free(buf);
    return 0;
}

int main(int argc, char **argv)
{
    int demo = 0;
    opts_t o = { .dev = "hw:0", .sock = STATS_SOCK, .link = "spi", .period = 64, .periods = 4, .seconds = 0,
                 .spi_hz = 2000000 };
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        int more = i + 1 < argc;
        if (!strcmp(a, "--version")) { printf("sloopd %s\n", SLOOPD_VERSION); return 0; }
        else if (!strcmp(a, "--demo")) demo = 1;
        else if (!strcmp(a, "--period") && more) o.period = (unsigned)atoi(argv[++i]);
        else if (!strcmp(a, "--periods") && more) o.periods = (unsigned)atoi(argv[++i]);
        else if (!strcmp(a, "--device") && more) o.dev = argv[++i];
        else if (!strcmp(a, "--sock") && more) o.sock = argv[++i];
        else if (!strcmp(a, "--seconds") && more) o.seconds = atol(argv[++i]);
        else if (!strcmp(a, "--link") && more) o.link = argv[++i];
        else if (!strcmp(a, "--spi-hz") && more) o.spi_hz = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (!strcmp(a, "--preset") && more) o.preset = argv[++i];
        else { fprintf(stderr, "sloopd: bad argument '%s'\n", a); return 2; }
    }
    if (o.period == 0 || o.period % CORE_FRAMES || o.periods < 2) {
        fprintf(stderr, "sloopd: --period must be a multiple of %d, --periods at least 2\n", CORE_FRAMES);
        return 2;
    }
    if (strcmp(o.link, "spi") && strcmp(o.link, "loopback")) {
        fprintf(stderr, "sloopd: --link must be spi or loopback\n");
        return 2;
    }
    if (o.spi_hz == 0) { fprintf(stderr, "sloopd: --spi-hz must be > 0\n"); return 2; }
    if (o.spi_hz > 2000000)   /* Task 13: every read came back wrong at 4 and 8 MHz, and the link cannot tell */
        fprintf(stderr, "sloopd: WARNING: --spi-hz %u: the KS3 corrupts SPI reads above 2000000 (4 and 8 MHz "
                "measured), silently (link_errors stays 0)\n", o.spi_hz);
    if (o.preset && (demo || core_parse_preset(o.preset, &o.preset_engine, &o.preset_index) < 0)) {
        fprintf(stderr, "sloopd: --preset takes ENGINE:N (e.g. ANALOG:10), attach mode only\n");
        return 2;
    }
    return demo ? run_demo(&o) : run_attach(&o);
}
