/* SPDX-License-Identifier: GPL-3.0-only */
/* Song mode in the core (FELUCCA_ARRANGER 1): SLOOP's sections (project.c proj_slot[]), section_store and
 * section_load, and song mode (arranger.c, arranger_scene.c, seq.c) playing an order, as SLOOP's
 * tests/song_audio_test.c checks it. Each test runs in a fresh process: SLOOP keeps global state. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "fresh.h"
#include "sloop_ids.h"
#include "../src/sloop_core.h"

/* SLOOP firmware/host/preview.c: a step of a track, written from its transfer buffer */
uint8_t *preview_buffer(void);
void     preview_step(uint32_t k, uint32_t i);

#define FRESH_OK 0x600dULL
static int fresh_base;
static uint64_t fresh_ok(void) { fflush(stdout); return t_fail != fresh_base ? 1 : FRESH_OK; }
#define CHECK_FRESH(body) do { fresh_base = t_fail; CHECK(in_fresh_process(body) == FRESH_OK); } while (0)

static void put_note(uint32_t k, uint32_t i, uint8_t note)
{
    uint8_t *b = preview_buffer();
    memset(b, 0, 12);
    b[0] = note; b[4] = 1; b[5] = 0; b[7] = 100;   /* step_t: note[0], n 1, time ST_NOTE, vel 100 */
    preview_step(k, i);
}
static void put_hit(uint32_t i, uint32_t lane)
{
    uint8_t *b = preview_buffer();
    memset(b, 0, 12);
    b[lane / 8] = (uint8_t)(1u << (lane % 8));       /* dstep_t: on[lane / 8] bit lane % 8 */
    preview_step(3, i);
}
static void block(void)
{
    int16_t b[CORE_FRAMES * 2];
    core_render(b);
}
static void fresh_song(void)                        /* a new project at 120 BPM: a bar is 2 s */
{
    core_init();
    core_new_project();
    block();
    core_set_global(SL_G_BPM, 120);
}

static uint64_t store_then_used_body(void)
{
    fresh_song();
    CHECK(!core_section_used(0) && !core_section_used(1));
    CHECK(core_live_sec() == -1 && core_next_sec() == -1);
    put_note(0, 0, 48);
    core_section_store(1);
    CHECK(core_section_used(1));
    CHECK(!core_section_used(0) && !core_section_used(2) && !core_section_used(3));
    CHECK(core_live_sec() == 1);                    /* section_store: the section playing is the one stored */
    return fresh_ok();
}
static void test_store_then_used(void) { CHECK_FRESH(store_then_used_body); }

static uint64_t load_section_body(void)
{
    fresh_song();
    put_note(0, 0, 48); put_note(0, 6, 51);
    uint32_t a = core_track_digest(0);
    core_section_store(0);
    put_note(0, 0, 60);
    core_set_param(0, SL_P_SLEN, 8);
    CHECK(core_track_digest(0) != a);
    core_section_load(0);
    block();
    CHECK(core_track_digest(0) == a);
    CHECK(core_param(0, SL_P_SLEN) == 16);
    CHECK(core_live_sec() == 0 && !core_playing());
    return fresh_ok();
}
static void test_load_section_replaces_loop(void) { CHECK_FRESH(load_section_body); }

/* A and B, the order A 1 bar, B 1 bar, song mode, play: B on the bar, the song's end on the next one, and the loop
 * made before PLAY back (arranger_scene.c song_restore). SLOOP's song_audio_test: the change and the stop each in
 * the block that starts on the bar. In song mode SLOOP shows the entry playing (arrangement_clock), not live_sec
 * (ui_layers.c:1012 "playing" needs the clock stopped): the section playing is the entry's. */
#define BAR (CORE_RATE * 2u)
static uint64_t song_mode_body(void)
{
    arr_config_t order;
    uint8_t entry = 0xFF, bar = 0xFF;
    uint32_t frame, at_change = 0, at_stop = 0, da, db, dl;
    fresh_song();
    put_note(0, 0, 48); put_hit(0, 0);
    da = core_track_digest(0);
    core_section_store(0);
    put_note(0, 0, 55); put_note(0, 8, 60);
    db = core_track_digest(0);
    core_section_store(1);
    put_note(0, 0, 40); put_note(0, 8, 41); put_note(0, 12, 43);
    dl = core_track_digest(0);
    CHECK(da != db && db != dl && da != dl);

    memset(&order, 0, sizeof order);
    order.count = 2;
    order.entry[0].scene = 0; order.entry[0].bars = 1;
    order.entry[1].scene = 1; order.entry[1].bars = 1;
    core_set_song(&order);
    CHECK(core_song()->count == 2 && core_song()->entry[1].scene == 1 && core_song()->entry[1].bars == 1);
    CHECK(!core_song_mode());
    core_set_song_mode(1);
    CHECK(core_song_mode() == 1);
    CHECK(core_song_pos(&entry, &bar) == 0);        /* stopped: the clock does not run */

    core_play(1);
    for (frame = 0; frame < BAR * 3u; frame += CORE_FRAMES) {
        block();
        if (frame == 0) {
            CHECK(core_playing() && core_song_pos(&entry, &bar) == 1 && entry == 0 && bar == 0);
            CHECK(core_track_digest(0) == da);      /* section A over the tracks */
        }
        if (core_playing() && core_song_pos(&entry, &bar) && entry == 1 && !at_change) {
            at_change = frame;
            CHECK(core_song()->entry[entry].scene == 1);
            CHECK(core_track_digest(0) == db);      /* B playing */
        }
        if (!core_playing() && !at_stop) at_stop = frame;
    }
    printf("song: B at %u, stop at %u (a bar is %u)\n", at_change, at_stop, BAR);
    CHECK(at_change >= BAR && at_change < BAR + CORE_FRAMES);
    CHECK(at_stop >= 2u * BAR && at_stop < 2u * BAR + CORE_FRAMES);
    CHECK(!core_playing() && core_song_pos(&entry, &bar) == 0);
    CHECK(core_track_digest(0) == dl);              /* the loop is back */
    CHECK(core_song_mode() == 1);                   /* song mode stays on */
    return fresh_ok();
}
static void test_song_mode_plays_order(void) { CHECK_FRESH(song_mode_body); }

/* One fixed loop for 2 s. The hash was recorded from the build before FELUCCA_ARRANGER (b006637, Apple clang,
 * -O2 -ffp-contract=off): the flag must not change what a loop sounds like. */
#define LOOP_HASH_BEFORE_FLAG 0x2f1c7a6ee003d974ULL
static uint64_t loop_hash(void)
{
    uint64_t h = 1469598103934665603ULL;
    int16_t b[CORE_FRAMES * 2];
    core_init();
    core_new_project();
    core_render(b);
    core_set_global(SL_G_BPM, 120);
    for (uint32_t i = 0; i < 16; i += 4) put_note(0, i, (uint8_t)(36 + i));
    put_note(1, 0, 60); put_note(1, 8, 67);
    for (uint32_t i = 0; i < 16; i += 2) put_hit(i, i % 8 ? 2 : 0);
    core_play(1);
    for (uint32_t n = 0; n < CORE_RATE * 2; n += CORE_FRAMES) {
        core_render(b);
        for (int j = 0; j < CORE_FRAMES * 2; j++) { h ^= (uint16_t)b[j]; h *= 1099511628211ULL; }
    }
    return h;
}
static void test_digest_unchanged_loop_mode(void)
{
    uint64_t h = in_fresh_process(loop_hash);
    printf("loop hash %016llx\n", (unsigned long long)h);
    CHECK(h == LOOP_HASH_BEFORE_FLAG);
}

int main(void)
{
    RUN(test_store_then_used);
    RUN(test_load_section_replaces_loop);
    RUN(test_song_mode_plays_order);
    RUN(test_digest_unchanged_loop_mode);
    T_DONE();
}
