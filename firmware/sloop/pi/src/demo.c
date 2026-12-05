/* SPDX-License-Identifier: GPL-3.0-only */
#include <stdio.h>
#include <string.h>
#include "demo.h"
#include "sloop_core.h"

/* --demo: SLOOP regress's cpu/mix/3parts_heavy_now_drums (tests/regress.c job_cpu), driven by the rendered
 * frame count, so it is deterministic:
 * - FM6 preset 0, GRAIN preset 0, TRIO preset 3; V_POLY, sustain 127, no arp; 8 held notes per part,
 *   NOTES[i] + 12 * part. Every 2 s the 8 notes move by a semitone offset (the chord change).
 * - the drums of regress's cpu_drums: kick, snare and hats on the 16ths at 120 BPM (a hit per FS / 8 frames, on
 *   the block it falls in), velocity 100, on the drum track's kit 0 (ACOUSTIC, the GM sample kit: what regress's
 *   untouched drum track plays).
 * One change from regress, a mix level only: the synth parts play at LEVEL SYNTH_LEVEL instead of the default 104.
 * At 104 the 24 held notes keep the master limiter (fx.c LIM_T) pressed down and the drums come out ~13 dB under
 * them above 150 Hz: inaudible. Level is a gain in the mix, so the CPU load stays regress's. */
#define SYNTH_LEVEL 64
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

int demo_init(demo_t *d, stats_t *st)
{
    memset(d, 0, sizeof *d);
    d->st = st; d->chord_len = 2ULL * CORE_RATE;
    const char *eng[3] = { "FM6", "GRAIN", "TRIO" };
    for (uint32_t k = 0; k < 3; k++) {
        uint32_t id = core_engine_id(eng[k]);
        if (id == UINT32_MAX) { fprintf(stderr, "nextboxd: unknown engine %s\n", eng[k]); return -1; }
        core_track(k, id, DEMO_PRESET[k]);
        core_poly_sustain(k);
        core_level(k, SYNTH_LEVEL);
    }
    core_drum_kit(0);
    /* One silent block before the first chord, as SLOOP tests/hostsim.c plays a note a block after a preset switch:
     * a load that changes the voice mode (and the new project the engine starts on) releases its track at the next
     * tick (panic_req), which would release the chord. */
    int16_t block[CORE_FRAMES * 2];
    core_render(block);
    demo_chord(d, 1, 0);
    d->next_chord = d->chord_len;
    return 0;
}

void demo_tick(demo_t *d)
{
    if (d->frame >= d->next_chord) {
        demo_chord(d, 0, d->chord & 3);
        d->chord++;
        demo_chord(d, 1, d->chord & 3);
        d->next_chord += d->chord_len;
    }
    /* regress cpu_drums(k) with k * CTL == frame: kick on the beat, snare on its "and", hats between */
    const uint64_t f = d->frame, sixteenth = CORE_RATE / 8, beat = CORE_RATE / 2;
    if (f % sixteenth < CORE_FRAMES) {
        core_drum(f % beat < CORE_FRAMES ? 36 : (f / sixteenth) % 4 == 2 ? 38 : 42, 100);
        d->st->events++;
    }
    d->frame += CORE_FRAMES;
}

