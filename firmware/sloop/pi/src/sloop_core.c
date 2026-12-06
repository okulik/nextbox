/* SPDX-License-Identifier: GPL-3.0-only */
/* Built from SLOOP (isod89) firmware/host/preview.c, included below. */
#include <stdint.h>
#include <string.h>
#define __attribute__(x)
#include "sloopfw/host/preview.c"   /* the generated mirror (module.mk): SLOOP's tree, REC_LAT from the build */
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
 * No pattern or mix parameters (param_kept), and no arpeggiator carry-over (a fresh load). The synth parts only:
 * the drum track (k 3) is left as it is, its kit is core_drum_kit. apply_preset_to releases the track on every load
 * (panic_req, "MONO/POLY may change"); here only when the voice mode did change. */
static int core_param_kept(uint32_t i)
{
    return i == P_LEVEL || i == P_PAN || i == P_MUTE || (i >= P_SLEN && i <= P_SGATE) ||
           (i >= P_ROOT && i <= P_QUANT) || i == P_CHORD || i == P_TFLT || i == P_STRUM || i == P_VLEAD;
}
void core_track(uint32_t k, uint32_t engine, uint32_t preset)
{
    static const uint8_t FX_DEF[4] = {0, 24, 28, 36};
    if (k >= NPART || engine >= NENGINES) return;   /* (TRK_DRUM == NPART: the drum track too) */
    const engine_t *e = ENGINES[engine];
    uint32_t pi = e->npresets ? preset % e->npresets : 0, i;
    preview_track(k, engine, pi);                  /* eng_req, preset, and the fade of the old sound */
    if (!e->npresets) return;
    track_t *t = &trk[k];
    const preset_t *pr = &e->presets[pi];
    int16_t voice = t->p[P_VOICE];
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
    preset_extras(t->p, pr);                       /* (may set the voice mode too) */
    if (t->p[P_VOICE] != voice) panic_req |= (uint8_t)(1u << k);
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

/* SLOOP's ui.c:581 TRK_DEF, the parts' power-on sounds (engine, preset): ANALOG 808 BOOM, DIGITAL RHODES,
 * SAMPLE LOFI FLUTE. ui.c is UI code, not built headless: copied. */
static const uint8_t TRK_DEF[NPART][2] = {{0, 0}, {1, 0}, {4, 5}};

/* the globals SLOOP's new project leaves alone (ui_input.c:462 project_new): the FM-1's own settings */
static int core_global_kept(uint32_t i)
{
    return i == G_SLOT || i == G_DRCH || i == G_SYNC || i == G_MIDI || i == G_ROUTE || (i >= G_CH1 && i <= G_CHOTH) ||
           i == G_BEND || i == G_FXCH || i == G_DRMAP || i == G_RMCH || i == G_CLKOUT || i == G_FXFADE;
}

/* ui_input.c:462 project_new, without its UI (undo, sync_reload, ui.force). Two differences: the steps are cleared
 * before the params (steps_clear's locks_restore writes a lock's base back into p, which would undo the defaults),
 * and every param goes to TP[].def, P_E0.. included (project_new leaves the drum track's P_E1.. as they were). */
void core_new_project(void)
{
    uint32_t i, k;
    transport_req = 2;
    panic_req = (1u << NTRK) - 1u;
    for (k = 0; k < NTRK; k++) {
        track_t *t = &trk[k];
        if (k < NPART) sound_change(t);            /* what sounds fades out with its own sound */
        steps_clear(t);
        for (i = 0; i < P_COUNT; i++) t->p[i] = TP[i].def;
    }
    for (k = 0; k < NPART; k++) core_track(k, TRK_DEF[k][0], TRK_DEF[k][1]);
    TDRUM->p[P_E0] = DRUM_DEFAULT_KIT;
    memset(drum_tune, 0, sizeof drum_tune);
    memset(drum_dec, 0, sizeof drum_dec);
    drum_mute = 0;
    for (i = 0; i < G_COUNT; i++)
        if (!core_global_kept(i)) song.g[i] = GP[i].def;
    song.solo = 0;
    song.octave = 0;
}

int32_t core_global(uint32_t id) { return id < G_COUNT ? song.g[id] : 0; }
int32_t core_param(uint32_t k, uint32_t id) { return k < NTRK && id < P_COUNT ? trk[k].p[id] : 0; }
void core_set_global(uint32_t id, int32_t v) { preview_global(id, v); }
void core_set_param(uint32_t k, uint32_t id, int32_t v) { preview_param(k, id, v); }
static void core_desc(const param_desc_t *d, int32_t *min, int32_t *max, int32_t *def)
{
    *min = d ? d->min : 0;
    *max = d ? d->max : 0;
    *def = d ? d->def : 0;
}
void core_global_desc(uint32_t id, int32_t *min, int32_t *max, int32_t *def)
{
    core_desc(id < G_COUNT ? &GP[id] : 0, min, max, def);
}
void core_param_desc(uint32_t id, int32_t *min, int32_t *max, int32_t *def)
{
    core_desc(id < P_COUNT ? &TP[id] : 0, min, max, def);
}

uint32_t core_track_engine(uint32_t k) { return k < NTRK ? trk[k].eng_req : 0; }
uint32_t core_track_preset(uint32_t k) { return k < NTRK ? trk[k].preset : 0; }
const char *core_preset_name(uint32_t engine, uint32_t preset)
{
    return engine < NENGINES && preset < ENGINES[engine]->npresets ? ENGINES[engine]->presets[preset].name : "";
}
uint32_t core_presets(uint32_t engine) { return engine < NENGINES ? ENGINES[engine]->npresets : 0; }
const char *core_engine_name(uint32_t e) { return e < NENGINES ? ENGINES[e]->name : ""; }
uint32_t core_engines(void) { return NENGINES; }
uint32_t core_kits(void) { return DRUM_KITS; }
const char *core_kit_name(uint32_t kit) { return kit < DRUM_KITS ? DRUM_KIT_NAMES[kit] : ""; }
uint32_t core_drum_kit_get(void) { return drum_kit(); }
uint32_t core_lane_note(uint32_t lane) { return lane < DRUM_LANES ? LANE_NOTE[lane] : 0; }

int32_t core_pos(uint32_t k) { return preview_position(k); }
int core_playing(void) { return song.playing != 0; }
uint32_t core_selected(void) { return song.sel; }
uint32_t core_solo(void) { return song.solo; }
void core_select(uint32_t k, uint32_t solo) { preview_select(k, solo); }
void core_rec(uint32_t k) { song.rec = k < NTRK ? (uint8_t)(1u << k) : 0; }
/* a synth step holds a note as ui.c step_on has it (a NOTE step with notes); a drum step, any lane on */
void core_steps(uint32_t k, uint8_t occ[8])
{
    memset(occ, 0, 8);
    if (k >= NTRK) return;
    for (uint32_t j = 0; j < NSTEP; j++) {
        int on = k == TRK_DRUM ? dstep_mask(&trk[k].dstep[j]) != 0
                               : trk[k].step[j].time == ST_NOTE && trk[k].step[j].n;
        if (on) occ[j / 8] |= (uint8_t)(1u << (j % 8));
    }
}

static uint32_t fnv1a(uint32_t h, const void *p, size_t n)
{
    const uint8_t *b = p;
    while (n--) { h ^= *b++; h *= 16777619u; }
    return h;
}
uint32_t core_state_digest(void)
{
    uint32_t h = 2166136261u, kit = drum_kit();
    uint16_t mute = drum_mute;
    h = fnv1a(h, song.g, sizeof song.g);
    for (uint32_t k = 0; k < NTRK; k++) h = fnv1a(h, trk[k].p, sizeof trk[k].p);
    for (uint32_t k = 0; k < NTRK; k++) h = fnv1a(h, trk[k].step, sizeof trk[k].step);
    h = fnv1a(h, &kit, sizeof kit);
    h = fnv1a(h, drum_tune, sizeof drum_tune);
    h = fnv1a(h, drum_dec, sizeof drum_dec);
    return fnv1a(h, &mute, sizeof mute);
}

uint32_t core_panic_req(void) { return panic_req; }
uint32_t core_midi_drum_lane(uint32_t note) { return midi_drum_lane(note); }
