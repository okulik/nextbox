/* SPDX-License-Identifier: GPL-3.0-only */
/* SLOOP's headless adapter (firmware/host/preview.c) wrapped for plain C callers. */
#ifndef SLOOP_CORE_H
#define SLOOP_CORE_H
#include <stdint.h>
/* SLOOP's song order (arr_config_t, arr_entry_t, ARR_STEPS, ARR_SCENES). arranger.h also defines static functions,
 * which a file other than sloop_core.c does not use: no warning for them. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "arranger.h"
#pragma GCC diagnostic pop

#define CORE_FRAMES 32          /* == SLOOP CTL */
#define CORE_RATE   44100       /* == SLOOP FS  */

void     core_init(void);
void     core_render(int16_t out[CORE_FRAMES * 2]);           /* interleaved L,R */
/* k 0..2 only (the drum track: core_drum_kit); a preset of another voice mode releases the track (panic_req) */
void     core_track(uint32_t k, uint32_t engine, uint32_t preset);
void     core_note(uint32_t k, uint32_t note, uint32_t on);   /* k 0..2 synth, 3 drums */
void     core_hit(uint32_t kit, uint32_t lane, uint32_t velocity);  /* preview audition: SYN1..SYN4 only */
void     core_drum_kit(uint32_t kit);                         /* the drum track's kit, 0 = ACOUSTIC (GM samples) */
void     core_drum(uint32_t note, uint32_t velocity);         /* a GM note on that kit (SLOOP drum_on) */
void     core_level(uint32_t k, uint32_t level);              /* part 0..2 LEVEL 0..127 (device default 104) */
void     core_mute(uint32_t k, uint32_t on);                  /* k 0..2 part, 3 drums */
int      core_track_has_preset(uint32_t k, uint32_t engine, uint32_t preset);  /* test hook */
void     core_poly_sustain(uint32_t k);  /* V_POLY, sustain 127, AMODE 0 (SLOOP regress's CPU-mix setup) */
void     core_play(uint32_t on);
void     core_panic(void);
uint32_t core_engine_id(const char *name);  /* UINT32_MAX if unknown */
/* "ENGINE:N" (e.g. ANALOG:10): 0 and the engine id and preset index, or -1 (unknown engine, N not a preset) */
int      core_parse_preset(const char *spec, uint32_t *engine, uint32_t *preset);

/* SLOOP's TOOLS > NEW (ui_input.c project_new) headless: stop, release every track, empty patterns, the power-on
 * sounds and kit, 90 BPM; the FM-1's own settings (MIDI, SYNC, slot) stay. core_init stays once per process. */
void     core_new_project(void);

/* The song's and the tracks' values by SLOOP id (G_*, P_*). Sets go through preview_global / preview_param, which
 * clamp to the descriptor (P_E0.. to the track's engine or kit); an id out of range reads 0 and sets nothing. */
int32_t  core_global(uint32_t id);
int32_t  core_param(uint32_t k, uint32_t id);
void     core_set_global(uint32_t id, int32_t v);
void     core_set_param(uint32_t k, uint32_t id, int32_t v);
/* GP[id] and TP[id]; TP has no range for P_E0.. (the engine's), and an unknown id gives 0, 0, 0 */
void     core_global_desc(uint32_t id, int32_t *min, int32_t *max, int32_t *def);
void     core_param_desc(uint32_t id, int32_t *min, int32_t *max, int32_t *def);
/* The name of value v of an enum (F_ENUM: params.c N_CHORD, N_SCALE, N_QUANT, N_ROLL ...), "" for another kind of
 * parameter or v out of range */
const char *core_global_name(uint32_t id, int32_t v);
const char *core_param_name(uint32_t id, int32_t v);

/* Sounds. Names are "" out of range. */
uint32_t    core_track_engine(uint32_t k);     /* the engine asked for (eng_req) */
uint32_t    core_track_preset(uint32_t k);
const char *core_preset_name(uint32_t engine, uint32_t preset);
uint32_t    core_presets(uint32_t engine);
const char *core_engine_name(uint32_t e);
uint32_t    core_engines(void);
uint32_t    core_kits(void);
const char *core_kit_name(uint32_t kit);
const char *core_kit_style(uint32_t kit);     /* DRUM_KIT_STYLES[kit] (DRUMS title), "" out of range */
uint32_t    core_drum_kit_get(void);
uint32_t    core_lane_note(uint32_t lane);     /* LANE_NOTE[lane], 0 out of range */
const char *core_lane_short(uint32_t lane);    /* LANE_SHORT[lane] (5 characters, lower case), "" out of range */

/* Transport, selection and patterns */
int32_t  core_pos(uint32_t k);                 /* preview_position: the step playing, -1 stopped */
int      core_playing(void);
uint32_t core_selected(void);
uint32_t core_solo(void);
void     core_select(uint32_t k, uint32_t solo);              /* preview_select */
void     core_steps(uint32_t k, uint8_t occ[8]);              /* bit j (occ[j / 8] bit j % 8): step j holds a note / hit */
/* FNV-1a over song.g, every trk[k].p, the steps, the drum kit, drum_tune, drum_dec and drum_mute */
uint32_t core_state_digest(void);

/* Track k's pattern as the image of proto/sloop_pattern.h (SLP_IMAGE_LEN bytes) into buf: the length, or 0 if k > 3 or
 * max is too small. core_track_digest: FNV-1a over that image, 0 for k > 3. */
uint16_t core_pattern_image(uint32_t k, uint8_t *buf, uint16_t max);
uint32_t core_track_digest(uint32_t k);

/* The page image of proto/sloop_page.h (sloop_page.c) for button btn (SLG_B_*) and the selected track into buf: the
 * length, or 0 if btn >= SLG_B_N or max is too small. core_page_text: src in capitals into dst, NUL padded to n (a
 * text of n characters or more has no NUL). */
uint16_t core_page_image(uint8_t btn, uint8_t *buf, uint16_t max);
void     core_page_text(char *dst, const char *src, uint8_t n);
/* FNV-1a over that image (as core_track_digest), 0 when it is empty (btn >= SLG_B_N) */
uint32_t core_page_digest(uint8_t btn);
/* SLC_PAGE (sloop_cmd.h): value idx (card x 4 + place) of the image of btn moved by steps, as a knob turn of SLOOP
 * moves it (ui_input.c edit_param; a name list one name a step), then edit_changed. On HOME a setting moves as SLOOP's
 * menu moves it (ui_menu.c mi_set: by the sign of steps, one value a call), then edit_cfg_changed if it changed. 0, or
 * -1 (nothing changed) for a bad button or index, an empty place, an action row (HOME's ABOUT), a page not shown for
 * the selected track, steps 0 or -128. */
int      core_page_step(uint8_t btn, uint8_t idx, int8_t steps);
/* HOME's settings (sloop_page.c), i: 0 COLOR (0 GREEN, 1 AMBER, 2 CYAN, 3 RED, 4 MONO: SLS_THEME), 1 FILTER RESO
 * 0..10 (0 OFF), 2 STEP ADVANCE (1 OFF), 3 DRUM PREVIEW (1 ON), 4 VOL 0..100; 0 for another i. The defaults: 4, 0,
 * 0, 0 (SLOOP's) and 100. */
uint8_t  core_home(uint32_t i);

/* Song mode (SLOOP's FELUCCA_ARRANGER): sections A..D are 0..3 (s is taken modulo 4). Called on the audio thread,
 * between blocks (the command hook), as SLOOP's UI calls them with the IRQ off. */
void     core_section_store(uint32_t s);       /* project.c section_store: the loop into section s, live_sec s */
void     core_section_load(uint32_t s);        /* project.c section_load: section s is the loop, the transport stops */
int      core_section_used(uint32_t s);        /* proj_ok(&proj_slot[s]) */
const arr_config_t *core_song(void);           /* &arrangement: the song order */
uint8_t  core_song_mode(void);                 /* arrangement_enabled: PLAY plays the song */
/* 1 while the arrangement clock runs (the song playing), with the entry playing and its bar; 0 (and 0, 0) if not.
 * entry or bar may be 0. */
int      core_song_pos(uint8_t *entry, uint8_t *bar);
int8_t   core_live_sec(void);                  /* live_sec: the section last jumped to, loaded or stored, -1 none */
int8_t   core_next_sec(void);                  /* live_req: the section asked for at the next bar, -1 none */

/* The Next key event (proto/sloop_cmd.h SLK_*: status, d1, d2, tick), through SLOOP's own key_down and key_up
 * (sloop_keys.c, spec 10.19 row 147): the engine_t event hook, on the audio thread before each block. */
void     sloop_event(const uint8_t ev[4]);

/* test hooks */
uint32_t core_keys_down(void);                 /* the SLOOP keys held, bit k (fm1_in.notes) */
int32_t  core_octave(void);                    /* song.octave: the octave the last key went down in */
void     core_live_held(uint32_t k, uint32_t held[4]);   /* the notes of track k held by a key (seq.c live_held) */
/* the notes the arp of track k plays now (seq.c arp_list, up to 65), their count */
uint32_t core_arp_notes(uint32_t k, uint32_t list[65]);
/* the tracks a note started on since the last call, bit k (voice.c vis_hit, then cleared), and the last note each
 * started (vis_note; the drum track: the lane's note) */
uint32_t core_hits(uint8_t note[4]);
void     core_set_song(const arr_config_t *c); /* the song order as is, unchecked (arr_valid is the player's) */
void     core_set_song_mode(uint8_t on);
void     core_rec(uint32_t k);                 /* arm recording on track k (the REC key, as ui does), k >= 4 disarms */
uint32_t core_panic_req(void);
uint32_t core_midi_drum_lane(uint32_t note);
int32_t  core_tflt_reso(void);                 /* fx.c tflt_reso: the track filter resonance FILTER RESO gives */
uint32_t core_master_q12(void);                /* fx.c song.master_q12: the master level VOL gives, 4096 at 100 */
/* SLOOP's page table (params.c PAGES) as it is, for the tests of the page image: page i's title ("" out of range),
 * family (FAM_*, 0xFF out of range), param id of slot 0..3 (0xFF: an empty slot, or out of range), page_shown and
 * page_for_drum on the selected track (0 out of range). core_pg_value: page_desc of the slot on the selected track
 * through param_format, 1 and its label, text and unit as SLOOP writes them; 0 (and "") when page_desc gives none.
 * core_engine_page_title: ENGINES[e]->page_title[n], 0 when the engine has none. */
uint32_t    core_pages(void);
const char *core_pg_title(uint32_t i);
uint32_t    core_pg_fam(uint32_t i);
uint32_t    core_pg_id(uint32_t i, uint32_t slot);
int         core_pg_shown(uint32_t i);
int         core_pg_for_drum(uint32_t i);
int         core_pg_value(uint32_t i, uint32_t slot, char label[16], char text[16], char unit[8]);
/* The widths of that slot as the image carries them (SLG_VF_TMAX and SLG_VF_UMAX bits of SLG_V_FLAGS): its widest
 * param_format text and unit over the range of its descriptor, from the cache the image uses (fresh 0) or worked out
 * again (fresh 1); 0 when page_desc gives none. */
uint8_t     core_pg_widths(uint32_t i, uint32_t slot, int fresh);
/* That cache filled before the audio starts (sloop_init): the widths of every descriptor of SLOOP but the few an engine
 * desc hook makes, which are worked out as they first show. core_page_wcount: the descriptors in the cache. */
void        core_page_warm(void);
uint32_t    core_page_wcount(void);
const char *core_engine_page_title(uint32_t e, uint32_t n);

#endif
