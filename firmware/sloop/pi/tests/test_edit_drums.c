/* SPDX-License-Identifier: GPL-3.0-only */
/* The edit port (sloop_edit.c), part 4: DRUMS (SLOOP ui_studio.c: the GRID keys and knobs, the sheet, SOUND TUNE and
 * DECAY) and the ERASE layer (seq.c key_down LY_ERASE: the erase keys as key events, MUTE mode; ui_layers.c: SHIFT,
 * LENGTH, TRANSP). Through sloop_command, sloop_event, sloop_state, sloop_detached and the pattern image, on the host
 * core. Each test runs in a fresh process: SLOOP keeps global state. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "fresh.h"
#include "nbnx.h"
#include "sloop_cmd.h"
#include "sloop_state.h"
#include "sloop_pattern.h"
#include "sloop_ids.h"
#include "../src/sloop_core.h"
#include "../src/sloop_engine_cmd.h"

/* SLOOP firmware/host/preview.c: a step of a track, written from its transfer buffer */
uint8_t *preview_buffer(void);
void     preview_step(uint32_t k, uint32_t i);

#define FRESH_OK 0x600dULL
static int fresh_base;
static uint64_t fresh_ok(void) { fflush(stdout); return t_fail != fresh_base ? 1 : FRESH_OK; }
#define CHECK_FRESH(body) do { fresh_base = t_fail; CHECK(in_fresh_process(body) == FRESH_OK); } while (0)

static uint8_t g_seq;
static uint8_t slc(uint8_t op, uint8_t a0, uint8_t a1, uint8_t a2, uint8_t a3, uint8_t a4)
{
    uint8_t c[NBNX_CMD_LEN] = { g_seq++, op, a0, a1, a2, a3, a4, 0 };
    unsigned sum = NBNX_CMD_SUM_SEED;
    for (int i = 0; i < NBNX_CMD_LEN - 1; i++) sum += c[i];
    c[NBNX_CMD_LEN - 1] = (uint8_t)sum;
    return sloop_command(c);
}
#define LO(v) ((uint8_t)((uint16_t)(int16_t)(v) & 0xFF))
#define HI(v) ((uint8_t)((uint16_t)(int16_t)(v) >> 8))
#define EDIT_SET(f, v)    slc(SLC_EDIT, (f), SLC_MODE_SET, LO(v), HI(v), 0)
#define EDIT_ADD(f, v)    slc(SLC_EDIT, (f), SLC_MODE_ADD, LO(v), HI(v), 0)
#define VIEW(v)           slc(SLC_VIEW, (v), 0, 0, 0, 0)
#define DRUMS(g)          slc(SLC_VIEW, SLV_DRUMS, (g), 0, 0, 0)
#define SEL(k)            slc(SLC_SELECT, (k), 0, 0, 0, 0)
#define GRID(i)           slc(SLC_GRID, (i), 0, 0, 0, 0)
#define STEP(i, d)        slc(SLC_STEP, (i), (d), 0, 0, 0)
#define PLAY()            slc(SLC_TRANSPORT, SLC_TR_PLAY, 0, 0, 0, 0)
#define UNDO()            slc(SLC_UNDO, 0, 0, 0, 0, 0)
#define OK                NBNX_RS_OK
#define BAD               NBNX_RS_BADARG

static uint8_t g_s[SLS_LEN];
static const uint8_t *st(void)
{
    uint8_t ver = 0;
    memset(g_s, 0xEE, SLS_LEN);
    CHECK(sloop_state(g_s, SLS_LEN, &ver) == SLS_LEN);
    CHECK(ver == SLS_VER);
    return g_s;
}
static int16_t i16(const uint8_t *b, int off) { return (int16_t)(uint16_t)(b[off] | b[off + 1] << 8); }
static int16_t val(int i) { return i16(st(), SLS_VAL(i)); }
static void blocks(int n) { int16_t b[CORE_FRAMES * 2]; while (n-- > 0) core_render(b); }
/* SLOOP core.h P_TRANS, just before P_SLEN (checked against its range in setup) */
#define P_TRANS (SL_P_SLEN - 1)
/* the new project's stop (transport_req 2) is taken by the first block, as nextboxd's blocks run before any op.
 * TRANSP 0 on track 0: its power-on sound (808 BOOM) has -24, which its keys follow (seq.c kb_map), ERASE keys too */
static void setup(void)
{
    int32_t mn, mx, df;
    core_init(); core_new_project(); CHECK(sloop_cmd_init() == 0); blocks(2);
    core_param_desc(P_TRANS, &mn, &mx, &df);
    CHECK(mn == -24 && mx == 24 && df == 0 && core_param(0, P_TRANS) == -24);
    core_set_param(0, P_TRANS, 0);
}
static int text_is(int off, int len, const char *m)
{
    const uint8_t *s = st();
    int ok = strncmp((const char *)s + off, m, (size_t)len) == 0;
    for (int i = (int)strlen(m); i < len; i++) ok &= s[off + i] == 0;   /* NUL padded */
    if (!ok) printf("  text: '%.*s', expected '%s'\n", len, (const char *)s + off, m);
    return ok;
}
static int msg_is(const char *m) { return text_is(SLS_MSG, SLS_MSG_LEN, m); }
static int txt_is(int i, const char *m) { return text_is(SLS_TXT(i), SLS_TXT_LEN, m); }
/* an ERASE key (proto/sloop_cmd.h SLK_*): d1 (a pitch, or SLK_KEY | a SLOOP key) down (1) or up (0) on the ERASE layer
 * at octave 0, then a block (each key event in a block of its own) */
static void ekey(uint8_t d1, int down)
{
    uint8_t e[4] = { down ? NBNX_EV_ON : NBNX_EV_OFF, d1, SLK_L_ERASE | 3 << SLK_OCT_SHIFT, 0 };
    sloop_event(e);
    blocks(1);
}
/* ported from drums.c:132 key_of_lane: the pad of lane l sends it */
static uint8_t pad_key(uint32_t l)
{
    static const uint8_t K[7] = {0, 2, 4, 6, 7, 9, 11};
    return (uint8_t)(SLK_KEY | ((l / 7u) * 12u + K[l % 7u]));
}
#define BLACK_KEY (SLK_KEY | 1)   /* F#3: in ERASE on the drum track every double sends it */
/* renders until track k plays step i (at most 4 bars at 120 BPM); 0 if it never does */
static int until_step(uint32_t k, int i)
{
    for (int n = 0; n < 12000; n++) {
        if (core_pos(k) == i) return 1;
        blocks(1);
    }
    return 0;
}

/* the pattern image of track k (proto/sloop_pattern.h) */
static uint8_t g_img[SLP_IMAGE_LEN];
static const uint8_t *img(uint32_t k) { CHECK(core_pattern_image(k, g_img, sizeof g_img) == SLP_IMAGE_LEN); return g_img; }
static const uint8_t *stp(uint32_t k, uint32_t i) { return img(k) + SLP_STEPS + SLP_STEP_LEN * i; }
static int on(uint32_t k, uint32_t i) { const uint8_t *s = stp(k, i); return s[SLP_S_TIME] == SLP_ST_NOTE && s[SLP_S_N]; }
static int note(uint32_t k, uint32_t i, int j) { return stp(k, i)[SLP_S_NOTE + j]; }
static int micro(uint32_t k, uint32_t i) { return (int8_t)img(k)[SLP_MICRO + i]; }
static int fill(uint32_t k, uint32_t i) { return (img(k)[SLP_FILL + i / 4] >> (2 * (i % 4))) & 3; }
/* a drum hit: lane l on step i of the drum track, its level (SLP_LV_*) and ratchet */
static int hit(uint32_t i, uint32_t l) { return (stp(3, i)[SLP_D_ON + l / 8] >> (l % 8)) & 1; }
static int hit_lvl(uint32_t i, uint32_t l) { return (stp(3, i)[SLP_D_LVL + l / 4] >> (2 * (l % 4))) & 3; }
static int hit_rat(uint32_t i, uint32_t l) { return (stp(3, i)[SLP_D_RAT + l / 4] >> (2 * (l % 4))) & 3; }
static int hits(uint32_t i) { return stp(3, i)[SLP_D_ON] | stp(3, i)[SLP_D_ON + 1] << 8; }

/* a NOTE step on synth track k: one note */
static void put_note(uint32_t k, uint32_t i, uint8_t n0)
{
    uint8_t *b = preview_buffer();
    memset(b, 0, 12);
    b[0] = n0; b[4] = 1; b[5] = SLP_ST_NOTE; b[7] = 100;
    preview_step(k, i);
}
/* every step of track 0 (16 steps) holds note n */
static void fill_notes(uint8_t n) { for (uint32_t i = 0; i < 16; i++) put_note(0, i, n); }
static uint32_t digest(void)
{
    uint32_t h = core_state_digest();
    for (uint32_t k = 0; k < SLC_NTRACKS; k++) h = h * 31u + core_track_digest(k);
    return h;
}

/* ------------------------------------------------------------------------------------------------------ DRUMS --- */
static uint64_t grid_toggles_pen_lane_body(void)
{
    setup();
    CHECK(SEL(SLC_DRUMS) == OK);
    CHECK(DRUMS(SLV_D_GRID) == OK);
    CHECK(EDIT_SET(SLE_D_SOUND, 2) == OK && val(0) == 2 && txt_is(0, "SNARE"));
    CHECK(GRID(5) == OK);
    CHECK(hit(5, 2) && hits(5) == 1 << 2 && hit_lvl(5, 2) == SLP_LV_NORM && hit_rat(5, 2) == 0);
    CHECK(val(1) == 5 && val(2) == 1 && val(3) == 2 && txt_is(1, "NORM"));   /* the cursor follows the key */
    CHECK(EDIT_SET(SLE_D_SOUND, 0) == OK && GRID(5) == OK);   /* another sound on the same step */
    CHECK(hit(5, 0) && hit(5, 2));
    CHECK(EDIT_ADD(SLE_D_NUDGE, 3) == OK && micro(3, 5) == 3);
    CHECK(EDIT_ADD(SLE_D_FILL, 1) == OK && fill(3, 5) == SLP_FC_FILL);
    CHECK(GRID(5) == OK && !hit(5, 0) && hit(5, 2));          /* the step keeps a hit: its nudge stays */
    CHECK(micro(3, 5) == 3 && fill(3, 5) == SLP_FC_FILL);
    CHECK(EDIT_SET(SLE_D_SOUND, 2) == OK && GRID(5) == OK);   /* empty now: no nudge, no condition */
    CHECK(hits(5) == 0 && micro(3, 5) == 0 && fill(3, 5) == SLP_FC_NORM);
    CHECK(val(2) == 0 && val(3) == 0 && txt_is(1, "--"));
    CHECK(UNDO() == OK && hit(5, 2));                         /* each grid key is one undo */
    return fresh_ok();
}
static void test_grid_toggles_pen_lane(void) { CHECK_FRESH(grid_toggles_pen_lane_body); }

static uint64_t grid_needs_grid_view_body(void)
{
    setup();
    CHECK(SEL(SLC_DRUMS) == OK);
    uint32_t d = digest();
    CHECK(GRID(0) == BAD);                                    /* TRACKS */
    CHECK(DRUMS(SLV_D_KIT) == OK && GRID(0) == BAD);
    CHECK(DRUMS(SLV_D_SOUND) == OK && GRID(0) == BAD);
    CHECK(DRUMS(SLV_D_GRID) == OK && GRID(16) == BAD);        /* at the length (16 steps) */
    CHECK(GRID(64) == BAD);
    CHECK(digest() == d);
    CHECK(GRID(15) == OK && hit(15, 0));
    CHECK(SEL(0) == OK && DRUMS(SLV_D_GRID) == OK && GRID(15) == BAD);   /* a synth track selected */
    return fresh_ok();
}
static void test_grid_needs_grid_view(void) { CHECK_FRESH(grid_needs_grid_view_body); }

static uint64_t grid_knobs_body(void)
{
    setup();
    CHECK(SEL(SLC_DRUMS) == OK && DRUMS(SLV_D_GRID) == OK);
    CHECK(EDIT_ADD(SLE_D_SOUND, -1) == OK && val(0) == 0);    /* SOUND clamps */
    CHECK(EDIT_ADD(SLE_D_SOUND, 40) == OK && val(0) == 15);
    CHECK(EDIT_SET(SLE_D_SOUND, 16) == BAD && EDIT_SET(SLE_D_SOUND, 4) == OK && val(0) == 4);
    CHECK(EDIT_ADD(SLE_D_STEP, 3) == OK && val(1) == 3);
    CHECK(EDIT_ADD(SLE_D_STEP, 99) == OK && val(1) == 15);    /* the cursor stops at the last step */
    CHECK(EDIT_SET(SLE_D_STEP, 16) == BAD && EDIT_SET(SLE_D_STEP, 7) == OK && val(1) == 7);
    CHECK(EDIT_ADD(SLE_D_HIT, 1) == OK && hit(7, 4) && hit_lvl(7, 4) == SLP_LV_NORM);
    CHECK(EDIT_ADD(SLE_D_LEVEL, 1) == OK && hit_lvl(7, 4) == SLP_LV_HARD && val(3) == 3 && txt_is(1, "HARD"));
    CHECK(EDIT_ADD(SLE_D_LEVEL, 5) == OK && hit_lvl(7, 4) == SLP_LV_HARD);   /* one level a turn, clamped */
    CHECK(EDIT_SET(SLE_D_LEVEL, 0) == OK && hit_lvl(7, 4) == SLP_LV_GHOST && val(3) == 0);
    CHECK(EDIT_SET(SLE_D_LEVEL, 4) == BAD);
    CHECK(EDIT_ADD(SLE_D_HIT, -1) == OK && !hit(7, 4) && val(2) == 0);
    CHECK(EDIT_SET(SLE_D_HIT, 1) == OK && hit(7, 4));
    CHECK(EDIT_SET(SLE_D_HIT, 2) == BAD);
    CHECK(EDIT_ADD(SLE_D_RAT, 2) == OK && hit_rat(7, 4) == 2 && val(10) == 2);
    CHECK(EDIT_ADD(SLE_D_RAT, 9) == OK && hit_rat(7, 4) == 3);
    CHECK(EDIT_SET(SLE_D_RAT, 4) == BAD && EDIT_SET(SLE_D_RAT, 1) == OK && hit_rat(7, 4) == 1);
    CHECK(EDIT_SET(SLE_D_NUDGE, -32) == OK && micro(3, 7) == -32 && val(11) == -32);
    CHECK(EDIT_SET(SLE_D_NUDGE, 32) == BAD);
    CHECK(EDIT_SET(SLE_D_FILL, 2) == OK && fill(3, 7) == SLP_FC_NOFILL && val(12) == 2);
    CHECK(EDIT_ADD(SLE_D_FILL, 1) == OK && fill(3, 7) == SLP_FC_NOFILL);   /* (no wrap) */
    CHECK(EDIT_SET(SLE_D_FILL, 3) == BAD);
    /* the KIT values, set with the ops that already exist */
    CHECK(slc(SLC_SOUND, SLC_DRUMS, SLC_MODE_SET, 2, 0, 0) == OK && val(6) == 2);
    CHECK(slc(SLC_GLOBAL, SL_G_DRLVL, SLC_MODE_SET, 90, 0, 0) == OK && val(7) == 90);
    CHECK(slc(SLC_GLOBAL, SL_G_DRREV, SLC_MODE_SET, 40, 0, 0) == OK && val(8) == 40);
    CHECK(slc(SLC_PARAM, SLC_DRUMS, SL_P_PAN, SLC_MODE_SET, LO(-10), HI(-10)) == OK && val(9) == -10);
    return fresh_ok();
}
static void test_grid_knobs(void) { CHECK_FRESH(grid_knobs_body); }

static uint64_t tune_decay_ranges_body(void)
{
    setup();
    CHECK(SEL(SLC_DRUMS) == OK && DRUMS(SLV_D_SOUND) == OK);
    CHECK(EDIT_SET(SLE_D_SOUND, 4) == OK);
    CHECK(EDIT_ADD(SLE_D_TUNE, 3) == OK && (int8_t)img(3)[SLP_TUNE + 4] == 3 && val(4) == 3);
    CHECK(EDIT_ADD(SLE_D_TUNE, 20) == OK && (int8_t)img(3)[SLP_TUNE + 4] == 7 && val(4) == 7);
    CHECK(EDIT_ADD(SLE_D_TUNE, -100) == OK && (int8_t)img(3)[SLP_TUNE + 4] == -8 && val(4) == -8);
    CHECK(EDIT_SET(SLE_D_TUNE, 8) == BAD && EDIT_SET(SLE_D_TUNE, -9) == BAD);
    CHECK(EDIT_SET(SLE_D_TUNE, -2) == OK && (int8_t)img(3)[SLP_TUNE + 4] == -2);
    CHECK(EDIT_ADD(SLE_D_DECAY, 10) == OK && (int8_t)img(3)[SLP_DECAY + 4] == 3 && val(5) == 3);
    CHECK(EDIT_ADD(SLE_D_DECAY, -10) == OK && (int8_t)img(3)[SLP_DECAY + 4] == -4 && val(5) == -4);
    CHECK(EDIT_SET(SLE_D_DECAY, 4) == BAD && EDIT_SET(SLE_D_DECAY, -5) == BAD);
    CHECK((int8_t)img(3)[SLP_TUNE + 3] == 0 && (int8_t)img(3)[SLP_DECAY + 3] == 0);   /* only the pen lane */
    CHECK(EDIT_SET(SLE_D_SOUND, 3) == OK && val(4) == 0 && val(5) == 0);
    return fresh_ok();
}
static void test_tune_decay_ranges(void) { CHECK_FRESH(tune_decay_ranges_body); }

static uint64_t drum_sheet_copy_body(void)
{
    setup();
    CHECK(SEL(SLC_DRUMS) == OK && DRUMS(SLV_D_GRID) == OK);
    CHECK(EDIT_SET(SLE_D_SOUND, 1) == OK && GRID(2) == OK);
    CHECK(EDIT_SET(SLE_D_LEVEL, 3) == OK && EDIT_SET(SLE_D_RAT, 2) == OK);
    CHECK(EDIT_ADD(SLE_D_COPY, 0) == OK && msg_is("COPIED"));
    CHECK(hit(2, 1) && hit(3, 1) && hit_lvl(3, 1) == SLP_LV_HARD && hit_rat(3, 1) == 2 && val(1) == 3);
    CHECK(GRID(5) == OK && EDIT_SET(SLE_D_STEP, 4) == OK);    /* step 5 taken: the copy has no room */
    CHECK(EDIT_SET(SLE_D_STEP, 3) == OK && EDIT_ADD(SLE_D_COPY, 0) == OK && hit(4, 1) && val(1) == 4);
    CHECK(EDIT_ADD(SLE_D_COPY, 0) == OK && msg_is("NO ROOM") && val(1) == 4);
    CHECK(EDIT_SET(SLE_D_STEP, 9) == OK && EDIT_ADD(SLE_D_COPY, 0) == OK && msg_is("NO HIT"));
    /* MOVE: the hit a step on or back, the cursor with it */
    CHECK(EDIT_SET(SLE_D_STEP, 5) == OK && EDIT_ADD(SLE_D_MOVE, 1) == OK);
    CHECK(!hit(5, 1) && hit(6, 1) && val(1) == 6);
    CHECK(EDIT_SET(SLE_D_MOVE, -1) == OK && hit(5, 1) && !hit(6, 1) && val(1) == 5);
    CHECK(EDIT_ADD(SLE_D_MOVE, -1) == OK && msg_is("NO ROOM") && hit(5, 1));   /* step 4 holds one */
    CHECK(EDIT_ADD(SLE_D_MOVE, 2) == BAD);
    CHECK(EDIT_SET(SLE_D_STEP, 9) == OK && EDIT_ADD(SLE_D_MOVE, 1) == OK && msg_is("NO HIT"));
    /* DELETE: the hit of the pen lane on the cursor step */
    CHECK(EDIT_SET(SLE_D_STEP, 4) == OK && EDIT_ADD(SLE_D_DELETE, 0) == OK && msg_is("HIT DELETED"));
    CHECK(!hit(4, 1) && hit(3, 1));
    CHECK(UNDO() == OK && hit(4, 1));                         /* its own undo */
    return fresh_ok();
}
static void test_drum_sheet_copy(void) { CHECK_FRESH(drum_sheet_copy_body); }

static uint64_t drum_fields_off_screen_body(void)
{
    setup();
    CHECK(SEL(SLC_DRUMS) == OK && DRUMS(SLV_D_GRID) == OK && GRID(0) == OK);
    CHECK(VIEW(SLV_TRACKS) == OK);
    uint32_t d = digest();
    CHECK(EDIT_ADD(SLE_D_HIT, -1) == OK && EDIT_ADD(SLE_D_TUNE, 3) == OK && EDIT_ADD(SLE_D_DELETE, 0) == OK);
    CHECK(digest() == d && hit(0, 0));                        /* a stale op of a screen gone: nothing */
    CHECK(EDIT_SET(SLE_D_TUNE, 8) == BAD);                    /* out of range is still out of range */
    return fresh_ok();
}
static void test_drum_fields_off_screen(void) { CHECK_FRESH(drum_fields_off_screen_body); }

static uint64_t drum_field_on_synth_badarg_body(void)
{
    setup();
    put_note(0, 0, 60);
    CHECK(DRUMS(SLV_D_GRID) == OK);                           /* track 0 selected */
    uint32_t d = digest();
    for (uint8_t f = SLE_D_SOUND; f <= SLE_D_DELETE; f++) {
        CHECK(EDIT_ADD(f, 1) == BAD);
        CHECK(EDIT_SET(f, 0) == BAD);
    }
    CHECK(SEL(SLC_DRUMS) == OK && VIEW(SLV_ERASE) == OK);
    CHECK(EDIT_ADD(SLE_E_TRANSP, 1) == BAD);          /* synth only on drums */
    CHECK(digest() == d);
    return fresh_ok();
}
static void test_drum_field_on_synth_badarg(void) { CHECK_FRESH(drum_field_on_synth_badarg_body); }

/* ------------------------------------------------------------------------------------------------------ ERASE --- */
static uint64_t erase_every_step_stopped_body(void)
{
    setup();
    for (uint32_t i = 0; i < 8; i++) put_note(0, i, 60);
    put_note(0, 8, 62);
    CHECK(VIEW(SLV_ERASE) == OK);
    ekey(60, 1);
    for (uint32_t i = 0; i < 8; i++) CHECK(!on(0, i));
    CHECK(on(0, 8) && note(0, 8, 0) == 62);
    CHECK(msg_is("ERASED"));
    CHECK(st()[SLS_ER] & SLS_ER_NOW);
    ekey(60, 0);
    CHECK(!(st()[SLS_ER] & SLS_ER_NOW));
    return fresh_ok();
}
static void test_erase_every_step_stopped(void) { CHECK_FRESH(erase_every_step_stopped_body); }

static uint64_t erase_one_session_body(void)
{
    setup();
    put_note(0, 0, 60);
    put_note(0, 1, 62);
    put_note(0, 2, 64);
    CHECK(VIEW(SLV_ERASE) == OK);
    ekey(60, 1);
    ekey(62, 1);                                              /* a second key while one is down */
    CHECK(!on(0, 0) && !on(0, 1) && on(0, 2));
    ekey(62, 0);
    ekey(60, 0);
    CHECK(UNDO() == OK && on(0, 0) && on(0, 1));             /* both keys: one erase, one undo */
    CHECK(UNDO() == OK && msg_is("NOTHING TO UNDO"));
    return fresh_ok();
}
static void test_erase_one_session(void) { CHECK_FRESH(erase_one_session_body); }

static uint64_t erase_as_it_plays_body(void)
{
    setup();
    fill_notes(60);
    CHECK(VIEW(SLV_ERASE) == OK);
    CHECK(PLAY() == OK);
    CHECK(until_step(0, 2));
    ekey(60, 1);                                              /* the step playing goes at once */
    CHECK(!on(0, 2) && on(0, 3));
    CHECK(until_step(0, 5));                                  /* 3, 4 and 5 as the sequencer enters them */
    ekey(60, 0);
    CHECK(until_step(0, 9));
    for (uint32_t i = 0; i < 16; i++) CHECK(on(0, i) == (i < 2 || i > 5));
    CHECK(msg_is("ERASED"));
    return fresh_ok();
}
static void test_erase_as_it_plays(void) { CHECK_FRESH(erase_as_it_plays_body); }

static uint64_t erase_released_on_view_change_body(void)
{
    setup();
    fill_notes(60);
    CHECK(VIEW(SLV_ERASE) == OK && PLAY() == OK);
    CHECK(until_step(0, 2));
    ekey(60, 1);
    CHECK(!on(0, 2));
    CHECK(VIEW(SLV_TRACKS) == OK);
    CHECK(!(st()[SLS_ER] & SLS_ER_NOW));
    CHECK(until_step(0, 10));                                 /* 8 more steps */
    for (uint32_t i = 0; i < 16; i++) CHECK(on(0, i) == (i != 2));
    CHECK(VIEW(SLV_ERASE) == OK);
    ekey(60, 0);                                              /* its late key up does nothing */
    CHECK(until_step(0, 13));
    for (uint32_t i = 0; i < 16; i++) CHECK(on(0, i) == (i != 2));
    ekey(60, 1);                                              /* a new key down erases again */
    CHECK(!on(0, 13));
    return fresh_ok();
}
static void test_erase_released_on_view_change(void) { CHECK_FRESH(erase_released_on_view_change_body); }

static uint64_t erase_released_on_track_change_body(void)
{
    setup();
    fill_notes(60);
    CHECK(VIEW(SLV_ERASE) == OK && PLAY() == OK);
    CHECK(until_step(0, 2));
    ekey(60, 1);
    CHECK(!on(0, 2));
    CHECK(SEL(1) == OK && SEL(0) == OK);
    CHECK(until_step(0, 8));
    for (uint32_t i = 0; i < 16; i++) CHECK(on(0, i) == (i != 2));
    return fresh_ok();
}
static void test_erase_released_on_track_change(void) { CHECK_FRESH(erase_released_on_track_change_body); }

/* (carry from Task 7) an app that detaches leaves no erase key and no held step behind */
static uint64_t detach_releases_keys_body(void)
{
    setup();
    fill_notes(60);
    CHECK(VIEW(SLV_ERASE) == OK && PLAY() == OK);
    CHECK(until_step(0, 2));
    ekey(60, 1);
    CHECK(!on(0, 2));
    sloop_detached();
    CHECK(!(st()[SLS_ER] & SLS_ER_NOW));
    blocks(2);
    CHECK(PLAY() == OK);                                      /* the app back, the same screen */
    CHECK(until_step(0, 8));
    for (uint32_t i = 0; i < 16; i++) CHECK(on(0, i) == (i != 2));
    CHECK(VIEW(SLV_STEPS) == OK && STEP(4, 1) == OK && st()[SLS_HELD_N] == 1);
    sloop_detached();
    CHECK(st()[SLS_HELD_N] == 0 && st()[SLS_HELD_STEP] == 0xFF);
    CHECK(STEP(4, 0) == OK && on(0, 4));                      /* its late key up does not clear it */
    return fresh_ok();
}
static void test_detach_releases_keys(void) { CHECK_FRESH(detach_releases_keys_body); }

static uint64_t erase_drum_lanes_body(void)
{
    setup();
    CHECK(SEL(SLC_DRUMS) == OK && DRUMS(SLV_D_GRID) == OK);
    CHECK(EDIT_SET(SLE_D_SOUND, 2) == OK && GRID(1) == OK && GRID(3) == OK);
    CHECK(EDIT_SET(SLE_D_SOUND, 4) == OK && GRID(3) == OK);
    CHECK(VIEW(SLV_ERASE) == OK);
    ekey(pad_key(2), 1);
    CHECK(!hit(1, 2) && !hit(3, 2) && hit(3, 4) && msg_is("ERASED"));
    CHECK(st()[SLS_ER] & SLS_ER_NOW);
    ekey(pad_key(2), 0);
    CHECK(!(st()[SLS_ER] & SLS_ER_NOW));
    return fresh_ok();
}
static void test_erase_drum_lanes(void) { CHECK_FRESH(erase_drum_lanes_body); }

static uint64_t mute_mode_body(void)
{
    setup();
    CHECK(SEL(SLC_DRUMS) == OK && VIEW(SLV_ERASE) == OK);
    ekey(BLACK_KEY, 1);
    CHECK(st()[SLS_ER] & SLS_ER_MUTE);
    ekey(BLACK_KEY, 0);
    CHECK(st()[SLS_ER] & SLS_ER_MUTE);                        /* (the key up: nothing) */
    ekey(pad_key(2), 1);
    CHECK(i16(st(), SLS_DMUTE) == 1 << 2);
    CHECK((img(3)[SLP_DMUTE] & (1 << 2)) != 0);
    ekey(pad_key(2), 0);
    CHECK(i16(st(), SLS_DMUTE) == 1 << 2);
    ekey(pad_key(2), 1);
    CHECK(i16(st(), SLS_DMUTE) == 0);
    ekey(pad_key(2), 0);
    ekey(BLACK_KEY, 1);
    ekey(BLACK_KEY, 0);
    CHECK(!(st()[SLS_ER] & SLS_ER_MUTE));
    CHECK(VIEW(SLV_TRACKS) == OK);                            /* off the layer: the key plays its lane */
    uint8_t e[4] = { NBNX_EV_ON | SLC_DRUMS, BLACK_KEY, SLK_L_PLAY | 3 << SLK_OCT_SHIFT, 0 };
    sloop_event(e);
    CHECK(!(st()[SLS_ER] & SLS_ER_MUTE));
    return fresh_ok();
}
static void test_mute_mode(void) { CHECK_FRESH(mute_mode_body); }

static uint64_t shift_one_undo_body(void)
{
    setup();
    put_note(0, 0, 60);
    CHECK(VIEW(SLV_ERASE) == OK);
    for (int i = 0; i < 3; i++) CHECK(EDIT_ADD(SLE_E_SHIFT, 1) == OK);
    CHECK(!on(0, 0) && on(0, 3));
    CHECK(UNDO() == OK && on(0, 0) && !on(0, 3));             /* one opening, one undo */
    CHECK(EDIT_SET(SLE_E_SHIFT, -1) == OK && on(0, 15));      /* back round to the last step */
    CHECK(EDIT_ADD(SLE_E_SHIFT, 2) == BAD && EDIT_SET(SLE_E_SHIFT, 0) == BAD);
    CHECK(VIEW(SLV_TRACKS) == OK && VIEW(SLV_ERASE) == OK);   /* opened again: a new undo */
    CHECK(EDIT_ADD(SLE_E_SHIFT, 1) == OK && on(0, 0));
    CHECK(UNDO() == OK && on(0, 15) && !on(0, 0));
    return fresh_ok();
}
static void test_shift_one_undo(void) { CHECK_FRESH(shift_one_undo_body); }

static uint64_t length_transp_body(void)
{
    setup();
    put_note(0, 1, 60);
    CHECK(VIEW(SLV_ERASE) == OK && val(0) == 16);
    CHECK(EDIT_ADD(SLE_E_LENGTH, 1) == OK && msg_is("STEPS 32") && val(0) == 32);
    CHECK(on(0, 17) && note(0, 17, 0) == 60);                 /* the pattern again after itself */
    CHECK(EDIT_ADD(SLE_E_LENGTH, 1) == OK && EDIT_ADD(SLE_E_LENGTH, 1) == OK && msg_is("STEPS 64"));
    CHECK(i16(st(), SLS_TRK(0) + SLS_T_SLEN) == 64);
    CHECK(EDIT_ADD(SLE_E_LENGTH, -1) == OK && msg_is("STEPS 32") && val(0) == 32);
    CHECK(EDIT_ADD(SLE_E_TRANSP, 1) == OK && note(0, 1, 0) == 61 && note(0, 17, 0) == 61);
    CHECK(EDIT_ADD(SLE_E_TRANSP, -1) == OK && EDIT_ADD(SLE_E_TRANSP, -1) == OK && note(0, 1, 0) == 59);
    CHECK(VIEW(SLV_TRACKS) == OK && EDIT_ADD(SLE_E_LENGTH, -1) == OK && val(0) == 0);   /* off screen: nothing */
    CHECK(i16(st(), SLS_TRK(0) + SLS_T_SLEN) == 32);
    return fresh_ok();
}
static void test_length_transp(void) { CHECK_FRESH(length_transp_body); }

int main(void)
{
    RUN(test_grid_toggles_pen_lane);
    RUN(test_grid_needs_grid_view);
    RUN(test_grid_knobs);
    RUN(test_tune_decay_ranges);
    RUN(test_drum_sheet_copy);
    RUN(test_drum_fields_off_screen);
    RUN(test_drum_field_on_synth_badarg);
    RUN(test_erase_every_step_stopped);
    RUN(test_erase_one_session);
    RUN(test_erase_as_it_plays);
    RUN(test_erase_released_on_view_change);
    RUN(test_erase_released_on_track_change);
    RUN(test_detach_releases_keys);
    RUN(test_erase_drum_lanes);
    RUN(test_mute_mode);
    RUN(test_shift_one_undo);
    RUN(test_length_transp);
    T_DONE();
}
