/* SPDX-License-Identifier: GPL-3.0-only */
/* testeng: a tiny engine with no sound, so the daemon can be built and tested without SLOOP.
 * One option, --level N (0..127), which only the tests read. note and panic are counted for the tests. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/nbopts.h"

#define TESTENG_FRAMES 32

int testeng_level;
unsigned testeng_notes, testeng_panics;

static int te_init(void) { return 0; }
static void te_render(int16_t *out) { memset(out, 0, TESTENG_FRAMES * 2 * sizeof *out); }
static void te_note(uint32_t part, uint32_t note, uint32_t on) { (void)part; (void)note; (void)on; testeng_notes++; }
static void te_panic(void) { testeng_panics++; }

static int te_option(int argc, char **argv, int i)
{
    if (strcmp(argv[i], "--level")) return 0;
    char *end = NULL;
    long v = i + 1 < argc ? strtol(argv[i + 1], &end, 10) : -1;
    if (!end || end == argv[i + 1] || *end || v < 0 || v > 127) {
        fprintf(stderr, NB_DAEMON ": --level takes 0..127\n");
        return -1;
    }
    testeng_level = (int)v;
    return 2;
}

static int te_check_options(int demo) { (void)demo; return 0; }

static const char *te_describe(void)
{
    static char text[32];
    snprintf(text, sizeof text, "testeng level %d", testeng_level);
    return text;
}

const engine_t testeng_engine = {
    .name = "testeng", .rate = 44100, .block_frames = TESTENG_FRAMES,
    .init = te_init, .render = te_render, .note = te_note, .panic = te_panic,
    .option = te_option, .usage = "  --level N       0..127, read only by the tests\n",
    .check_options = te_check_options, .describe = te_describe,
    .demo_init = NULL, .demo_tick = NULL,
};
