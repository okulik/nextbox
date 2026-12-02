/* SPDX-License-Identifier: GPL-3.0-only */
/* Built from SLOOP (isod89) firmware/host/preview.c, included below. */
#include <stdint.h>
#include <string.h>
#define __attribute__(x)
#include "../../third_party/sloop-fm1/firmware/host/preview.c"
#include "sloop_core.h"

_Static_assert(CORE_FRAMES == CTL, "CORE_FRAMES must equal SLOOP CTL");
_Static_assert(CORE_RATE == FS, "CORE_RATE must equal SLOOP FS");

/* NOTE: preview_init() assumes process-fresh statics. Effects buffers (reverb/delay tails) and voices are not
 * reset, so a second core_init in the same process can render differently once presets with sends are loaded.
 * nextboxd calls it once per process; tests that compare renders run each in a fresh forked process. */
void core_init(void) { preview_init(); }

void core_render(int16_t out[CORE_FRAMES * 2])
{
    fm6_poll();
    mix_block(block, CTL);
    for (uint32_t i = 0; i < CTL * 2; i++) out[i] = (int16_t)clamp(block[i], -32768, 32767);
}

/* Select engine and LOAD the preset's sound, as the device UI does (ui.c apply_preset_to, which is UI code and not
 * reachable headless; mirrored here and in SLOOP's tests/hostsim.c host_preset_req): the rest of the sound to its
 * defaults, then the preset's engine params, envelope, filter env, trim, voice mode, sends, arp and extras.
 * No pattern or mix parameters (param_kept), and no arpeggiator carry-over (a fresh load). */
static int core_param_kept(uint32_t i)
{
    return i == P_LEVEL || i == P_PAN || i == P_MUTE || (i >= P_SLEN && i <= P_SGATE) ||
           (i >= P_ROOT && i <= P_QUANT) || i == P_CHORD || i == P_TFLT || i == P_STRUM || i == P_VLEAD;
}
void core_track(uint32_t k, uint32_t engine, uint32_t preset)
{
    static const uint8_t FX_DEF[4] = {0, 24, 28, 36};
    if (k >= NPART || engine >= NENGINES) return;
    const engine_t *e = ENGINES[engine];
    uint32_t pi = e->npresets ? preset % e->npresets : 0, i;
    preview_track(k, engine, pi);                  /* eng_req, preset, and the fade of the old sound */
    if (!e->npresets) return;
    track_t *t = &trk[k];
    const preset_t *pr = &e->presets[pi];
    t->user = 0;
    for (i = 0; i < P_E0; i++)
        if (!core_param_kept(i)) t->p[i] = TP[i].def;
    for (i = 0; i < 8u; i++) t->p[P_E0 + i] = (int16_t)pr->e[i];
    t->p[P_ATK] = pr->env[0]; t->p[P_DEC] = pr->env[1]; t->p[P_SUS] = pr->env[2]; t->p[P_REL] = pr->env[3];
    t->p[P_ED_FLT] = pr->fenv;
    t->p[P_ED_FX] = preset_trim(engine, pi);
    t->p[P_VOICE] = pr->mono ? V_LEGATO : V_POLY;
    for (i = 0; i < 4u; i++) {
        t->p[P_DIST + i] = (int16_t)(pr->fx[i] ? pr->fx[i] - 1 : FX_DEF[i]);
        t->p[P_AMODE + i] = (int16_t)(pr->arp[i] ? pr->arp[i] - 1 : TP[P_AMODE + i].def);
    }
    preset_extras(t->p, pr);
    fm6_track_loaded(t);
}
/* test hook: 1 if track k's engine params, envelope and filter env equal the engine's preset table entry */
int core_track_has_preset(uint32_t k, uint32_t engine, uint32_t preset)
{
    if (k >= NPART || engine >= NENGINES || !ENGINES[engine]->npresets) return 0;
    const preset_t *pr = &ENGINES[engine]->presets[preset % ENGINES[engine]->npresets];
    const track_t *t = &trk[k];
    for (int i = 0; i < 8; i++) if (t->p[P_E0 + i] != (int16_t)pr->e[i]) return 0;
    return t->p[P_ATK] == pr->env[0] && t->p[P_DEC] == pr->env[1] && t->p[P_SUS] == pr->env[2] &&
           t->p[P_REL] == pr->env[3] && t->p[P_ED_FLT] == pr->fenv && t->eng_req == engine &&
           t->preset == preset % ENGINES[engine]->npresets;
}

void core_poly_sustain(uint32_t k)
{
    preview_param(k, P_VOICE, V_POLY);
    preview_param(k, P_SUS, 127);
    preview_param(k, P_AMODE, 0);
}
void core_note(uint32_t k, uint32_t note, uint32_t on) { preview_note(k, note, on); }
void core_hit(uint32_t kit, uint32_t lane, uint32_t velocity) { preview_hit(kit, lane, velocity); }
/* The drum track as SLOOP regress's CPU mixes play it (tests/regress.c cpu_drums): drum_on straight on the track's
 * own kit. regress forks each job from a process that never touched the DSP state, so its drum track's P_E0 is 0:
 * kit 0, ACOUSTIC (the GM sample kit), not the device's power-on 808 (main.c DRUM_DEFAULT_KIT). */
void core_drum_kit(uint32_t kit) { preview_param(TRK_DRUM, P_E0, (int32_t)kit); }
void core_drum(uint32_t note, uint32_t velocity)
{
    if (note <= 127) drum_on(note, (uint32_t)clamp((int32_t)velocity, 1, 127));
}
void core_level(uint32_t k, uint32_t level) { if (k < NPART) preview_param(k, P_LEVEL, (int32_t)level); }
void core_mute(uint32_t k, uint32_t on) { if (k < NTRK) preview_param(k, P_MUTE, on ? 1 : 0); }
void core_play(uint32_t on) { preview_play(on); }
void core_panic(void) { preview_panic(); }

uint32_t core_engine_id(const char *name)
{
    for (uint32_t i = 0; i < NENGINES; i++)
        if (strcmp(ENGINES[i]->name, name) == 0) return i;
    return UINT32_MAX;
}

int core_parse_preset(const char *spec, uint32_t *engine, uint32_t *preset)
{
    const char *colon = strchr(spec, ':');
    char name[16];
    if (!colon || colon == spec || (size_t)(colon - spec) >= sizeof name || !colon[1]) return -1;
    memcpy(name, spec, (size_t)(colon - spec));
    name[colon - spec] = 0;
    uint32_t e = core_engine_id(name), p = 0;
    if (e == UINT32_MAX) return -1;
    for (const char *c = colon + 1; *c; c++) {
        if (*c < '0' || *c > '9' || p > 1000) return -1;
        p = p * 10 + (uint32_t)(*c - '0');
    }
    if (p >= ENGINES[e]->npresets) return -1;
    *engine = e; *preset = p;
    return 0;
}
