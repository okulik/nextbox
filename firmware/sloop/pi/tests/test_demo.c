/* SPDX-License-Identifier: GPL-3.0-only */
/* nextboxd --demo (spike 1b): the drums must be there, be SLOOP regress's, and be heard over the synth parts. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include "t.h"
#include "fresh.h"
#include "../src/demo.h"
#include "../src/sloop_core.h"

#define PEAK_MIN 250                      /* SLOOP regress LIM_PEAK_MIN */
#define BLOCKS_2S (2 * CORE_RATE / CORE_FRAMES)   /* 2756 blocks: 88,192 frames, just under the first chord change */

static uint32_t peak_of(const int16_t *b, size_t n)
{
    uint32_t p = 0;
    for (size_t i = 0; i < n; i++) { uint32_t a = (uint32_t)(b[i] < 0 ? -(int32_t)b[i] : b[i]); if (a > p) p = a; }
    return p;
}

/* one drum note alone on the ACOUSTIC kit, nothing else playing */
static uint32_t g_note;
static void render_drum_alone(int16_t *out, size_t n)
{
    core_init();
    core_drum_kit(0);
    core_drum(g_note, 100);
    for (size_t i = 0; i + CORE_FRAMES * 2 <= n; i += CORE_FRAMES * 2) core_render(out + i);
}
static void drum_hits_alone_sound(void)
{
    static const uint32_t notes[3] = { 36, 38, 42 };     /* the notes regress's cpu_drums plays */
    static int16_t b[CORE_RATE / 2 * 2];
    for (int i = 0; i < 3; i++) {
        g_note = notes[i];
        CHECK(render_fresh(render_drum_alone, b, sizeof b / sizeof b[0]) == 0);
        uint32_t p = peak_of(b, sizeof b / sizeof b[0]);
        if (p <= PEAK_MIN) printf("  note %u peak %u\n", notes[i], p);
        CHECK(p > PEAK_MIN);
    }
}

/* the demo for n samples, with tracks muted: bit 0..2 the synth parts, bit 3 the drums */
static unsigned g_mute;
static void render_demo(int16_t *out, size_t n)
{
    static stats_t st;
    demo_t d;
    int16_t settle[CORE_FRAMES * 2];
    core_init();
    for (uint32_t k = 0; k < 4; k++) if (g_mute >> k & 1) core_mute(k, 1);
    for (int i = 0; i < 64; i++) core_render(settle);   /* a mute glides in over a block: let it land first */
    if (demo_init(&d, &st) < 0) return;
    for (size_t i = 0; i + CORE_FRAMES * 2 <= n; i += CORE_FRAMES * 2) { demo_tick(&d); core_render(out + i); }
}
static void demo_drums_with_synths_muted(void)
{
    static int16_t b[BLOCKS_2S * CORE_FRAMES * 2];
    size_t n = sizeof b / sizeof b[0];
    g_mute = 7;
    CHECK(render_fresh(render_demo, b, n) == 0);
    uint32_t drums = peak_of(b, n);
    g_mute = 15;                                         /* control: the peak above is the drums, not a leak */
    CHECK(render_fresh(render_demo, b, n) == 0);
    uint32_t none = peak_of(b, n);
    printf("  synths muted: peak %u; all muted: peak %u\n", drums, none);
    CHECK(drums > PEAK_MIN);
    CHECK(none <= 6);                                    /* SLOOP's LIM_TAIL */
}

/* regress's cpu_drums: one hit every 16th at 120 BPM (FS / 8 frames, on the block it falls in) */
static uint64_t demo_events_2s(void)
{
    static stats_t st;
    demo_t d;
    core_init();
    if (demo_init(&d, &st) < 0) return 0;
    for (int i = 0; i < BLOCKS_2S; i++) demo_tick(&d);
    return st.events;
}
static void demo_drum_schedule_is_regress(void)
{
    uint64_t ev = in_fresh_process(demo_events_2s);
    printf("  events in 2 s: %llu (24 notes + 16 hits)\n", (unsigned long long)ev);
    CHECK(ev == 24 + 16);
}

/* Heard over the synths: the drums' part of the real mix (the full demo minus the demo with the drums muted, so the
 * master limiter's squeeze counts) above 150 Hz (what small speakers play) must be within 6 dB of the synth parts. */
static double rms_hp150(const int16_t *a, const int16_t *b, size_t n)   /* of a - b (b may be NULL), mono */
{
    const double k = exp(-2.0 * M_PI * 150.0 / CORE_RATE);
    double l1 = 0, l2 = 0, sum = 0;
    for (size_t i = 0; i + 1 < n; i += 2) {
        double x = (a[i] + a[i + 1]) / 2.0 - (b ? (b[i] + b[i + 1]) / 2.0 : 0);
        l1 = (1 - k) * x + k * l1; l2 = (1 - k) * l1 + k * l2;
        double h = x - l2;
        sum += h * h;
    }
    return sqrt(sum / (double)(n / 2));
}
static void demo_drums_audible_in_mix(void)
{
    static int16_t full[BLOCKS_2S * 2 * CORE_FRAMES * 2], synth[BLOCKS_2S * 2 * CORE_FRAMES * 2];
    size_t n = sizeof full / sizeof full[0];
    g_mute = 0;
    CHECK(render_fresh(render_demo, full, n) == 0);
    g_mute = 8;
    CHECK(render_fresh(render_demo, synth, n) == 0);
    double s = rms_hp150(synth, NULL, n), dr = rms_hp150(full, synth, n);
    printf("  above 150 Hz: synths %.1f dBFS, drums in the mix %.1f dBFS\n",
           20 * log10(s / 32768), 20 * log10(dr / 32768));
    CHECK(s > 0 && dr >= s / 2);
}

int main(void)
{
    RUN(drum_hits_alone_sound);
    RUN(demo_drums_with_synths_muted);
    RUN(demo_drum_schedule_is_regress);
    RUN(demo_drums_audible_in_mix);
    T_DONE();
}
