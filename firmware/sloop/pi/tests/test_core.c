/* SPDX-License-Identifier: GPL-3.0-only */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "fresh.h"
#include "../src/sloop_core.h"

static uint32_t max_abs(const int16_t *b, int n, uint32_t peak)
{
    for (int i = 0; i < n; i++) {
        uint32_t a = b[i] < 0 ? (uint32_t)(-(int32_t)b[i]) : (uint32_t)b[i];
        if (a > peak) peak = a;
    }
    return peak;
}
static void render_frames(uint32_t frames)
{
    int16_t b[CORE_FRAMES * 2];
    for (uint32_t i = 0; i < frames; i += CORE_FRAMES) core_render(b);
}
static uint32_t peak_over_frames(uint32_t frames)
{
    int16_t b[CORE_FRAMES * 2]; uint32_t peak = 0;
    for (uint32_t i = 0; i < frames; i += CORE_FRAMES) {
        core_render(b);
        peak = max_abs(b, CORE_FRAMES * 2, peak);
    }
    return peak;
}

/* core_track, then one block: a preset of another voice mode sets panic_req, which the next audio tick takes and
 * which would release a note started before it. SLOOP's tests/hostsim.c plays its note a block after the switch too. */
static void load(uint32_t k, uint32_t engine, uint32_t preset)
{
    int16_t b[CORE_FRAMES * 2];
    core_track(k, engine, preset);
    core_render(b);
}

static void silent_after_init(void)
{
    core_init();
    int16_t b[64]; uint32_t peak = 0;
    for (int i = 0; i < 100; i++) { core_render(b); peak = max_abs(b, 64, peak); }
    CHECK(peak == 0);
}
static void note_sounds_then_releases(void)     /* ANALOG preset 0, note 48 */
{
    core_init(); load(0, core_engine_id("ANALOG"), 0); core_note(0, 48, 1);
    CHECK(peak_over_frames(44100 / 2) > 250);   /* SLOOP regress LIM_PEAK_MIN */
    core_note(0, 48, 0);
    render_frames(44100 * 12);                  /* SLOOP's FREE_CAP_S */
    CHECK(peak_over_frames(44100 / 4) <= 6);    /* SLOOP's LIM_TAIL */
}
static uint64_t render_phrase_hash(void)
{
    static const uint32_t notes[3] = { 48, 55, 60 };
    uint64_t h = 1469598103934665603ULL;
    int16_t b[CORE_FRAMES * 2];
    core_init(); load(0, core_engine_id("ANALOG"), 0);
    for (int n = 0; n < 3; n++) {
        core_note(0, notes[n], 1);
        for (uint32_t i = 0; i < CORE_RATE / 2; i += CORE_FRAMES) {
            core_render(b);
            for (int j = 0; j < CORE_FRAMES * 2; j++) {
                h ^= (uint8_t)(b[j] & 0xFF); h *= 1099511628211ULL;
                h ^= (uint8_t)((uint16_t)b[j] >> 8); h *= 1099511628211ULL;
            }
        }
        core_note(0, notes[n], 0);
    }
    for (uint32_t i = 0; i < CORE_RATE * 2; i += CORE_FRAMES) {
        core_render(b);
        for (int j = 0; j < CORE_FRAMES * 2; j++) {
            h ^= (uint8_t)(b[j] & 0xFF); h *= 1099511628211ULL;
            h ^= (uint8_t)((uint16_t)b[j] >> 8); h *= 1099511628211ULL;
        }
    }
    return h;
}
static void deterministic(void)
{
    uint64_t a = in_fresh_process(render_phrase_hash), b = in_fresh_process(render_phrase_hash);
    printf("phrase hash %016llx\n", (unsigned long long)a);
    CHECK(a == b);
}
static void unknown_engine(void)
{
    CHECK(core_engine_id("NOPE") == UINT32_MAX);
    CHECK(core_engine_id("FM6") != UINT32_MAX);
}

static void track_loads_preset_params(void)
{
    uint32_t trio = core_engine_id("TRIO"), fm6 = core_engine_id("FM6");
    core_init();
    core_track(2, trio, 3);
    CHECK(core_track_has_preset(2, trio, 3));
    CHECK(!core_track_has_preset(2, trio, 0));       /* presets differ, so this check can fail */
    core_track(0, fm6, 5);
    CHECK(core_track_has_preset(0, fm6, 5));
}
static uint64_t hash_engine_preset(const char *eng, uint32_t preset)
{
    uint64_t h = 1469598103934665603ULL;
    int16_t b[CORE_FRAMES * 2];
    core_init(); load(0, core_engine_id(eng), preset); core_note(0, 48, 1);
    for (uint32_t i = 0; i < CORE_RATE; i += CORE_FRAMES) {
        core_render(b);
        for (int j = 0; j < CORE_FRAMES * 2; j++) { h ^= (uint16_t)b[j]; h *= 1099511628211ULL; }
    }
    return h;
}
static uint64_t h_trio0(void) { return hash_engine_preset("TRIO", 0); }
static uint64_t h_trio3(void) { return hash_engine_preset("TRIO", 3); }
static uint64_t h_fm6_0(void) { return hash_engine_preset("FM6", 0); }
static uint64_t h_fm6_5(void) { return hash_engine_preset("FM6", 5); }
static void parse_preset(void)                    /* nextboxd --preset ENGINE:N (Task 13: ANALOG:10 TRAP PLUCK) */
{
    uint32_t e = 0, p = 0;
    CHECK(core_parse_preset("ANALOG:10", &e, &p) == 0);
    CHECK(e == core_engine_id("ANALOG") && p == 10);
    core_init(); core_track(0, e, p);
    CHECK(core_track_has_preset(0, e, 10));
    CHECK(core_parse_preset("FM6:0", &e, &p) == 0 && e == core_engine_id("FM6") && p == 0);
    CHECK(core_parse_preset("ANALOG", &e, &p) < 0);
    CHECK(core_parse_preset("NOPE:1", &e, &p) < 0);
    CHECK(core_parse_preset("ANALOG:", &e, &p) < 0);
    CHECK(core_parse_preset("ANALOG:1x", &e, &p) < 0);
    CHECK(core_parse_preset("ANALOG:999", &e, &p) < 0);   /* past the engine presets */
}

static void presets_sound_different(void)
{
    CHECK(in_fresh_process(h_trio0) != in_fresh_process(h_trio3));
    CHECK(in_fresh_process(h_fm6_0) != in_fresh_process(h_fm6_5));
    CHECK(in_fresh_process(h_trio3) == in_fresh_process(h_trio3));
}

/* ---- Task 9: the headless new project, the voice-change panic, the drum guard, the getters ---- */
/* SLOOP core.h enum values (G_BPM, P_LEVEL); T10's generated sloop_ids.h carries them as SL_* for the app */
#define G_BPM   0u
#define P_LEVEL 0u
/* SLOOP firmware/host/preview.c: the step a preview_step writes is read from its transfer buffer */
uint8_t *preview_buffer(void);
void     preview_step(uint32_t k, uint32_t i);

/* A body run in a fresh process (SLOOP keeps global state): its CHECKs print in the child, which reports FRESH_OK
 * only when none of its own failed (the fork copies t_fail; in_fresh_process gives 0 for a child that crashed). */
#define FRESH_OK 0x600dULL
static int fresh_base;
static uint64_t fresh_ok(void) { fflush(stdout); return t_fail != fresh_base ? 1 : FRESH_OK; }
#define CHECK_FRESH(body) do { fresh_base = t_fail; CHECK(in_fresh_process(body) == FRESH_OK); } while (0)

static uint64_t new_project_defaults_body(void)
{
    static const uint32_t def[3][2] = {{0, 0}, {1, 0}, {4, 5}};
    static const char *const name[3] = {"808 BOOM", "RHODES", "LOFI FLUTE"};
    core_init();
    core_new_project();
    for (uint32_t k = 0; k < 3; k++) {
        CHECK(core_track_engine(k) == def[k][0] && core_track_preset(k) == def[k][1]);
        CHECK(core_track_has_preset(k, def[k][0], def[k][1]));
        CHECK(strcmp(core_preset_name(core_track_engine(k), core_track_preset(k)), name[k]) == 0);
    }
    CHECK(strcmp(core_kit_name(core_drum_kit_get()), "808") == 0);
    CHECK(strcmp(core_kit_style(core_drum_kit_get()), "HIP HOP") == 0);   /* the DRUMS title (gen_ids) */
    CHECK(strcmp(core_lane_short(1), "kick2") == 0 && core_lane_short(16)[0] == 0);
    CHECK(core_global(G_BPM) == 90);
    CHECK(!core_playing() && core_solo() == 0);
    return fresh_ok();
}
static void test_new_project_defaults(void) { CHECK_FRESH(new_project_defaults_body); }

static uint64_t digest_new_project_only(void) { core_init(); core_new_project(); return core_state_digest(); }
static uint64_t digest_after_edits_then_new(void)
{
    uint8_t *b = preview_buffer();
    core_init();
    core_new_project();
    uint64_t clean = core_state_digest();
    core_note(0, 48, 1); core_note(3, 36, 1);
    core_set_global(G_BPM, 140);
    core_track(2, core_engine_id("FM6"), 3);
    core_set_param(1, P_LEVEL, 10);
    core_drum_kit(0);
    core_select(1, 1);
    memset(b, 0, 12); b[0] = 60; b[4] = 1; b[7] = 100;    /* step_t: note[0] 60, n 1, time ST_NOTE, vel 100 */
    preview_step(1, 7);
    render_frames(CORE_FRAMES * 4);
    core_note(0, 48, 0);
    if (core_state_digest() == clean || core_global(G_BPM) != 140 || core_param(1, P_LEVEL) != 10) return 0;
    core_new_project();
    return core_state_digest();
}
static void test_new_project_resets(void)
{
    uint64_t fresh = in_fresh_process(digest_new_project_only), edited = in_fresh_process(digest_after_edits_then_new);
    printf("state digest %08llx\n", (unsigned long long)fresh);
    CHECK(fresh != 0);
    CHECK(edited == fresh);
}

static uint64_t voice_change_body(void)
{
    uint32_t digital = core_engine_id("DIGITAL"), analog = core_engine_id("ANALOG");
    core_init();
    core_track(0, digital, 0);                      /* RHODES: POLY */
    render_frames(CORE_FRAMES);                     /* the audio tick takes panic_req */
    CHECK(!(core_panic_req() & 1u));
    core_track(0, digital, 1);                      /* DX RHODES: POLY again, no panic */
    CHECK(!(core_panic_req() & 1u));
    core_track(0, analog, 0);                       /* 808 BOOM: MONO (LEGATO) */
    CHECK(core_panic_req() & 1u);
    CHECK(!(core_panic_req() & ~1u));
    return fresh_ok();
}
static void test_track_voice_change_panics(void) { CHECK_FRESH(voice_change_body); }

static uint64_t drum_guard_body(void)
{
    core_init();
    core_new_project();
    uint32_t d = core_state_digest(), kit = core_drum_kit_get();
    core_track(3, 0, 0);
    CHECK(core_state_digest() == d);
    CHECK(core_drum_kit_get() == kit);
    return fresh_ok();
}
static void test_track_drum_guard(void) { CHECK_FRESH(drum_guard_body); }

static uint64_t lane_notes_body(void)
{
    core_init();
    core_new_project();
    for (uint32_t l = 0; l < 16; l++) {
        uint32_t n = core_lane_note(l);
        core_note(3, n, 1);
        CHECK(core_midi_drum_lane(n) == l);
        core_note(3, n, 0);
    }
    return fresh_ok();
}
static void test_lane_notes_round_trip(void) { CHECK_FRESH(lane_notes_body); }

static uint64_t steps_body(void)
{
    uint8_t occ[8], *b = preview_buffer();
    core_init();
    core_new_project();
    for (uint32_t k = 0; k < 4; k++) {
        core_steps(k, occ);
        for (int i = 0; i < 8; i++) CHECK(occ[i] == 0);
    }
    memset(b, 0, 12); b[0] = 60; b[4] = 1; b[7] = 100;    /* step_t: note[0] 60, n 1, time ST_NOTE, vel 100 */
    preview_step(0, 5);
    core_steps(0, occ);
    CHECK(occ[0] == 1u << 5);
    for (int i = 1; i < 8; i++) CHECK(occ[i] == 0);
    memset(b, 0, 12); b[1] = 0x80;                        /* dstep_t: lane 15 on */
    preview_step(3, 63);
    core_steps(3, occ);
    CHECK(occ[7] == 0x80);
    for (int i = 0; i < 7; i++) CHECK(occ[i] == 0);
    return fresh_ok();
}
static void test_steps(void) { CHECK_FRESH(steps_body); }

static uint64_t set_global_clamps_body(void)
{
    int32_t min = 0, max = 0, def = 0;
    core_init();
    core_global_desc(G_BPM, &min, &max, &def);
    CHECK(min == 40 && max == 240 && def == 90);
    core_set_global(G_BPM, 9999);
    CHECK(core_global(G_BPM) == max);
    core_set_global(G_BPM, -5);
    CHECK(core_global(G_BPM) == min);
    core_param_desc(P_LEVEL, &min, &max, &def);
    CHECK(min == 0 && max == 127 && def == 104);
    core_set_param(0, P_LEVEL, 500);
    CHECK(core_param(0, P_LEVEL) == max);
    return fresh_ok();
}
static void test_set_global_clamps(void) { CHECK_FRESH(set_global_clamps_body); }

/* REC_LAT: a note played "late" lands on the step the player heard it in. At 120 BPM in 1/16 a step is about 5512
 * samples; a note LAT_PLAY samples past the middle of a step is past the middle by more than 320 (REC_LAT as
 * built) and by less than 512, so it goes to the NEXT step when REC_LAT is 320 and stays in the playing one when
 * SLOOP_REC_LAT=512 or 1024. SLOOP_REC_LAT is the build's value (module.mk passes it). */
#ifndef SLOOP_REC_LAT
#define SLOOP_REC_LAT 320
#endif
#define LAT_PLAY 416
static int32_t pos_after(int32_t from, uint32_t *frames)    /* render until core_pos != from; frames counted */
{
    int16_t b[CORE_FRAMES * 2];
    for (int i = 0; i < 2000; i++) {
        core_render(b);
        *frames += CORE_FRAMES;
        if (core_pos(0) != from) break;
    }
    return core_pos(0);
}
static uint64_t rec_late_body(void)      /* 1 + the step the note went into minus the step playing, or 0 */
{
    uint32_t n = 0, step_len;
    int32_t p;
    int16_t b[CORE_FRAMES * 2];
    uint8_t occ[8];
    core_init();
    core_set_global(G_BPM, 120);
    core_rec(0);
    core_play(1);
    core_render(b);
    p = core_pos(0);
    if (p < 0) return 0;
    p = pos_after(p, &n);               /* a step boundary */
    n = 0;
    p = pos_after(p, &n);               /* the next one: n frames is the step */
    step_len = n;
    p = pos_after(p, &n);               /* another boundary: the note goes LAT_PLAY past the middle of this step */
    for (uint32_t i = 0; i < (step_len / 2 + LAT_PLAY) / CORE_FRAMES; i++) { core_render(b); }
    if (core_pos(0) != p) return 0;
    core_note(0, 60, 1);
    core_steps(0, occ);
    for (int j = 0; j < 16; j++)
        if (occ[j / 8] >> (j % 8) & 1) return 1u + (uint64_t)(((j - p) + 16) % 16);
    return 0;
}
static void test_rec_lat(void)
{
    uint64_t r = in_fresh_process(rec_late_body);
    printf("rec_lat %d: a note %d samples past the middle of the step went into the %s\n", SLOOP_REC_LAT, LAT_PLAY,
           r == 2 ? "next step" : r == 1 ? "playing step" : "?");
    CHECK(r == (SLOOP_REC_LAT < LAT_PLAY ? 2u : 1u));
}

int main(void)
{
    RUN(silent_after_init);
    RUN(note_sounds_then_releases);
    RUN(deterministic);
    RUN(unknown_engine);
    RUN(track_loads_preset_params);
    RUN(presets_sound_different);
    RUN(parse_preset);
    RUN(test_new_project_defaults);
    RUN(test_new_project_resets);
    RUN(test_track_voice_change_panics);
    RUN(test_track_drum_guard);
    RUN(test_lane_notes_round_trip);
    RUN(test_steps);
    RUN(test_set_global_clamps);
    RUN(test_rec_lat);
    T_DONE();
}
