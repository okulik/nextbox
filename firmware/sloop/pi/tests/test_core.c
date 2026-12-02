/* SPDX-License-Identifier: GPL-3.0-only */
#include <stdint.h>
#include <stdio.h>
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

static void silent_after_init(void)
{
    core_init();
    int16_t b[64]; uint32_t peak = 0;
    for (int i = 0; i < 100; i++) { core_render(b); peak = max_abs(b, 64, peak); }
    CHECK(peak == 0);
}
static void note_sounds_then_releases(void)     /* ANALOG preset 0, note 48 */
{
    core_init(); core_track(0, core_engine_id("ANALOG"), 0); core_note(0, 48, 1);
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
    core_init(); core_track(0, core_engine_id("ANALOG"), 0);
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
    core_init(); core_track(0, core_engine_id(eng), preset); core_note(0, 48, 1);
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

int main(void)
{
    RUN(silent_after_init);
    RUN(note_sounds_then_releases);
    RUN(deterministic);
    RUN(unknown_engine);
    RUN(track_loads_preset_params);
    RUN(presets_sound_different);
    RUN(parse_preset);
    T_DONE();
}
