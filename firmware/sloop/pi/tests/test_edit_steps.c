/* SPDX-License-Identifier: GPL-3.0-only */
/* The edit port (sloop_edit.c), part 2: the SEQ layer (SLOOP ui_layers.c): step keys, held steps and their edits,
 * locks, fill, the release on a change of screen or track, one undo per opening. Through sloop_command,
 * sloop_state and the pattern image, on the host core. Each test runs in a fresh process: SLOOP keeps global state. */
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

/* SLOOP firmware/host/preview.c: a step or the locks of a track, written from its transfer buffer */
uint8_t *preview_buffer(void);
void     preview_step(uint32_t k, uint32_t i);
void     preview_locks(uint32_t k, uint32_t count);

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
#define EDIT_SET(f, v) slc(SLC_EDIT, (f), SLC_MODE_SET, LO(v), HI(v), 0)
#define EDIT_ADD(f, v) slc(SLC_EDIT, (f), SLC_MODE_ADD, LO(v), HI(v), 0)
#define STEP(i, d)     slc(SLC_STEP, (i), (d), 0, 0, 0)
#define VIEW(v)        slc(SLC_VIEW, (v), 0, 0, 0, 0)
#define OK             NBNX_RS_OK
#define BAD            NBNX_RS_BADARG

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
/* the new project's stop (transport_req 2) is taken by the first block, as nextboxd's blocks run before any op */
static void setup(void) { core_init(); core_new_project(); CHECK(sloop_cmd_init() == 0); blocks(2); }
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

/* the pattern image of track k (proto/sloop_pattern.h) */
static uint8_t g_img[SLP_IMAGE_LEN];
static const uint8_t *img(uint32_t k) { CHECK(core_pattern_image(k, g_img, sizeof g_img) == SLP_IMAGE_LEN); return g_img; }
static const uint8_t *stp(uint32_t k, uint32_t i) { return img(k) + SLP_STEPS + SLP_STEP_LEN * i; }
static int on(uint32_t k, uint32_t i) { const uint8_t *s = stp(k, i); return s[SLP_S_TIME] == SLP_ST_NOTE && s[SLP_S_N]; }
static int micro(uint32_t k, uint32_t i) { return (int8_t)img(k)[SLP_MICRO + i]; }
static int fill(uint32_t k, uint32_t i) { return (img(k)[SLP_FILL + i / 4] >> (2 * (i % 4))) & 3; }
static int locks_on(uint32_t k, uint32_t i)
{
    const uint8_t *b = img(k);
    int n = 0;
    for (int j = 0; j < SLP_NLOCK; j++) n += b[SLP_LOCKS + 4 * j] == i;
    return n;
}
/* the lock of step i: its parameter and value (0 if none) */
static int lock_of(uint32_t k, uint32_t i, int *param, int *value)
{
    const uint8_t *b = img(k);
    for (int j = 0; j < SLP_NLOCK; j++)
        if (b[SLP_LOCKS + 4 * j] == i) {
            *param = b[SLP_LOCKS + 4 * j + 1];
            *value = i16(b, SLP_LOCKS + 4 * j + 2);
            return 1;
        }
    return 0;
}

/* a NOTE step on synth track k (step_t: note[0], n 1, time ST_NOTE, vel), with its nudge and fill condition */
static void put_step(uint32_t k, uint32_t i, uint8_t note, uint8_t vel, int8_t nudge, uint8_t fc)
{
    uint8_t *b = preview_buffer();
    memset(b, 0, 12); b[0] = note; b[4] = 1; b[7] = vel; b[10] = (uint8_t)nudge; b[11] = fc;
    preview_step(k, i);
}
/* n locks of parameter p at value v, on steps first, first + 1, ... */
static void put_locks(uint32_t k, uint32_t first, uint32_t n, uint8_t p, int16_t v)
{
    uint8_t *b = preview_buffer();
    for (uint32_t j = 0; j < n; j++) {
        b[4 * j] = (uint8_t)(first + j); b[4 * j + 1] = p; b[4 * j + 2] = LO(v); b[4 * j + 3] = HI(v);
    }
    preview_locks(k, n);
}
static void tap(uint32_t i) { CHECK(STEP(i, 1) == OK); CHECK(STEP(i, 0) == OK); }

/* ------------------------------------------------------------------------------------------------------------ */
static uint64_t tap_empty_sets_last_note_body(void)
{
    setup();
    CHECK(VIEW(SLV_STEPS) == OK);
    CHECK(val(0) == 60 && txt_is(0, "C4"));          /* the power-on pen: C4 */
    CHECK(VIEW(SLV_TRACKS) == OK);
    core_note(0, 52, 1);                              /* E3 played on track 0 */
    core_note(0, 52, 0);
    CHECK(VIEW(SLV_STEPS) == OK);
    CHECK(val(0) == 52 && txt_is(0, "E3"));
    CHECK(STEP(2, 1) == OK);
    CHECK(st()[SLS_HELD_N] == 1 && st()[SLS_HELD_STEP] == 2);
    CHECK(on(0, 2) && stp(0, 2)[SLP_S_NOTE] == 52);  /* set at once, on the key down */
    CHECK(STEP(2, 0) == OK);
    const uint8_t *s = stp(0, 2);
    CHECK(on(0, 2) && s[SLP_S_NOTE] == 52 && s[SLP_S_N] == 1 && s[SLP_S_VEL] == 100);
    CHECK(st()[SLS_HELD_N] == 0 && st()[SLS_HELD_STEP] == 0xFF);
    return fresh_ok();
}
static void test_tap_empty_sets_last_note(void) { CHECK_FRESH(tap_empty_sets_last_note_body); }

static uint64_t tap_set_clears_body(void)
{
    setup();
    put_step(0, 4, 60, 100, 5, SLP_FC_FILL);
    put_locks(0, 4, 1, 5, 20);                        /* (5: P_ED_FLT, the FLT envelope) */
    CHECK(VIEW(SLV_STEPS) == OK);
    CHECK(STEP(4, 1) == OK);
    CHECK(on(0, 4));                                  /* goes on the key up */
    CHECK(STEP(4, 0) == OK);
    CHECK(!on(0, 4));
    CHECK(micro(0, 4) == 0 && fill(0, 4) == SLP_FC_NORM && locks_on(0, 4) == 0);   /* an empty step keeps none */
    return fresh_ok();
}
static void test_tap_set_clears(void) { CHECK_FRESH(tap_set_clears_body); }

static uint64_t hold_edit_keeps_body(void)
{
    setup();
    put_step(0, 2, 52, 100, 0, 0);
    CHECK(VIEW(SLV_STEPS) == OK);
    CHECK(STEP(2, 1) == OK);
    CHECK(val(0) == 52);                              /* held: NOTE is the step note */
    CHECK(EDIT_ADD(SLE_H_NOTE, 2) == OK);
    CHECK(val(0) == 54);
    CHECK(STEP(2, 0) == OK);
    CHECK(on(0, 2) && stp(0, 2)[SLP_S_NOTE] == 54);  /* edited while held: kept */
    return fresh_ok();
}
static void test_hold_edit_keeps(void) { CHECK_FRESH(hold_edit_keeps_body); }

static uint64_t two_held_edit_both_body(void)
{
    setup();
    put_step(0, 1, 60, 100, 0, 0);
    put_step(0, 3, 62, 80, 0, 0);
    CHECK(VIEW(SLV_STEPS) == OK);
    CHECK(STEP(1, 1) == OK && STEP(3, 1) == OK);
    CHECK(st()[SLS_HELD_N] == 2 && st()[SLS_HELD_STEP] == 1);
    CHECK(val(1) == 100);                             /* VEL of the first held */
    CHECK(EDIT_SET(SLE_H_VEL, 60) == OK);
    CHECK(stp(0, 1)[SLP_S_VEL] == 60 && stp(0, 3)[SLP_S_VEL] == 60 && val(1) == 60);
    CHECK(EDIT_SET(SLE_H_VEL, 0) == BAD && EDIT_SET(SLE_H_VEL, 128) == BAD);   /* 1..127 */
    CHECK(EDIT_SET(SLE_H_RAT, 2) == OK);
    CHECK(val(2) == 2 && (stp(0, 3)[SLP_S_RAT] & 3) == 2);
    CHECK(STEP(1, 0) == OK && STEP(3, 0) == OK);
    CHECK(on(0, 1) && on(0, 3));
    return fresh_ok();
}
static void test_two_held_edit_both(void) { CHECK_FRESH(two_held_edit_both_body); }

/* the lock parameter walked to the one labelled CUT (track 0 ANALOG: its engine parameter CUT) */
static int lockpar_to_cut(void)
{
    for (int i = 0; i < 128; i++) {
        if (!strncmp((const char *)st() + SLS_TXT(0), "CUT", 4)) return 1;
        CHECK(EDIT_ADD(SLE_H_LOCKPAR, 1) == OK);
    }
    return 0;
}

static uint64_t lock_set_and_text_body(void)
{
    setup();
    CHECK(VIEW(SLV_STEPS) == OK);
    CHECK(STEP(0, 1) == OK);
    CHECK(txt_is(0, "FLT") && txt_is(1, "--"));      /* the lock parameter starts at the FLT envelope; no lock */
    CHECK(lockpar_to_cut());
    int par = val(4), p = -1, v = -1;
    CHECK(txt_is(1, "--") && val(7) == 0);
    CHECK(EDIT_SET(SLE_H_LOCKVAL, 30) == OK);
    CHECK(lock_of(0, 0, &p, &v) && p == par && v == 30);
    CHECK(txt_is(0, "CUT") && txt_is(1, "132"));     /* param_format: CUTOFF_HZ[30] = 132 Hz (SLOOP: no unit there) */
    CHECK(val(5) == 30 && val(7) == 1);
    CHECK(EDIT_SET(SLE_H_LOCKVAL, 128) == BAD);      /* CUT is 0..127 */
    CHECK(EDIT_SET(SLE_H_LOCKPAR, 200) == BAD);
    CHECK(STEP(0, 0) == OK);
    CHECK(on(0, 0) && locks_on(0, 0) == 1);
    return fresh_ok();
}
static void test_lock_set_and_text(void) { CHECK_FRESH(lock_set_and_text_body); }

/* (carry from Task 7) a huge LOCKPAR ADD walks as far as that many ADDs of one, in bounded work: synth and drums */
static uint64_t lockpar_add_bounded_body(void)
{
    setup();
    for (int k = 0; k < 4; k += 3) {
        CHECK(slc(SLC_SELECT, (uint8_t)k, 0, 0, 0, 0) == OK);
        CHECK(VIEW(SLV_STEPS) == OK && STEP(0, 1) == OK);
        CHECK(EDIT_ADD(SLE_H_LOCKPAR, 1) == OK);                /* (onto one this track can lock) */
        int start = val(4), one, big, back, bad = 0;
        for (int i = 0; i < 32767; i++) bad += EDIT_ADD(SLE_H_LOCKPAR, 1) != OK;
        one = val(4);
        CHECK(bad == 0);
        CHECK(EDIT_SET(SLE_H_LOCKPAR, start) == OK);
        CHECK(EDIT_ADD(SLE_H_LOCKPAR, 32767) == OK);
        big = val(4);
        CHECK(EDIT_ADD(SLE_H_LOCKPAR, -32767) == OK);
        back = val(4);
        CHECK(big == one && back == start);
        CHECK(EDIT_ADD(SLE_H_LOCKPAR, -32768) == OK);         /* (the most negative i16) */
        CHECK(STEP(0, 0) == OK);
    }
    return fresh_ok();
}
static void test_lockpar_add_bounded(void) { CHECK_FRESH(lockpar_add_bounded_body); }

static uint64_t lock_full_msg_body(void)
{
    setup();
    put_locks(0, 16, 24, 5, 10);                      /* 24 locks, every slot, on steps 16..39 */
    CHECK(VIEW(SLV_STEPS) == OK);
    CHECK(val(4) == 24);
    CHECK(STEP(0, 1) == OK);
    CHECK(EDIT_ADD(SLE_H_LOCKVAL, 1) == OK);
    CHECK(msg_is("NO LOCK LEFT"));
    CHECK(locks_on(0, 0) == 0);
    return fresh_ok();
}
static void test_lock_full_msg(void) { CHECK_FRESH(lock_full_msg_body); }

static uint64_t fill_cycle_body(void)
{
    setup();
    CHECK(VIEW(SLV_STEPS) == OK);
    CHECK(STEP(0, 1) == OK);
    CHECK(EDIT_ADD(SLE_H_FILL, 1) == OK);
    CHECK(msg_is("FILL ONLY") && fill(0, 0) == SLP_FC_FILL && val(6) == 1);
    CHECK(EDIT_ADD(SLE_H_FILL, 1) == OK);
    CHECK(msg_is("NO FILL") && fill(0, 0) == SLP_FC_NOFILL && val(6) == 2);
    CHECK(EDIT_ADD(SLE_H_FILL, 1) == OK);
    CHECK(msg_is("FILL: NORMAL") && fill(0, 0) == SLP_FC_NORM && val(6) == 0);
    CHECK(EDIT_ADD(SLE_H_FILL, -1) == OK);            /* back round */
    CHECK(msg_is("NO FILL") && fill(0, 0) == SLP_FC_NOFILL);
    CHECK(EDIT_SET(SLE_H_FILL, 1) == OK && fill(0, 0) == SLP_FC_FILL);
    CHECK(EDIT_SET(SLE_H_FILL, 3) == BAD);
    return fresh_ok();
}
static void test_fill_cycle(void) { CHECK_FRESH(fill_cycle_body); }

static uint64_t held_clear_body(void)
{
    setup();
    CHECK(VIEW(SLV_STEPS) == OK);
    CHECK(STEP(0, 1) == OK);
    CHECK(EDIT_ADD(SLE_H_NUDGE, 3) == OK);
    CHECK(EDIT_SET(SLE_H_LOCKVAL, 10) == OK);
    CHECK(micro(0, 0) == 3 && locks_on(0, 0) == 1 && val(3) == 3);
    CHECK(EDIT_SET(SLE_H_NUDGE, 40) == BAD);          /* -32..31 */
    CHECK(slc(SLC_EDIT, SLE_H_CLEAR, SLC_MODE_SET, 0, 0, 0) == OK);
    CHECK(micro(0, 0) == 0 && locks_on(0, 0) == 0 && on(0, 0));
    CHECK(msg_is("NUDGE, LOCKS, FILL CLEARED"));
    CHECK(slc(SLC_EDIT, SLE_H_CLEAR, SLC_MODE_SET, 0, 0, 0) == OK);
    CHECK(msg_is("NO NUDGE, LOCK OR FILL"));
    return fresh_ok();
}
static void test_held_clear(void) { CHECK_FRESH(held_clear_body); }

static uint64_t view_change_releases_held_keeps_step_body(void)
{
    setup();
    put_step(0, 2, 60, 100, 0, 0);
    CHECK(VIEW(SLV_STEPS) == OK);
    CHECK(STEP(2, 1) == OK);                          /* a set step held: marked to clear on its key up */
    CHECK(st()[SLS_HELD_N] == 1);
    CHECK(VIEW(SLV_TRACKS) == OK);
    CHECK(on(0, 2));                                  /* released, the step stays */
    CHECK(st()[SLS_HELD_N] == 0 && st()[SLS_HELD_STEP] == 0xFF);
    CHECK(VIEW(SLV_STEPS) == OK);
    CHECK(STEP(2, 0) == OK);                          /* its late key up does nothing */
    CHECK(on(0, 2) && st()[SLS_HELD_N] == 0);
    CHECK(EDIT_ADD(SLE_H_NOTE, 1) == BAD);            /* nothing held is left behind */
    return fresh_ok();
}
static void test_view_change_releases_held_keeps_step(void) { CHECK_FRESH(view_change_releases_held_keeps_step_body); }

static uint64_t track_change_releases_held_body(void)
{
    setup();
    put_step(0, 2, 60, 100, 0, 0);
    CHECK(VIEW(SLV_STEPS) == OK);
    CHECK(STEP(2, 1) == OK);
    CHECK(slc(SLC_SELECT, 1, 0, 0, 0, 0) == OK);
    CHECK(on(0, 2) && st()[SLS_HELD_N] == 0 && st()[SLS_HELD_STEP] == 0xFF);
    CHECK(EDIT_ADD(SLE_H_NOTE, 1) == BAD);
    CHECK(slc(SLC_SELECT, 0, 0, 0, 0, 0) == OK);
    CHECK(STEP(2, 0) == OK);
    CHECK(on(0, 2) && stp(0, 2)[SLP_S_NOTE] == 60);
    return fresh_ok();
}
static void test_track_change_releases_held(void) { CHECK_FRESH(track_change_releases_held_body); }

static uint64_t drum_tap_uses_pen_lane_body(void)
{
    setup();
    CHECK(slc(SLC_SELECT, SLC_DRUMS, 0, 0, 0, 0) == OK);
    CHECK(VIEW(SLV_STEPS) == OK);
    CHECK(EDIT_SET(SLE_PEN, 5) == OK);
    CHECK(val(0) == 5 && txt_is(0, "OPEN"));
    tap(0);
    const uint8_t *d = stp(SLC_DRUMS, 0);
    CHECK(d[SLP_D_ON] == 0x20 && d[SLP_D_ON + 1] == 0);                       /* lane 5 alone */
    CHECK(((d[SLP_D_LVL + 1] >> 2) & 3) == SLP_LV_NORM);                      /* lane 5: byte 1, bits 2..3 */
    CHECK(STEP(0, 1) == OK);
    CHECK(val(1) == 2);                               /* LEVEL: NORM (0 GHOST .. 3 HARD) */
    CHECK(EDIT_ADD(SLE_H_VEL, 1) == OK);
    CHECK(((stp(SLC_DRUMS, 0)[SLP_D_LVL + 1] >> 2) & 3) == SLP_LV_HARD && val(1) == 3);
    CHECK(STEP(0, 0) == OK);
    CHECK(stp(SLC_DRUMS, 0)[SLP_D_ON] == 0x20);       /* edited: kept */
    CHECK(EDIT_SET(SLE_PEN, 16) == BAD);              /* lanes 0..15 */
    return fresh_ok();
}
static void test_drum_tap_uses_pen_lane(void) { CHECK_FRESH(drum_tap_uses_pen_lane_body); }

static uint64_t step_beyond_len_badarg_body(void)
{
    setup();
    CHECK(VIEW(SLV_STEPS) == OK);
    CHECK(core_param(0, SL_P_SLEN) == 16);
    uint32_t d = core_track_digest(0);
    CHECK(STEP(16, 1) == BAD);
    CHECK(STEP(16, 0) == BAD);
    CHECK(STEP(64, 1) == BAD);
    CHECK(STEP(0, 2) == BAD);
    CHECK(core_track_digest(0) == d);
    CHECK(st()[SLS_HELD_N] == 0);
    return fresh_ok();
}
static void test_step_beyond_len_badarg(void) { CHECK_FRESH(step_beyond_len_badarg_body); }

static uint64_t held_field_without_held_badarg_body(void)
{
    setup();
    put_step(0, 0, 60, 100, 0, 0);
    CHECK(VIEW(SLV_STEPS) == OK);
    uint32_t d = core_track_digest(0);
    for (uint8_t f = SLE_H_NOTE; f <= SLE_H_CLEAR; f++) {
        CHECK(EDIT_SET(f, 1) == BAD);
        CHECK(EDIT_ADD(f, 1) == BAD);
    }
    CHECK(core_track_digest(0) == d);
    CHECK(EDIT_SET(SLE_PEN, 64) == OK);               /* the pen needs no step */
    CHECK(val(0) == 64 && txt_is(0, "E4"));
    CHECK(EDIT_SET(SLE_PEN, 128) == BAD);             /* notes 0..127 */
    tap(1);
    CHECK(stp(0, 1)[SLP_S_NOTE] == 64);
    return fresh_ok();
}
static void test_held_field_without_held_badarg(void) { CHECK_FRESH(held_field_without_held_badarg_body); }

static uint64_t one_undo_per_opening_body(void)
{
    setup();
    CHECK(VIEW(SLV_STEPS) == OK);
    tap(1);
    tap(2);
    CHECK(on(0, 1) && on(0, 2));
    CHECK(slc(SLC_UNDO, 0, 0, 0, 0, 0) == OK);
    CHECK(!on(0, 1) && !on(0, 2));                    /* one opening, one undo */
    CHECK(slc(SLC_UNDO, 1, 0, 0, 0, 0) == OK);
    CHECK(on(0, 1) && on(0, 2));
    CHECK(VIEW(SLV_TRACKS) == OK);
    CHECK(VIEW(SLV_STEPS) == OK);
    tap(5);
    CHECK(slc(SLC_UNDO, 0, 0, 0, 0, 0) == OK);
    CHECK(!on(0, 5) && on(0, 1) && on(0, 2));         /* the second opening only */
    return fresh_ok();
}
static void test_one_undo_per_opening(void) { CHECK_FRESH(one_undo_per_opening_body); }

static uint64_t counts_body(void)
{
    setup();
    put_step(0, 1, 60, 100, 4, 0);
    put_step(0, 2, 60, 100, 0, SLP_FC_FILL);
    put_step(0, 3, 60, 100, -2, SLP_FC_NOFILL);
    put_locks(0, 1, 3, 5, 10);                        /* steps 1, 2, 3 */
    CHECK(VIEW(SLV_STEPS) == OK);
    CHECK(val(1) == core_param(0, SL_P_SDIV) && val(2) == core_param(0, SL_P_SSWING) && val(3) == 16);
    CHECK(val(4) == 3);                               /* locks */
    CHECK(val(5) == 2);                               /* steps with a fill condition */
    CHECK(val(6) == 2);                               /* nudged steps */
    return fresh_ok();
}
static void test_counts(void) { CHECK_FRESH(counts_body); }

static uint64_t held_max_four_body(void)
{
    setup();
    CHECK(VIEW(SLV_STEPS) == OK);
    for (uint8_t i = 0; i < 4; i++) CHECK(STEP(i, 1) == OK);
    CHECK(STEP(4, 1) == OK);                          /* a fifth: nothing */
    CHECK(st()[SLS_HELD_N] == 4 && !on(0, 4));
    CHECK(STEP(4, 0) == OK);
    for (uint8_t i = 0; i < 4; i++) CHECK(STEP(i, 0) == OK);
    CHECK(st()[SLS_HELD_N] == 0 && on(0, 0) && on(0, 3) && !on(0, 4));
    CHECK(VIEW(SLV_TRACKS) == OK);
    CHECK(STEP(6, 1) == OK && !on(0, 6) && st()[SLS_HELD_N] == 0);   /* off the SEQ layer: nothing */
    return fresh_ok();
}
static void test_held_max_four(void) { CHECK_FRESH(held_max_four_body); }

/* VEL accelerates as a fast knob turn does (accel), timed by the blocks rendered: presses 0.2 s apart move one
 * each; a burst with no time between them goes faster from the third */
static uint64_t vel_accel_body(void)
{
    setup();
    put_step(0, 0, 60, 100, 0, 0);
    CHECK(VIEW(SLV_STEPS) == OK);
    CHECK(STEP(0, 1) == OK);
    for (int i = 0; i < 4; i++) { blocks(276); CHECK(EDIT_ADD(SLE_H_VEL, -1) == OK); }
    CHECK(stp(0, 0)[SLP_S_VEL] == 96);
    CHECK(EDIT_ADD(SLE_H_VEL, -1) == OK && EDIT_ADD(SLE_H_VEL, -1) == OK && EDIT_ADD(SLE_H_VEL, -1) == OK);
    CHECK(stp(0, 0)[SLP_S_VEL] < 93);
    return fresh_ok();
}
static void test_vel_accel(void) { CHECK_FRESH(vel_accel_body); }

int main(void)
{
    RUN(test_tap_empty_sets_last_note);
    RUN(test_tap_set_clears);
    RUN(test_hold_edit_keeps);
    RUN(test_two_held_edit_both);
    RUN(test_lock_set_and_text);
    RUN(test_lock_full_msg);
    RUN(test_lockpar_add_bounded);
    RUN(test_fill_cycle);
    RUN(test_held_clear);
    RUN(test_view_change_releases_held_keeps_step);
    RUN(test_track_change_releases_held);
    RUN(test_drum_tap_uses_pen_lane);
    RUN(test_step_beyond_len_badarg);
    RUN(test_held_field_without_held_badarg);
    RUN(test_one_undo_per_opening);
    RUN(test_counts);
    RUN(test_held_max_four);
    RUN(test_vel_accel);
    T_DONE();
}
