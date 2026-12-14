/* SPDX-License-Identifier: GPL-3.0-only */
/* The SLOOP engine: sloop_core.h (and demo.c for --demo) behind engine.h, with the command set, the state block and
 * the file job of sloop_engine_cmd.c (engine name and firmware id "fm1"). It starts on a new project (TOOLS > NEW).
 * --preset ENGINE:N (Task 13): attach mode plays track 0 with that preset (spike 1c used ANALOG:17, FAT LEAD).
 * --dump-dir DIR (attach mode, off by default): each file image made or taken is also written to DIR, as made-N.nxb
 * and took-N.nxb (a settings image: .cfg), N counting from 1 for each of the four. A debug aid (the files smoke): the
 * audio thread copies the image into one of DUMP_SLOTS buffers and a thread of the engine writes the file, so no
 * file I/O runs on the audio thread; with every buffer still being written, an image is not kept (and logged).
 * The Next keys come as raw events (the event hook, sloop_event): SLOOP's own key_down / key_up play them, with the
 * layer, the hold keys and the octave of the flags byte (proto/sloop_cmd.h SLK_*). .note (core_note) is not called
 * while .event is set. */
#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include "demo.h"
#include "nbopts.h"
#include "sloop_cmd.h"
#include "sloop_core.h"
#include "sloop_engine_cmd.h"

static const char *g_preset;                       /* "ENGINE:N" or NULL */
static uint32_t g_preset_engine, g_preset_index;   /* parsed from g_preset by check_options */
static const char *g_dump_dir;                     /* --dump-dir DIR or NULL */
static demo_t g_demo;

static int sloop_init(void)
{
    core_init();
    if (sloop_cmd_init() < 0) {
        fprintf(stderr, NB_DAEMON ": a preset bank row names no preset (the preset bank and the engine disagree)\n");
        return -1;
    }
    core_new_project();   /* nothing wipes the project on an attach, so a fresh process starts with this (row 66) */
    core_page_warm();     /* the widths of the page image, worked out here and not on the audio thread */
    return 0;
}

static int sloop_option(int argc, char **argv, int i)
{
    if (i + 1 >= argc) return 0;
    if (!strcmp(argv[i], "--preset")) g_preset = argv[i + 1];
    else if (!strcmp(argv[i], "--dump-dir")) g_dump_dir = argv[i + 1];
    else return 0;
    return 2;
}

static int sloop_check_options(int demo)
{
    if (g_preset && (demo || core_parse_preset(g_preset, &g_preset_engine, &g_preset_index) < 0)) {
        fprintf(stderr, NB_DAEMON ": --preset takes ENGINE:N (e.g. ANALOG:10), attach mode only\n");
        return -1;
    }
    if (g_dump_dir && (demo || !g_dump_dir[0])) {
        fprintf(stderr, NB_DAEMON ": --dump-dir takes DIR, attach mode only\n");
        return -1;
    }
    return 0;
}

/* ------------------------------------------------------------------------------------------------ --dump-dir --- */
/* A single-producer ring: the audio thread fills g_dump[head % DUMP_SLOTS] and moves head; the writer thread writes
 * g_dump[tail % DUMP_SLOTS] (to NAME.tmp, then renamed) and moves tail. */
#define DUMP_SLOTS 4u
typedef struct {
    uint8_t img[NBNX_FILE_MAX];
    uint16_t len;
    char name[24];
} dump_t;
static dump_t *g_dump;                             /* DUMP_SLOTS, from attach_setup; NULL: no --dump-dir */
static atomic_uint g_dump_head, g_dump_tail, g_dump_lost;
static unsigned g_dump_n[2][3];                    /* audio thread: made (0) or took (1), by kind (other, song, cfg) */

static void dump_put(int took, const uint8_t *buf, uint16_t len, uint8_t kind)
{
    unsigned h = atomic_load_explicit(&g_dump_head, memory_order_relaxed);
    unsigned t = atomic_load_explicit(&g_dump_tail, memory_order_acquire);
    unsigned k = kind == SLF_K_SONG ? 1u : kind == SLF_K_CFG ? 2u : 0u;
    unsigned n = ++g_dump_n[took][k];
    if (h - t >= DUMP_SLOTS || len > NBNX_FILE_MAX) {
        atomic_fetch_add(&g_dump_lost, 1u);
        return;
    }
    dump_t *d = &g_dump[h % DUMP_SLOTS];
    memcpy(d->img, buf, len);
    d->len = len;
    snprintf(d->name, sizeof d->name, "%s-%u.%s", took ? "took" : "made", n, k == 1u ? "nxb" : k == 2u ? "cfg" : "bin");
    atomic_store_explicit(&g_dump_head, h + 1u, memory_order_release);
}

static void dump_write(const dump_t *d)
{
    char path[1024], tmp[1040];
    snprintf(path, sizeof path, "%s/%s", g_dump_dir, d->name);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    int ok = f && fwrite(d->img, 1, d->len, f) == d->len;
    if (f && fclose(f) != 0) ok = 0;
    if (!ok || rename(tmp, path) != 0) {
        fprintf(stderr, NB_DAEMON ": --dump-dir: %s not written: %s\n", path, strerror(errno));
        remove(tmp);
    }
}

static void *dump_thread(void *arg)
{
    (void)arg;
    unsigned lost = 0;
    for (;;) {
        unsigned t = atomic_load_explicit(&g_dump_tail, memory_order_relaxed);
        unsigned h = atomic_load_explicit(&g_dump_head, memory_order_acquire);
        unsigned l = atomic_load_explicit(&g_dump_lost, memory_order_relaxed);
        if (l != lost) {
            fprintf(stderr, NB_DAEMON ": --dump-dir: %u image(s) not kept (the writer was behind)\n", l - lost);
            lost = l;
        }
        if (t == h) {
            struct timespec ts = { 0, 10000000 };   /* 10 ms */
            nanosleep(&ts, NULL);
            continue;
        }
        dump_write(&g_dump[t % DUMP_SLOTS]);
        atomic_store_explicit(&g_dump_tail, t + 1u, memory_order_release);
    }
    return NULL;
}

static int dump_start(void)
{
    pthread_t th;
    if (mkdir(g_dump_dir, 0755) != 0 && errno != EEXIST) {
        fprintf(stderr, NB_DAEMON ": --dump-dir %s: %s\n", g_dump_dir, strerror(errno));
        return -1;
    }
    g_dump = calloc(DUMP_SLOTS, sizeof *g_dump);
    if (!g_dump || pthread_create(&th, NULL, dump_thread, NULL) != 0) {
        fprintf(stderr, NB_DAEMON ": --dump-dir: no memory or thread for the writer\n");
        free(g_dump);
        g_dump = NULL;
        return -1;
    }
    pthread_detach(th);
    return 0;
}

static int sloop_file_poll_hook(uint8_t *buf, uint16_t max, uint16_t *len, uint8_t *kind)
{
    int r = sloop_file_poll(buf, max, len, kind);
    if (r == NB_FILE_SEND && g_dump) dump_put(0, buf, *len, *kind);
    return r;
}

static void sloop_file_taken_hook(const uint8_t *buf, uint16_t len, uint8_t kind, int ok)
{
    if (ok && buf && g_dump) dump_put(1, buf, len, kind);
    sloop_file_taken(buf, len, kind, ok);
}

/* ------------------------------------------------------------------------------------------------------------- */
static int sloop_attach_setup(void)
{
    if (g_preset) core_track(0, g_preset_engine, g_preset_index);
    if (g_dump_dir && !g_dump && dump_start() < 0) return -1;
    return 0;
}

static const char *sloop_describe(void)
{
    static char text[1200];
    snprintf(text, sizeof text, "track 0 %s%s%s", g_preset ? g_preset : "default sound",
             g_dump_dir ? ", file images also to " : "", g_dump_dir ? g_dump_dir : "");
    return text;
}

static int sloop_demo_init(stats_t *st) { return demo_init(&g_demo, st); }
static void sloop_demo_tick(void) { demo_tick(&g_demo); }

const engine_t fm1_engine = {
    .name = "fm1", .rate = CORE_RATE, .block_frames = CORE_FRAMES,
    .init = sloop_init, .render = core_render, .note = core_note, .event = sloop_event, .panic = core_panic,
    .option = sloop_option,
    .usage = "  --preset ENGINE:N  attach mode: track 0 plays that preset (e.g. ANALOG:10)\n"
             "  --dump-dir DIR     attach mode: each file image made or taken also to DIR (made-N.nxb, took-N.cfg, ...)\n",
    .check_options = sloop_check_options, .attach_setup = sloop_attach_setup, .describe = sloop_describe,
    .demo_init = sloop_demo_init, .demo_tick = sloop_demo_tick,
    .fwid = "fm1", .command = sloop_command, .state = sloop_state,
    .bulk_dirty = sloop_bulk_dirty, .bulk = sloop_bulk, .detached = sloop_detached,
    .file_poll = sloop_file_poll_hook, .file_taken = sloop_file_taken_hook,
};
