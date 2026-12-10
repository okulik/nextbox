/* SPDX-License-Identifier: MIT */
/* testeng: a tiny engine with no sound, so the daemon can be built and tested without SLOOP.
 * One option, --level N (0..127), which only the tests read. note and panic are counted for the tests.
 * Firmware id "testeng". Commands: op 0x10 sets a counter to a0 (a0 = 0xFF: RS_BADARG); any other op RS_BADOP.
 * State: 4 bytes { counter, 0xA5, 0x5A, notes on }, version 1. testeng_hold parks render (the audio thread)
 * until it is cleared; testeng_held says it is parked.
 * Files: file_poll returns what the test put in testeng_file_ask (once): NB_FILE_SEND with TESTENG_FILE_LEN bytes
 * (testeng_file_byte(i)) of kind TESTENG_FILE_KIND, or NB_FILE_TAKE; each call is counted. file_taken records its
 * arguments (the image copied) and counts its calls.
 * testev: testeng plus the raw event hook, which logs every event it gets (4 bytes each) in testeng_ev. */
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../src/nbopts.h"

#define TESTENG_FRAMES 32

int testeng_level;
unsigned testeng_notes, testeng_panics;
_Atomic unsigned testeng_demo_inits, testeng_demo_ticks;   /* the demo variant */
_Atomic unsigned testeng_counter;
atomic_int testeng_hold, testeng_held;
_Atomic unsigned testeng_blocks;                  /* render calls */
/* the command log: a0 of each op 0x10 applied and the render count when it was applied (one period = 2 blocks) */
unsigned testeng_cmd_a0[256], testeng_cmd_blk[256];
_Atomic unsigned testeng_cmd_n;
/* bulk hooks: the tests set bits in testeng_bulk_mask; each call is counted */
_Atomic unsigned testeng_bulk_mask, testeng_dirty_calls, testeng_bulk_calls[8], testeng_detached_calls;
/* file hooks: the test sets testeng_file_ask; file_taken's arguments land in testeng_taken_* before the count moves */
_Atomic unsigned testeng_file_ask, testeng_file_polls, testeng_taken_n;
unsigned testeng_taken_len, testeng_taken_kind, testeng_taken_ok, testeng_taken_det;   /* det: detached calls then */
uint8_t testeng_taken_buf[SLNX_FILE_MAX];
/* the event log of testev: the bytes of each event land before the count moves */
uint8_t testeng_ev[64][4];
_Atomic unsigned testeng_ev_n;
static unsigned notes_on;

static int te_init(void) { return 0; }
static void te_render(int16_t *out)
{
    atomic_fetch_add(&testeng_blocks, 1);
    if (atomic_load(&testeng_hold)) {
        atomic_store(&testeng_held, 1);
        while (atomic_load(&testeng_hold)) usleep(1000);
        atomic_store(&testeng_held, 0);
    }
    memset(out, 0, TESTENG_FRAMES * 2 * sizeof *out);
}
static void te_note(uint32_t part, uint32_t note, uint32_t on)
{
    (void)part; (void)note;
    testeng_notes++;
    if (on) notes_on++;
    else if (notes_on) notes_on--;
}
static void te_panic(void) { testeng_panics++; notes_on = 0; }

static uint8_t te_command(const uint8_t cmd[SLNX_CMD_LEN])
{
    if (cmd[1] != 0x10) return SLNX_RS_BADOP;
    if (cmd[2] == 0xFF) return SLNX_RS_BADARG;
    atomic_store(&testeng_counter, cmd[2]);
    unsigned i = atomic_load(&testeng_cmd_n);
    if (i < 256) { testeng_cmd_a0[i] = cmd[2]; testeng_cmd_blk[i] = atomic_load(&testeng_blocks); }
    atomic_store(&testeng_cmd_n, i + 1);
    return SLNX_RS_OK;
}

static uint16_t te_state(uint8_t *buf, uint16_t max, uint8_t *ver)
{
    if (max < 4) return 0;
    buf[0] = (uint8_t)atomic_load(&testeng_counter); buf[1] = 0xA5; buf[2] = 0x5A;
    buf[3] = (uint8_t)(notes_on > 0xFF ? 0xFF : notes_on);
    *ver = 1;
    return 4;
}

/* Slot k's image: 16 bytes { k, counter, 2.. }, version 3 */
static uint8_t te_bulk_dirty(void)
{
    atomic_fetch_add(&testeng_dirty_calls, 1);
    return (uint8_t)atomic_exchange(&testeng_bulk_mask, 0);
}
static uint16_t te_bulk(uint8_t slot, uint8_t *buf, uint16_t max, uint8_t *ver)
{
    if (slot > 7 || max < 16) return 0;
    atomic_fetch_add(&testeng_bulk_calls[slot], 1);
    buf[0] = slot; buf[1] = (uint8_t)atomic_load(&testeng_counter);
    for (int i = 2; i < 16; i++) buf[i] = (uint8_t)(slot * 16 + i);
    *ver = 3;
    return 16;
}
static void te_detached(void) { atomic_fetch_add(&testeng_detached_calls, 1); }

#define TESTENG_FILE_LEN  10000
#define TESTENG_FILE_KIND 0x5C
uint8_t testeng_file_byte(unsigned i) { return (uint8_t)(i * 7u + (i >> 8) + 3u); }
static int te_file_poll(uint8_t *buf, uint16_t max, uint16_t *len, uint8_t *kind)
{
    atomic_fetch_add(&testeng_file_polls, 1);
    unsigned ask = atomic_exchange(&testeng_file_ask, NB_FILE_NONE);
    if (ask != NB_FILE_SEND) return (int)ask;
    if (max < TESTENG_FILE_LEN) return NB_FILE_NONE;
    for (unsigned i = 0; i < TESTENG_FILE_LEN; i++) buf[i] = testeng_file_byte(i);
    *len = TESTENG_FILE_LEN; *kind = TESTENG_FILE_KIND;
    return NB_FILE_SEND;
}
static void te_file_taken(const uint8_t *buf, uint16_t len, uint8_t kind, int ok)
{
    if (len > SLNX_FILE_MAX) len = SLNX_FILE_MAX;
    memcpy(testeng_taken_buf, buf, len);
    testeng_taken_len = len; testeng_taken_kind = kind; testeng_taken_ok = (unsigned)ok;
    testeng_taken_det = atomic_load(&testeng_detached_calls);
    atomic_fetch_add(&testeng_taken_n, 1);
}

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
    .fwid = "testeng", .command = te_command, .state = te_state,
    .bulk_dirty = te_bulk_dirty, .bulk = te_bulk, .detached = te_detached,
    .file_poll = te_file_poll, .file_taken = te_file_taken,
};

/* testdemo: testeng plus a demo pair that counts its calls (--attach-demo in tests/test_attach.c) */
static int te_demo_init(stats_t *st) { (void)st; atomic_fetch_add(&testeng_demo_inits, 1); return 0; }
static void te_demo_tick(void) { atomic_fetch_add(&testeng_demo_ticks, 1); }

const engine_t testdemo_engine = {
    .name = "testdemo", .rate = 44100, .block_frames = TESTENG_FRAMES,
    .init = te_init, .render = te_render, .note = te_note, .panic = te_panic,
    .option = te_option, .usage = "  --level N       0..127, read only by the tests\n",
    .check_options = te_check_options, .describe = te_describe,
    .demo_init = te_demo_init, .demo_tick = te_demo_tick,
    .fwid = "testeng", .command = te_command, .state = te_state,
    .bulk_dirty = te_bulk_dirty, .bulk = te_bulk, .detached = te_detached,
};

/* testev: testeng plus the raw event hook (test_attach.c: the daemon passes every event and decodes no note) */
static void te_event(const uint8_t ev[4])
{
    unsigned i = atomic_load(&testeng_ev_n);
    if (i < 64) memcpy(testeng_ev[i], ev, 4);
    atomic_store(&testeng_ev_n, i + 1);
}

const engine_t testev_engine = {
    .name = "testev", .rate = 44100, .block_frames = TESTENG_FRAMES,
    .init = te_init, .render = te_render, .note = te_note, .event = te_event, .panic = te_panic,
    .option = te_option, .usage = "  --level N       0..127, read only by the tests\n",
    .check_options = te_check_options, .describe = te_describe,
    .fwid = "testeng", .command = te_command, .state = te_state,
};
