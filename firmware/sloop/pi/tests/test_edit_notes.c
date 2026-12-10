/* SPDX-License-Identifier: GPL-3.0-only */
/* The edit port (sloop_edit.c), part 3: SEQ > NOTES (SLOOP ui.c, ui_input.c): the note under edit (the cursor), its
 * PITCH, LEN and FORCE, the sheet (SLIDE, NUDGE, FILL, MOVE, COPY, DELETE), the step entry from the notes played, and
 * PATTERN's values. Through sloop_command, sloop_event (the Next keys), sloop_state and the pattern image, on the host
 * core. Each test runs in a fresh process: SLOOP keeps global state. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "fresh.h"
#include "slnx.h"
#include "sloop_cmd.h"
#include "sloop_state.h"
#include "sloop_pattern.h"
#include "sloop_ids.h"
#include "../src/sloop_core.h"
#include "../src/sloop_engine_cmd.h"

/* SLOOP firmware/host/preview.c: a step of a track, written from its transfer buffer */
uint8_t *preview_buffer(void);
void     preview_step(uint32_t k, uint32_t i);

/* SLOOP core.h enum values the tests set through core_set_param (P_VOICE sits two before P_PAN, P_CHORD after the
 * SLICER four, P_TRANS just before P_SLEN): checked against their ranges below (P_TRANS: in setup) */
#define P_VOICE (SL_P_PAN - 2)
#define P_CHORD (SL_P_PAN + 10)
#define P_TRANS (SL_P_SLEN - 1)
#define V_POLY  0
#define V_MONO  1

#define FRESH_OK 0x600dULL
static int fresh_base;
static uint64_t fresh_ok(void) { fflush(stdout); return t_fail != fresh_base ? 1 : FRESH_OK; }
#define CHECK_FRESH(body) do { fresh_base = t_fail; CHECK(in_fresh_process(body) == FRESH_OK); } while (0)

static uint8_t g_seq;
static uint8_t slc(uint8_t op, uint8_t a0, uint8_t a1, uint8_t a2, uint8_t a3, uint8_t a4)
{
    uint8_t c[SLNX_CMD_LEN] = { g_seq++, op, a0, a1, a2, a3, a4, 0 };
    unsigned sum = SLNX_CMD_SUM_SEED;
    for (int i = 0; i < SLNX_CMD_LEN - 1; i++) sum += c[i];
    c[SLNX_CMD_LEN - 1] = (uint8_t)sum;
    return sloop_command(c);
}
#define LO(v) ((uint8_t)((uint16_t)(int16_t)(v) & 0xFF))
#define HI(v) ((uint8_t)((uint16_t)(int16_t)(v) >> 8))
#define EDIT_SET(f, v) slc(SLC_EDIT, (f), SLC_MODE_SET, LO(v), HI(v), 0)
#define EDIT_ADD(f, v) slc(SLC_EDIT, (f), SLC_MODE_ADD, LO(v), HI(v), 0)
#define PARAM_SET(k, id, v) slc(SLC_PARAM, (k), (id), SLC_MODE_SET, LO(v), HI(v))
#define VIEW(v)        slc(SLC_VIEW, (v), 0, 0, 0, 0)
#define OK             SLNX_RS_OK
#define BAD            SLNX_RS_BADARG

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
/* the new project's stop (transport_req 2) is taken by the first block, as nextboxd's blocks run before any op.
 * TRANSP 0 on track 0: its power-on sound (808 BOOM) has -24, which the keys play (seq.c kb_pitch), two octaves down */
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
static int cursor(void) { return val(0); }
static int note_k(void) { return val(1); }

/* the pattern image of track k (proto/sloop_pattern.h) */
static uint8_t g_img[SLP_IMAGE_LEN];
static const uint8_t *img(uint32_t k) { CHECK(core_pattern_image(k, g_img, sizeof g_img) == SLP_IMAGE_LEN); return g_img; }
static const uint8_t *stp(uint32_t k, uint32_t i) { return img(k) + SLP_STEPS + SLP_STEP_LEN * i; }
static int on(uint32_t k, uint32_t i) { const uint8_t *s = stp(k, i); return s[SLP_S_TIME] == SLP_ST_NOTE && s[SLP_S_N]; }
static int nn(uint32_t k, uint32_t i) { return stp(k, i)[SLP_S_N]; }
static int note(uint32_t k, uint32_t i, int j) { return stp(k, i)[SLP_S_NOTE + j]; }
static int micro(uint32_t k, uint32_t i) { return (int8_t)img(k)[SLP_MICRO + i]; }
static int fill(uint32_t k, uint32_t i) { return (img(k)[SLP_FILL + i / 4] >> (2 * (i % 4))) & 3; }

/* a step on synth track k: up to 4 notes (0 = none), its time (0 NOTE, 1 TIE, 2 REST), nudge and fill condition */
static void put(uint32_t k, uint32_t i, int time, uint8_t n0, uint8_t n1, uint8_t n2, int8_t nudge, uint8_t fc)
{
    uint8_t *b = preview_buffer();
    memset(b, 0, 12);
    b[0] = n0; b[1] = n1; b[2] = n2;
    b[4] = (uint8_t)((n0 != 0) + (n1 != 0) + (n2 != 0));
    b[5] = (uint8_t)time; b[7] = 100; b[10] = (uint8_t)nudge; b[11] = fc;
    preview_step(k, i);
}
static void put_note(uint32_t k, uint32_t i, uint8_t n0) { put(k, i, 0, n0, 0, 0, 0, 0); }
static void put_tie(uint32_t k, uint32_t i) { put(k, i, 1, 0, 0, 0, 0, 0); }
/* a Next key on the selected track (proto/sloop_cmd.h SLK_*): pitch n down (1) or up (0) on the play layer at octave
 * 0, then a block (each key event in a block of its own) */
static void play(uint32_t n, uint32_t o)
{
    uint8_t e[4] = { o ? SLNX_EV_ON : SLNX_EV_OFF, (uint8_t)n, SLK_L_PLAY | 3 << SLK_OCT_SHIFT, 0 };
    sloop_event(e);
    blocks(1);
}

/* ------------------------------------------------------------------------------------------------------------ */
static uint64_t cursor_walks_chord_body(void)
{
    setup();
    put(0, 0, 0, 60, 64, 67, 0, 0);                   /* C E G */
    CHECK(VIEW(SLV_NOTES) == OK);
    CHECK(cursor() == 0 && note_k() == 0 && val(2) == 3 && val(3) == 60 && txt_is(0, "C4"));
    CHECK(EDIT_ADD(SLE_N_CURSOR, 1) == OK);
    CHECK(cursor() == 0 && note_k() == 1 && val(2) == 3 && val(3) == 64 && txt_is(0, "E4"));
    CHECK(EDIT_ADD(SLE_N_CURSOR, 1) == OK);
    CHECK(cursor() == 0 && note_k() == 2 && val(3) == 67);
    CHECK(EDIT_ADD(SLE_N_CURSOR, 1) == OK);           /* the empty step after the chord */
    CHECK(cursor() == 1 && note_k() == 0 && val(2) == 0 && txt_is(0, "--"));
    CHECK(EDIT_ADD(SLE_N_CURSOR, -1) == OK);          /* back: onto the chord last note */
    CHECK(cursor() == 0 && note_k() == 2);
    CHECK(EDIT_ADD(SLE_N_CURSOR, -1) == OK);
    CHECK(cursor() == 0 && note_k() == 1);
    CHECK(EDIT_SET(SLE_N_CURSOR, 15) == OK && cursor() == 15);
    CHECK(EDIT_ADD(SLE_N_CURSOR, 1) == OK && cursor() == 0);   /* wraps in the pattern (16 steps) */
    CHECK(EDIT_SET(SLE_N_CURSOR, 16) == BAD && cursor() == 0); /* at the length: outside the pattern */
    return fresh_ok();
}
static void test_cursor_walks_chord(void) { CHECK_FRESH(cursor_walks_chord_body); }

static uint64_t cursor_skips_tie_body(void)
{
    setup();
    put_note(0, 0, 60);
    put_tie(0, 1);
    put_tie(0, 2);
    put_note(0, 3, 62);
    CHECK(VIEW(SLV_NOTES) == OK);
    CHECK(val(4) == 3);                               /* LEN: the note and its TIEs */
    CHECK(EDIT_ADD(SLE_N_CURSOR, 1) == OK);
    CHECK(cursor() == 3 && val(3) == 62);
    CHECK(EDIT_ADD(SLE_N_CURSOR, -1) == OK);
    CHECK(cursor() == 0);
    return fresh_ok();
}
static void test_cursor_skips_tie(void) { CHECK_FRESH(cursor_skips_tie_body); }

static uint64_t pitch_empty_step_takes_last_note_body(void)
{
    setup();
    play(52, 1);                                      /* E3 played on TRACKS */
    play(52, 0);
    CHECK(VIEW(SLV_NOTES) == OK);
    CHECK(!on(0, 0) && val(2) == 0);
    CHECK(EDIT_ADD(SLE_N_PITCH, 1) == OK);            /* an empty step gets the last note */
    CHECK(on(0, 0) && nn(0, 0) == 1 && note(0, 0, 0) == 52);
    CHECK(val(3) == 52 && txt_is(0, "E3") && val(4) == 1);
    CHECK(EDIT_ADD(SLE_N_PITCH, 2) == OK && note(0, 0, 0) == 54);
    CHECK(EDIT_SET(SLE_N_PITCH, 70) == OK && note(0, 0, 0) == 70);
    CHECK(EDIT_SET(SLE_N_PITCH, 128) == BAD && EDIT_SET(SLE_N_PITCH, 0) == BAD && note(0, 0, 0) == 70);
    CHECK(EDIT_ADD(SLE_N_PITCH, -100) == OK && note(0, 0, 0) == 1);   /* clamped 1..127 */
    return fresh_ok();
}
static void test_pitch_empty_step_takes_last_note(void) { CHECK_FRESH(pitch_empty_step_takes_last_note_body); }

static uint64_t len_message_end_of_pattern_body(void)
{
    setup();
    put_note(0, 15, 60);                              /* the last step of 16 */
    CHECK(VIEW(SLV_NOTES) == OK);
    CHECK(EDIT_SET(SLE_N_CURSOR, 15) == OK);
    CHECK(EDIT_ADD(SLE_N_LEN, 1) == OK);
    CHECK(msg_is("END OF PATTERN") && val(4) == 1);
    CHECK(EDIT_SET(SLE_N_CURSOR, 13) == OK);
    CHECK(EDIT_ADD(SLE_N_LEN, 1) == OK && val(4) == 0);   /* an empty step: LEN does nothing */
    put_note(0, 13, 60);
    CHECK(EDIT_ADD(SLE_N_LEN, 1) == OK && val(4) == 2);
    CHECK(stp(0, 14)[SLP_S_TIME] == SLP_ST_TIE);
    CHECK(EDIT_SET(SLE_N_LEN, 1) == OK && val(4) == 1 && stp(0, 14)[SLP_S_TIME] != SLP_ST_TIE);
    CHECK(EDIT_SET(SLE_N_LEN, 0) == BAD && EDIT_SET(SLE_N_LEN, 65) == BAD);
    return fresh_ok();
}
static void test_len_message_end_of_pattern(void) { CHECK_FRESH(len_message_end_of_pattern_body); }

static uint64_t len_mono_message_body(void)
{
    setup();
    core_set_param(0, P_VOICE, V_MONO);
    CHECK(core_param(0, P_VOICE) == V_MONO);
    put_note(0, 0, 60);
    put_note(0, 1, 64);                               /* a note ahead, on a MONO sound */
    CHECK(VIEW(SLV_NOTES) == OK);
    CHECK(EDIT_ADD(SLE_N_LEN, 1) == OK);
    CHECK(msg_is("MONO: SET VOICE POLY") && val(4) == 1);
    core_set_param(0, P_VOICE, V_POLY);               /* POLY: the note goes on under the next one */
    CHECK(EDIT_ADD(SLE_N_LEN, 1) == OK && val(4) == 2 && nn(0, 1) == 2);
    return fresh_ok();
}
static void test_len_mono_message(void) { CHECK_FRESH(len_mono_message_body); }

static uint64_t force_acc_body(void)
{
    setup();
    put_note(0, 0, 60);
    CHECK(VIEW(SLV_NOTES) == OK);
    CHECK(val(5) == 2);                               /* NORM */
    CHECK(EDIT_SET(SLE_N_FORCE, 4) == OK);
    CHECK((stp(0, 0)[SLP_S_FLAGS] & 1) && val(5) == 4);   /* SF_ACCENT */
    CHECK(EDIT_ADD(SLE_N_FORCE, -1) == OK);           /* HARD: the accent goes */
    CHECK(!(stp(0, 0)[SLP_S_FLAGS] & 1) && val(5) == 3);
    CHECK(EDIT_ADD(SLE_N_FORCE, -5) == OK && val(5) == 2);   /* one choice per op, by the sign */
    CHECK(EDIT_SET(SLE_N_FORCE, 5) == BAD);
    return fresh_ok();
}
static void test_force_acc(void) { CHECK_FRESH(force_acc_body); }

static uint64_t entry_writes_and_advances_body(void)
{
    setup();
    core_poly_sustain(0);
    CHECK(VIEW(SLV_NOTES) == OK);
    CHECK(cursor() == 0);
    play(60, 1);
    play(64, 1);
    CHECK(on(0, 0) && nn(0, 0) == 2 && cursor() == 0);  /* written as they go down */
    play(60, 0);
    CHECK(cursor() == 0);                             /* E still held */
    play(64, 0);
    CHECK(note(0, 0, 0) == 60 && note(0, 0, 1) == 64 && nn(0, 0) == 2);
    CHECK(cursor() == 1);                             /* STEP ADVANCE */
    play(67, 1);
    play(67, 0);
    CHECK(on(0, 1) && nn(0, 1) == 1 && note(0, 1, 0) == 67 && cursor() == 2);
    CHECK(slc(SLC_UNDO, 0, 0, 0, 0, 0) == OK);        /* one undo per note entered */
    CHECK(!on(0, 1) && on(0, 0));
    return fresh_ok();
}
static void test_entry_writes_and_advances(void) { CHECK_FRESH(entry_writes_and_advances_body); }

static uint64_t entry_mono_and_chord_body(void)
{
    setup();
    core_set_param(0, P_VOICE, V_MONO);
    CHECK(VIEW(SLV_NOTES) == OK);
    play(60, 1);
    play(64, 1);                                      /* MONO: the last one */
    play(60, 0);
    play(64, 0);
    CHECK(nn(0, 0) == 1 && note(0, 0, 0) == 64 && cursor() == 1);
    core_set_param(0, P_VOICE, V_POLY);
    core_set_param(0, P_CHORD, 1);                    /* chord mode TRIAD; SCL off: seq.c chord_notes uses MIN */
    CHECK(core_param(0, P_CHORD) == 1);
    play(60, 1);
    play(60, 0);
    CHECK(nn(0, 1) == 3 && note(0, 1, 0) == 60 && note(0, 1, 1) == 63 && note(0, 1, 2) == 67 && cursor() == 2);
    core_note(1, 62, 1);                              /* another track (a MIDI keyboard): not the step entry */
    core_note(1, 62, 0);
    CHECK(!on(0, 2) && cursor() == 2);
    return fresh_ok();
}
static void test_entry_mono_and_chord(void) { CHECK_FRESH(entry_mono_and_chord_body); }

static uint64_t entry_off_when_armed_body(void)
{
    setup();
    put_note(0, 10, 72);                              /* not empty: REC records at the tempo */
    CHECK(VIEW(SLV_NOTES) == OK);
    CHECK(EDIT_SET(SLE_N_CURSOR, 5) == OK);
    CHECK(slc(SLC_REC, SLR_TOGGLE, 0, 0, 0, 0) == OK);
    CHECK(st()[SLS_REC] & SLS_R_ARMED);
    play(60, 1);
    play(60, 0);
    CHECK(!on(0, 5) && cursor() == 5);                /* the keys record live instead */
    CHECK(VIEW(SLV_TRACKS) == OK);                    /* off NOTES: no entry either */
    CHECK(slc(SLC_REC, SLR_TOGGLE, 0, 0, 0, 0) == OK);
    play(62, 1);
    play(62, 0);
    CHECK(!on(0, 5));
    return fresh_ok();
}
static void test_entry_off_when_armed(void) { CHECK_FRESH(entry_off_when_armed_body); }

/* a change of screen lets go of the entry (ed_release): its step stays, the cursor stays, nothing is held after */
static uint64_t entry_ends_on_view_change_body(void)
{
    setup();
    core_poly_sustain(0);
    CHECK(VIEW(SLV_NOTES) == OK);
    play(60, 1);
    CHECK(on(0, 0));
    CHECK(VIEW(SLV_TRACKS) == OK && VIEW(SLV_NOTES) == OK);
    play(60, 0);                                      /* let go on the new opening: no advance */
    CHECK(cursor() == 0 && on(0, 0) && nn(0, 0) == 1);
    play(62, 1);                                      /* a new entry: the step written again */
    play(62, 0);
    CHECK(nn(0, 0) == 1 && note(0, 0, 0) == 62 && cursor() == 1);
    return fresh_ok();
}
static void test_entry_ends_on_view_change(void) { CHECK_FRESH(entry_ends_on_view_change_body); }

static uint64_t move_and_copy_body(void)
{
    setup();
    put(0, 2, 0, 60, 0, 0, 5, SLP_FC_FILL);
    CHECK(VIEW(SLV_NOTES) == OK);
    CHECK(EDIT_SET(SLE_N_CURSOR, 2) == OK);
    CHECK(val(7) == 5 && val(8) == SLP_FC_FILL);
    CHECK(EDIT_SET(SLE_N_MOVE, 1) == OK);
    CHECK(!on(0, 2) && micro(0, 2) == 0 && fill(0, 2) == SLP_FC_NORM);
    CHECK(on(0, 3) && note(0, 3, 0) == 60 && micro(0, 3) == 5 && fill(0, 3) == SLP_FC_FILL);
    CHECK(cursor() == 3);
    CHECK(EDIT_SET(SLE_N_MOVE, 2) == BAD && EDIT_SET(SLE_N_MOVE, 0) == BAD && on(0, 3));
    CHECK(EDIT_SET(SLE_N_COPY, 0) == OK);
    CHECK(msg_is("COPIED") && cursor() == 4);
    CHECK(on(0, 3) && on(0, 4) && note(0, 4, 0) == 60 && micro(0, 4) == 5 && fill(0, 4) == SLP_FC_FILL);
    put_note(0, 5, 62);
    CHECK(EDIT_ADD(SLE_N_MOVE, 1) == OK);
    CHECK(msg_is("NO ROOM") && cursor() == 4);
    CHECK(EDIT_SET(SLE_N_CURSOR, 8) == OK);
    CHECK(EDIT_ADD(SLE_N_MOVE, -1) == OK && msg_is("NO NOTE"));
    return fresh_ok();
}
static void test_move_and_copy(void) { CHECK_FRESH(move_and_copy_body); }

static uint64_t delete_note_body(void)
{
    setup();
    put(0, 0, 0, 60, 64, 0, 0, 0);
    CHECK(VIEW(SLV_NOTES) == OK);
    CHECK(EDIT_ADD(SLE_N_CURSOR, 1) == OK && note_k() == 1);
    CHECK(EDIT_SET(SLE_N_DELETE, 0) == OK);           /* a chord: that note only */
    CHECK(msg_is("NOTE DELETED") && nn(0, 0) == 1 && note(0, 0, 0) == 60 && note_k() == 0);
    CHECK(EDIT_SET(SLE_N_DELETE, 0) == OK);
    CHECK(msg_is("NOTE DELETED") && !on(0, 0));
    CHECK(EDIT_SET(SLE_N_DELETE, 0) == OK && msg_is("NO NOTE"));
    CHECK(slc(SLC_UNDO, 0, 0, 0, 0, 0) == OK);        /* (the empty press marked: nothing comes back) */
    CHECK(!on(0, 0));
    return fresh_ok();
}
static void test_delete_note(void) { CHECK_FRESH(delete_note_body); }

static uint64_t delete_undo_body(void)
{
    setup();
    put_note(0, 0, 60);
    CHECK(VIEW(SLV_NOTES) == OK);
    CHECK(EDIT_ADD(SLE_N_PITCH, 2) == OK);
    CHECK(EDIT_SET(SLE_N_DELETE, 0) == OK && !on(0, 0));
    CHECK(slc(SLC_UNDO, 0, 0, 0, 0, 0) == OK);        /* the delete is its own undo: the edited note comes back */
    CHECK(on(0, 0) && note(0, 0, 0) == 62);
    return fresh_ok();
}
static void test_delete_undo(void) { CHECK_FRESH(delete_undo_body); }

static uint64_t notes_field_on_drums_badarg_body(void)
{
    setup();
    CHECK(slc(SLC_SELECT, SLC_DRUMS, 0, 0, 0, 0) == OK);
    CHECK(VIEW(SLV_NOTES) == OK);
    uint32_t d = core_state_digest(), d3 = core_track_digest(SLC_DRUMS);
    for (int f = SLE_N_CURSOR; f <= SLE_N_DELETE; f++) {
        CHECK(EDIT_SET(f, 1) == BAD);
        CHECK(EDIT_ADD(f, 1) == BAD);
    }
    play(48, 1);                                      /* a hit (key 7: lane 4): no step entry on the drum track */
    play(48, 0);
    CHECK(core_state_digest() == d && core_track_digest(SLC_DRUMS) == d3);
    return fresh_ok();
}
static void test_notes_field_on_drums_badarg(void) { CHECK_FRESH(notes_field_on_drums_badarg_body); }

static uint64_t notes_off_screen_body(void)
{
    setup();
    put_note(0, 0, 60);
    uint32_t d = core_track_digest(0);
    CHECK(VIEW(SLV_STEPS) == OK);                     /* another screen: a stale NOTES op does nothing */
    CHECK(EDIT_SET(SLE_N_DELETE, 0) == OK && EDIT_ADD(SLE_N_PITCH, 1) == OK && EDIT_SET(SLE_N_COPY, 0) == OK);
    CHECK(core_track_digest(0) == d);
    CHECK(EDIT_SET(SLE_N_PITCH, 200) == BAD);         /* out of range is still answered so */
    return fresh_ok();
}
static void test_notes_off_screen(void) { CHECK_FRESH(notes_off_screen_body); }

static uint64_t select_resets_cursor_body(void)
{
    setup();
    CHECK(VIEW(SLV_NOTES) == OK);
    CHECK(EDIT_SET(SLE_N_CURSOR, 7) == OK && cursor() == 7);
    CHECK(slc(SLC_SELECT, 1, 0, 0, 0, 0) == OK);
    CHECK(cursor() == 0);
    CHECK(EDIT_SET(SLE_N_CURSOR, 9) == OK);
    CHECK(PARAM_SET(1, SL_P_SLEN, 8) == OK);          /* LEN made shorter: onto the last step */
    CHECK(cursor() == 7);
    return fresh_ok();
}
static void test_select_resets_cursor(void) { CHECK_FRESH(select_resets_cursor_body); }

static uint64_t sheet_values_body(void)
{
    setup();
    put_note(0, 0, 60);
    CHECK(VIEW(SLV_NOTES) == OK);
    CHECK(EDIT_ADD(SLE_N_SLIDE, 1) == OK && (stp(0, 0)[SLP_S_FLAGS] & 2) && val(6) == 1);
    CHECK(EDIT_SET(SLE_N_SLIDE, 0) == OK && !(stp(0, 0)[SLP_S_FLAGS] & 2) && val(6) == 0);
    CHECK(EDIT_SET(SLE_N_SLIDE, 2) == BAD);
    CHECK(EDIT_ADD(SLE_N_NUDGE, -4) == OK && micro(0, 0) == -4 && val(7) == -4);
    CHECK(EDIT_SET(SLE_N_NUDGE, 32) == BAD && EDIT_SET(SLE_N_NUDGE, 31) == OK && micro(0, 0) == 31);
    CHECK(EDIT_ADD(SLE_N_FILL, 1) == OK && fill(0, 0) == SLP_FC_FILL && val(8) == 1);
    CHECK(EDIT_ADD(SLE_N_FILL, 1) == OK && fill(0, 0) == SLP_FC_NOFILL);
    CHECK(EDIT_ADD(SLE_N_FILL, 1) == OK && fill(0, 0) == SLP_FC_NOFILL);   /* (no wrap: the knob stops) */
    CHECK(EDIT_SET(SLE_N_FILL, 0) == OK && fill(0, 0) == SLP_FC_NORM);
    CHECK(EDIT_SET(SLE_N_FILL, 3) == BAD);
    return fresh_ok();
}
static void test_sheet_values(void) { CHECK_FRESH(sheet_values_body); }

static uint64_t pattern_params_body(void)
{
    setup();
    CHECK(VIEW(SLV_NOTES) == OK);
    CHECK(val(9) == 16 && val(10) == SL_P_SDIV_DEF && val(11) == 0 && val(12) == SL_P_SGATE_DEF);
    CHECK(txt_is(1, "1/16"));
    CHECK(PARAM_SET(0, SL_P_SDIV, 3) == OK);
    CHECK(PARAM_SET(0, SL_P_SSWING, 50) == OK);
    CHECK(PARAM_SET(0, SL_P_SGATE, 100) == OK);
    CHECK(PARAM_SET(0, SL_P_SLEN, 32) == OK);
    CHECK(val(10) == 3 && val(11) == 50 && val(12) == 100 && val(9) == 32);
    CHECK(txt_is(1, "1/32"));
    return fresh_ok();
}
static void test_pattern_params(void) { CHECK_FRESH(pattern_params_body); }

int main(void)
{
    RUN(test_cursor_walks_chord);
    RUN(test_cursor_skips_tie);
    RUN(test_pitch_empty_step_takes_last_note);
    RUN(test_len_message_end_of_pattern);
    RUN(test_len_mono_message);
    RUN(test_force_acc);
    RUN(test_entry_writes_and_advances);
    RUN(test_entry_mono_and_chord);
    RUN(test_entry_off_when_armed);
    RUN(test_entry_ends_on_view_change);
    RUN(test_move_and_copy);
    RUN(test_delete_note);
    RUN(test_delete_undo);
    RUN(test_notes_field_on_drums_badarg);
    RUN(test_notes_off_screen);
    RUN(test_select_resets_cursor);
    RUN(test_sheet_values);
    RUN(test_pattern_params);
    T_DONE();
}
