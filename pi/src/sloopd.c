/* SPDX-License-Identifier: GPL-3.0-only */
/* sloopd: SLOOP synth daemon for the Pi inside the Next. Task 11: audio output, stats, --demo load. */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include "audio.h"
#include "sloop_core.h"
#include "stats.h"

#ifndef SLOOPD_VERSION
#define SLOOPD_VERSION "unknown"
#endif

#define PLAYER_LOCK "/run/nextpi-player.lock"
#define STATS_SOCK  "/run/sloopd.sock"

static volatile sig_atomic_t g_stop;
static void on_signal(int s) { (void)s; g_stop = 1; }

static uint64_t now_ns(void)
{
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ULL + (uint64_t)t.tv_nsec;
}

/* --demo: a fixed heavy load matching SLOOP's cpu/mix/3parts_heavy_now_drums: FM6, GRAIN and TRIO (preset 0),
 * each holding a 4-note chord that changes every 2 s, plus drum hits every 16th note at 120 BPM. Driven by
 * the rendered-frame count, so it is deterministic. */
typedef struct { uint64_t frame; unsigned chord, step; uint64_t next_chord, chord_len; stats_t *st; } demo_t;

/* Exactly SLOOP regress's cpu/mix/3parts_heavy_now_drums (tests/regress.c job_cpu): FM6 preset 0, GRAIN
 * preset 0, TRIO preset 3; V_POLY, sustain 127; 8 held notes per part: NOTES[i] + 12 * part. The chord change
 * transposes the 8 notes by a semitone offset every 2 s. */
static const int NOTES[8] = {48, 52, 55, 59, 60, 64, 67, 71};
static const int TRANSPOSE[4] = { 0, -3, -7, -5 };
static const uint32_t DEMO_PRESET[3] = { 0, 0, 3 };

static void demo_chord(demo_t *d, int on, unsigned chord)
{
    for (unsigned k = 0; k < 3; k++)
        for (unsigned n = 0; n < 8; n++) {
            core_note(k, (uint32_t)(NOTES[n] + 12 * (int)k + TRANSPOSE[chord]), on);
            d->st->events++;
        }
}

static int demo_init(demo_t *d, stats_t *st)
{
    memset(d, 0, sizeof *d);
    d->st = st; d->chord_len = 2ULL * CORE_RATE;
    const char *eng[3] = { "FM6", "GRAIN", "TRIO" };
    for (uint32_t k = 0; k < 3; k++) {
        uint32_t id = core_engine_id(eng[k]);
        if (id == UINT32_MAX) { fprintf(stderr, "sloopd: unknown engine %s\n", eng[k]); return -1; }
        core_track(k, id, DEMO_PRESET[k]);
        core_poly_sustain(k);
    }
    demo_chord(d, 1, 0);
    d->next_chord = d->chord_len;
    return 0;
}

static void demo_tick(demo_t *d)   /* once per core block, before rendering it */
{
    if (d->frame >= d->next_chord) {
        demo_chord(d, 0, d->chord & 3);
        d->chord++;
        demo_chord(d, 1, d->chord & 3);
        d->next_chord += d->chord_len;
    }
    /* 16th at 120 BPM = 5512.5 frames: step n is due at n * 11025 / 2 */
    while (d->frame >= (uint64_t)d->step * 11025 / 2) {
        unsigned s = d->step & 15;
        if (s % 4 == 0) { core_hit(0, 0, 110); d->st->events++; }
        if (s == 4 || s == 12) { core_hit(0, 1, 100); d->st->events++; }
        core_hit(0, s == 14 ? 4 : 3, s % 2 ? 70 : 95); d->st->events++;
        d->step++;
    }
    d->frame += CORE_FRAMES;
}

/* CPU governor: while playing on a real device, run `performance` (the Pi may reach 1000 MHz, see
 * /boot/usercfg.txt arm_freq) so ondemand never ramps late in the middle of a period. The previous governor is
 * saved and restored from atexit, so every exit path (end of main, error returns, SIGINT/SIGTERM which only set
 * g_stop) puts it back. A failure to read or write it is only a warning: it is an optimisation, not a need. */
#define GOV_PATH "/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor"
static char g_gov_prev[32];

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
    if (gov_write("performance") != 0) {
        fprintf(stderr, "cpu: WARNING: cannot set governor performance (%s), continuing\n", strerror(errno));
        g_gov_prev[0] = 0; return;
    }
    fprintf(stderr, "cpu: governor %s -> performance\n", g_gov_prev);
    atexit(gov_restore);
}

static int take_player_lock(void)
{
    int fd = open(PLAYER_LOCK, O_RDWR | O_CREAT, 0644);
    if (fd < 0) { fprintf(stderr, "sloopd: cannot open %s: %s\n", PLAYER_LOCK, strerror(errno)); return -1; }
    if (flock(fd, LOCK_EX | LOCK_NB) < 0) {
        fprintf(stderr, "sloopd: another player is using the audio (%s is locked)\n", PLAYER_LOCK);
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

int main(int argc, char **argv)
{
    int demo = 0; unsigned period = 128, periods = 3; long seconds = 0;
    const char *dev = "hw:0", *sock = STATS_SOCK;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        int more = i + 1 < argc;
        if (!strcmp(a, "--version")) { printf("sloopd %s\n", SLOOPD_VERSION); return 0; }
        else if (!strcmp(a, "--demo")) demo = 1;
        else if (!strcmp(a, "--period") && more) period = (unsigned)atoi(argv[++i]);
        else if (!strcmp(a, "--periods") && more) periods = (unsigned)atoi(argv[++i]);
        else if (!strcmp(a, "--device") && more) dev = argv[++i];
        else if (!strcmp(a, "--sock") && more) sock = argv[++i];
        else if (!strcmp(a, "--seconds") && more) seconds = atol(argv[++i]);
        else { fprintf(stderr, "sloopd: bad argument '%s'\n", a); return 2; }
    }
    if (!demo) { fprintf(stderr, "sloopd: only --demo is implemented so far\n"); return 2; }
    if (period == 0 || period % CORE_FRAMES || periods < 2) {
        fprintf(stderr, "sloopd: --period must be a multiple of %d, --periods at least 2\n", CORE_FRAMES);
        return 2;
    }
    int null_dev = !strcmp(dev, "null");
    int lock = -1;
    if (!null_dev && (lock = take_player_lock()) < 0) return 3;

    static stats_t st;
    if (stats_serve(sock, &st) < 0) { fprintf(stderr, "sloopd: stats socket %s: %s\n", sock, strerror(errno)); return 1; }
    signal(SIGINT, on_signal); signal(SIGTERM, on_signal);

    audio_t *au = audio_open(dev, CORE_RATE, period, periods);
    if (!au) return 1;
    core_init();
    demo_t d;
    if (demo_init(&d, &st) < 0) return 1;
    /* after stats_serve, so the stats thread does not inherit SCHED_FIFO. Fatal on the Pi: a soak at normal
     * priority would prove nothing. The null device (Mac, tests) may run without it. */
    if (go_realtime() < 0 && !null_dev) return 1;
    if (!null_dev) gov_performance();

    int16_t *buf = malloc((size_t)period * 2 * sizeof(int16_t));
    if (!buf) return 1;
    uint64_t end = seconds ? now_ns() + (uint64_t)seconds * 1000000000ULL : 0;
    int rc = 0;
    unsigned skip = periods;   /* periods whose timing is not counted: start-up and xrun recovery */
    fprintf(stderr, "sloopd %s: demo on %s, %u x %u frames\n", SLOOPD_VERSION, dev, periods, period);
    while (!g_stop && (!end || now_ns() < end)) {
        uint64_t p0 = now_ns();
        for (unsigned f = 0; f < period; f += CORE_FRAMES) {
            demo_tick(&d);
            uint64_t t0 = now_ns();
            core_render(buf + (size_t)f * 2);
            uint64_t dt = now_ns() - t0;
            stats_block(&st, dt > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)dt);
        }
        uint64_t pd = now_ns() - p0;   /* demo events + render of the whole period; gate: see stats.h */
        if (skip) skip--;
        else stats_period(&st, pd > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)pd);
        int r = audio_write(au, buf, period);
        if (r > 0) { st.xruns++; skip = periods; }
        else if (r < 0) {
            if (g_stop) break; fprintf(stderr, "sloopd: audio write failed: %d\n", r); rc = 1; break; }
    }
    core_panic();
    audio_close(au);
    unlink(sock);
    if (lock >= 0) close(lock);
    free(buf);
    return rc;
}
