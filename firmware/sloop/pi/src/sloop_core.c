/* SPDX-License-Identifier: GPL-3.0-only */
/* Built from SLOOP (isod89) firmware/host/preview.c, included below. */
#include <stdint.h>
#include <stdio.h>                   /* (for sloop_edit.c, before the define: glibc fortify headers need __attribute__) */
#include <string.h>
#define __attribute__(x)
#define FELUCCA_ARRANGER 1           /* song mode: sections, the quick chain, SONG REC (seq.c), as SLOOP's firmware */
#include "sloopfw/host/preview.c"   /* the generated mirror (module.mk): SLOOP's tree, REC_LAT from the build, and
                                      * arranger.c before seq.c */

/* SLOOP's ui.c:581 TRK_DEF, the parts' power-on sounds (engine, preset): ANALOG 808 BOOM, DIGITAL RHODES,
 * SAMPLE LOFI FLUTE. ui.c is UI code, not built headless: copied. */
static const uint8_t TRK_DEF[NPART][2] = {{0, 0}, {1, 0}, {4, 5}};

/* Song mode, built as SLOOP's tests/song_audio_test.c builds it: project.c's PROJ_HOST part (proj_slot[], proj_ok,
 * proj_capture, proj_apply, proj_import), then arranger_scene.c (arrangement_ready, arrangement_apply, section_bars,
 * song_backup, song_restore), with what they take from UI code: trk_def_engine (ui.c:582), and ui.force and
 * sync_reload, the FM-1's screen and editor flags (written, never read here). */
#define PROJ_HOST 1
static uint32_t trk_def_engine(uint32_t i) { return i < NPART ? TRK_DEF[i][0] : 0u; }   /* ui.c:582 */
#include "sloopfw/src/project.c"
static struct { uint8_t force; } ui;
static uint8_t sync_reload;
#include "sloopfw/src/arranger_scene.c"
static void core_project_apply(const project_t *p);   /* project.c:650 project_apply (below) */

#include <stddef.h>
#include "sloop_core.h"
#include "sloop_pattern.h"
#include "sloop_edit.c"              /* the port of SLOOP's UI logic: it needs seq.c's statics (sloop_edit.h) */
#include "sloop_keys.c"              /* the Next key events through seq.c key_down / key_up (sloop_event) */
#include "sloop_page.c"              /* the page image (proto/sloop_page.h): params.c PAGES, page_desc, param_format */

_Static_assert(CORE_FRAMES == CTL, "CORE_FRAMES must equal SLOOP CTL");
_Static_assert(CORE_RATE == FS, "CORE_RATE must equal SLOOP FS");

/* NOTE: preview_init() assumes process-fresh statics. Effects buffers (reverb/delay tails) and voices are not
 * reset, so a second core_init in the same process can render differently once presets with sends are loaded.
 * nextboxd calls it once per process; tests that compare renders run each in a fresh forked process. */
void core_init(void)
{
    preview_init();
    vol_apply();                                   /* the master level HOME's VOL gives, not preview.c's 4096 */
    arr_defaults(&arrangement);                    /* project.c:788 persist_boot: the song order SLOOP boots with */
    keys_init();                                   /* the layer and hold key bits of the key path (sloop_keys.c) */
}

void core_render(int16_t out[CORE_FRAMES * 2])
{
    ed.blocks++;                                   /* (the time of sloop_edit.c accel) */
    fm6_poll();
    mix_block(block, CTL);
    keys_block();                                  /* the key ups that waited for this block (sloop_keys.c) */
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
/* a note on part k, as a MIDI keyboard plays it (preview_note): the demo and the tests; the Next keys take the key
 * path (sloop_event) */
void core_note(uint32_t k, uint32_t note, uint32_t on)
{
    ed_pen(k, note, on);                           /* the SEQ layer pen follows the notes played (sloop_edit.c) */
    preview_note(k, note, on);
    ed_entry(k, note, on);                         /* SEQ > NOTES: the notes write the cursor step (sloop_edit.c) */
}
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
static const char *core_name(const param_desc_t *d, int32_t v)
{
    return d && d->fmt == F_ENUM && d->names && v >= d->min && v <= d->max ? d->names[v] : "";
}
const char *core_global_name(uint32_t id, int32_t v) { return core_name(id < G_COUNT ? &GP[id] : 0, v); }
const char *core_param_name(uint32_t id, int32_t v) { return core_name(id < P_COUNT ? &TP[id] : 0, v); }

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
const char *core_kit_style(uint32_t kit) { return kit < DRUM_KITS ? DRUM_KIT_STYLES[kit] : ""; }
uint32_t core_drum_kit_get(void) { return drum_kit(); }
uint32_t core_lane_note(uint32_t lane) { return lane < DRUM_LANES ? LANE_NOTE[lane] : 0; }
const char *core_lane_short(uint32_t lane) { return lane < DRUM_LANES ? LANE_SHORT[lane] : ""; }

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

/* The pattern image (proto/sloop_pattern.h): SLOOP's arrays by their track_t offsets. The image holds them as they
 * lie in memory (little-endian, so the lock values are LE), the asserts fail the build if SLOOP changes them. */
_Static_assert(sizeof(((track_t *)0)->step) == SLP_NSTEP * SLP_STEP_LEN && sizeof(step_t) == SLP_STEP_LEN, "SLP_STEPS");
_Static_assert(sizeof(((track_t *)0)->micro) == SLP_NSTEP, "SLP_MICRO");
_Static_assert(sizeof(plock_t) == 4 && offsetof(plock_t, step) == 0 && offsetof(plock_t, param) == 1 &&
               offsetof(plock_t, val) == 2 && sizeof(((track_t *)0)->lock) == SLP_NLOCK * 4 && NLOCK == SLP_NLOCK &&
               LOCK_FREE == SLP_LOCK_FREE, "SLP_LOCKS");
_Static_assert(sizeof(((track_t *)0)->fill) == 16, "SLP_FILL");
_Static_assert(NSTEP == SLP_NSTEP && DRUM_LANES == 16, "SLP sizes");
_Static_assert(SLP_STEPS == SLP_HDR_LEN && SLP_MICRO == SLP_STEPS + SLP_NSTEP * SLP_STEP_LEN &&
               SLP_LOCKS == SLP_MICRO + SLP_NSTEP && SLP_FILL == SLP_LOCKS + SLP_NLOCK * 4 &&
               SLP_TUNE == SLP_FILL + 16 && SLP_DECAY == SLP_TUNE + 16 && SLP_IMAGE_LEN == SLP_DECAY + 16 &&
               SLP_IMAGE_LEN <= SLP_IMAGE_MAX, "SLP offsets");
_Static_assert(sizeof(drum_tune) == 16 && sizeof(drum_dec) == 16 && sizeof(drum_mute) == 2, "SLP drum values");
_Static_assert(__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__, "the image copies i16 values as they lie");
_Static_assert(offsetof(step_t, note) == SLP_S_NOTE && offsetof(step_t, n) == SLP_S_N &&
               offsetof(step_t, time) == SLP_S_TIME && offsetof(step_t, flags) == SLP_S_FLAGS &&
               offsetof(step_t, vel) == SLP_S_VEL && offsetof(step_t, lvl) == SLP_S_LVL &&
               offsetof(step_t, rat) == SLP_S_RAT, "SLP step_t");
_Static_assert(offsetof(dstep_t, on) == SLP_D_ON && offsetof(dstep_t, lvl) == SLP_D_LVL &&
               offsetof(dstep_t, rat) == SLP_D_RAT, "SLP dstep_t");

uint16_t core_pattern_image(uint32_t k, uint8_t *buf, uint16_t max)
{
    if (k >= NTRK || max < SLP_IMAGE_LEN) return 0;
    const track_t *t = &trk[k];
    int drums = k == TRK_DRUM;
    uint32_t last = 0;
    memset(buf, 0, SLP_IMAGE_LEN);
    buf[SLP_TRACK] = (uint8_t)k;
    buf[SLP_FLAGS] = drums ? SLP_F_DRUMS : 0;
    buf[SLP_LEN] = (uint8_t)t->p[P_SLEN];
    buf[SLP_DIV] = (uint8_t)t->p[P_SDIV];
    buf[SLP_SWING] = (uint8_t)t->p[P_SSWING];
    buf[SLP_GATE] = (uint8_t)t->p[P_SGATE];
    buf[SLP_POLY] = t->p[P_VOICE] == V_POLY;
    if (!drums)
        for (uint32_t j = 0; j < NSTEP; j++)
            if (t->step[j].time == ST_NOTE && t->step[j].n) last = t->step[j].note[0];
    buf[SLP_LASTNOTE] = (uint8_t)last;
    if (drums) {
        buf[SLP_DMUTE] = (uint8_t)(drum_mute & 0xFF);
        buf[SLP_DMUTE + 1] = (uint8_t)(drum_mute >> 8);
        memcpy(buf + SLP_TUNE, drum_tune, 16);
        memcpy(buf + SLP_DECAY, drum_dec, 16);
    }
    memcpy(buf + SLP_STEPS, t->step, sizeof t->step);
    memcpy(buf + SLP_MICRO, t->micro, sizeof t->micro);
    memcpy(buf + SLP_LOCKS, t->lock, sizeof t->lock);
    memcpy(buf + SLP_FILL, t->fill, sizeof t->fill);
    return SLP_IMAGE_LEN;
}

uint32_t core_track_digest(uint32_t k)
{
    uint8_t img[SLP_IMAGE_LEN];
    uint16_t n = core_pattern_image(k, img, sizeof img);
    return n ? fnv1a(2166136261u, img, n) : 0;
}

uint32_t core_panic_req(void) { return panic_req; }
uint32_t core_keys_down(void) { return fm1_in.notes; }
int32_t core_octave(void) { return song.octave; }
void core_live_held(uint32_t k, uint32_t held[4])
{
    if (k < NTRK) memcpy(held, live_held[k], sizeof live_held[k]);
    else memset(held, 0, sizeof live_held[0]);
}
uint32_t core_arp_notes(uint32_t k, uint32_t list[65])
{
    uint32_t cnt;
    return k < NPART ? arp_list(&trk[k], list, &cnt) : 0;
}
uint32_t core_midi_drum_lane(uint32_t note) { return midi_drum_lane(note); }
int32_t core_tflt_reso(void) { return tflt_reso(); }
uint32_t core_master_q12(void) { return song.master_q12; }
uint32_t core_hits(uint8_t note[4])
{
    uint32_t h = vis_hit;
    vis_hit = 0;
    memcpy(note, (const uint8_t *)vis_note, NTRK);
    return h;
}

/* ---------------------------------------------------------------------------------------------- song mode --- */
/* ported from project.c:650 project_apply: a project into the working one, the transport stops, everything sounding
 * is released. Without the irq calls (the audio thread is the only writer). apply_preset_to and set_engine_of are UI
 * code (ui.c): core_track stands for them, a format 1 project's parts on their engine with the default preset, and
 * proj_foreign_parts's (an engine this build lacks) on their default sound. */
static void core_project_apply(const project_t *p)
{
    uint32_t k;
    transport_req = 2;
    panic_req = (1u << NTRK) - 1u;
    drum_mute = 0;                                      /* (the live mutes: a performance's, not the project's) */
    for (k = 0; k < NTRK; k++)
        ex_off[k] = 0;                                  /* (2.7.1) MIDI EXPRESSION: full again, as after CC 121 */
    proj_apply(p, 1);
    song.sel = (uint8_t)(p->sel < NTRK ? p->sel : 0u);
    for (k = 0; k < NPART; k++)                         /* a format 1 project: the default sounds of tracks 2, 3 */
        if (p->t[k].preset == 0xFFu) {
            core_track(k, trk[k].eng_req, TRK_DEF[k][1]);
            steps_clear(&trk[k]);
        }
    for (k = 0; k < NPART; k++)                         /* project.c:639 proj_foreign_parts */
        if (p->t[k].preset != 0xFFu && p->t[k].engine >= NENGINES)
            core_track(k, TRK_DEF[k][0], TRK_DEF[k][1]);
    sync_reload = 1;
    ui.force = 1;
}

/* ported from project.c:1123 section_store, without the irq calls (the audio thread is the only writer) and the
 * flash's sec_dirty */
void core_section_store(uint32_t s)
{
    s &= 3u;
    proj_capture(&proj_slot[s]);
    live_sec = (int8_t)s;
}
/* ported from project.c:1132 section_load: stopped, the section is the loop now. As SLOOP's, no check: its callers
 * check that the section is used (core_section_used) */
void core_section_load(uint32_t s)
{
    s &= 3u;
    core_project_apply(&proj_slot[s]);
    live_sec = (int8_t)s;
}
int core_section_used(uint32_t s) { return proj_ok(&proj_slot[s & 3u]); }   /* project.c:866 project_used */
const arr_config_t *core_song(void) { return &arrangement; }
uint8_t core_song_mode(void) { return arrangement_enabled; }
int core_song_pos(uint8_t *entry, uint8_t *bar)
{
    int run = arrangement_clock.running != 0;
    if (entry) *entry = run ? arrangement_clock.index : 0;
    if (bar) *bar = run ? arrangement_clock.bar : 0;
    return run;
}
int8_t core_live_sec(void) { return live_sec; }
int8_t core_next_sec(void) { return live_req; }
void core_set_song(const arr_config_t *c) { arrangement = *c; }
void core_set_song_mode(uint8_t on) { arrangement_enabled = on ? 1 : 0; }

/* --------------------------------------------------------------------------------------------- the files --- */
#include "sloop_files.c"             /* the .nxb and settings images: they need project.c, the arranger and the above */
