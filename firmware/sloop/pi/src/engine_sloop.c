/* SPDX-License-Identifier: GPL-3.0-only */
/* The SLOOP engine: sloop_core.h (and demo.c for --demo) behind engine.h, with the command set and the state block
 * of sloop_engine_cmd.c (firmware id "sloop"). It starts on a new project (TOOLS > NEW).
 * --preset ENGINE:N (Task 13): attach mode plays track 0 with that preset (spike 1c used ANALOG:17, FAT LEAD).
 * Notes go to core_note as they come: for part 3 (drums) the app sends the GM note of the pad, sl_lane_note[pad]. */
#include <stdio.h>
#include <string.h>
#include "demo.h"
#include "nbopts.h"
#include "sloop_core.h"
#include "sloop_engine_cmd.h"

static const char *g_preset;                       /* "ENGINE:N" or NULL */
static uint32_t g_preset_engine, g_preset_index;   /* parsed from g_preset by check_options */
static demo_t g_demo;

static int sloop_init(void)
{
    core_init();
    if (sloop_cmd_init() < 0) {
        fprintf(stderr, NB_DAEMON ": sloop: a preset bank row names no preset (sloop_bank.h and SLOOP disagree)\n");
        return -1;
    }
    core_new_project();   /* nothing wipes the project on an attach, so a fresh process starts with this (row 66) */
    return 0;
}

static int sloop_option(int argc, char **argv, int i)
{
    if (strcmp(argv[i], "--preset") || i + 1 >= argc) return 0;
    g_preset = argv[i + 1];
    return 2;
}

static int sloop_check_options(int demo)
{
    if (g_preset && (demo || core_parse_preset(g_preset, &g_preset_engine, &g_preset_index) < 0)) {
        fprintf(stderr, NB_DAEMON ": --preset takes ENGINE:N (e.g. ANALOG:10), attach mode only\n");
        return -1;
    }
    return 0;
}

static int sloop_attach_setup(void)
{
    if (g_preset) core_track(0, g_preset_engine, g_preset_index);
    return 0;
}

static const char *sloop_describe(void)
{
    static char text[160];
    snprintf(text, sizeof text, "track 0 %s", g_preset ? g_preset : "default sound");
    return text;
}

static int sloop_demo_init(stats_t *st) { return demo_init(&g_demo, st); }
static void sloop_demo_tick(void) { demo_tick(&g_demo); }

const engine_t sloop_engine = {
    .name = "sloop", .rate = CORE_RATE, .block_frames = CORE_FRAMES,
    .init = sloop_init, .render = core_render, .note = core_note, .panic = core_panic,
    .option = sloop_option,
    .usage = "  --preset ENGINE:N  attach mode: track 0 plays that preset (e.g. ANALOG:10)\n",
    .check_options = sloop_check_options, .attach_setup = sloop_attach_setup, .describe = sloop_describe,
    .demo_init = sloop_demo_init, .demo_tick = sloop_demo_tick,
    .fwid = "sloop", .command = sloop_command, .state = sloop_state,
    .bulk_dirty = sloop_bulk_dirty, .bulk = sloop_bulk, .detached = sloop_detached,
};
