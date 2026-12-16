/* SPDX-License-Identifier: GPL-3.0-only */
/* The edit port (sloop_edit.c), part 1: REC (arm, count-in, free take), the REC screen values, undo and redo,
 * clear, the messages. Through sloop_command and sloop_state, on the host core. Each test runs in a fresh process:
 * SLOOP keeps global state. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "fresh.h"
#include "nbnx.h"
#include "sloop_cmd.h"
#include "sloop_state.h"
#include "sloop_ids.h"
#include "../src/sloop_core.h"
#include "../src/sloop_engine_cmd.h"
#include "../src/sloop_edit.h"

/* SLOOP firmware/host/preview.c: the step a preview_step writes is read from its transfer buffer */
uint8_t *preview_buffer(void);
void     preview_step(uint32_t k, uint32_t i);

#define P_VOICE (SL_P_PAN - 2)
#define V_MONO  1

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
static void blocks(int n) { int16_t b[CORE_FRAMES * 2]; while (n-- > 0) core_render(b); }
/* the new project's stop (transport_req 2) is taken by the first block, as nextboxd's blocks run before any op */
static void setup(void) { core_init(); core_new_project(); CHECK(sloop_cmd_init() == 0); blocks(2); }
static int msg_is(const uint8_t *s, const char *m)
{
    int ok = strncmp((const char *)s + SLS_MSG, m, SLS_MSG_LEN) == 0;
    for (int i = (int)strlen(m); i < SLS_MSG_LEN; i++) ok &= s[SLS_MSG + i] == 0;   /* NUL padded */
    if (!ok) printf("  message: '%.24s', expected '%s'\n", (const char *)s + SLS_MSG, m);
    return ok;
}
/* a NOTE step on synth track k (step_t: note[0], n 1, time ST_NOTE, vel 100) */
static void put_step(uint32_t k, uint32_t i, uint8_t note)
{
    uint8_t *b = preview_buffer();
    memset(b, 0, 12); b[0] = note; b[4] = 1; b[7] = 100;
    preview_step(k, i);
}
static int step_on(uint32_t k, uint32_t i)
{
    uint8_t occ[8];
    core_steps(k, occ);
    return (occ[i / 8] >> (i % 8)) & 1;
}
static int track_empty(uint32_t k)
{
    uint8_t occ[8], any = 0;
    core_steps(k, occ);
    for (int i = 0; i < 8; i++) any |= occ[i];
    return !any;
}
/* armed, MODE TEMPO (an empty project records at the tempo), START NOTE */
static void arm_tempo(void)
{
    CHECK(slc(SLC_REC, SLR_TOGGLE, 0, 0, 0, 0) == NBNX_RS_OK);
    CHECK(EDIT_SET(SLE_REC_MODE, 1) == NBNX_RS_OK);
    CHECK(EDIT_SET(SLE_REC_START, 0) == NBNX_RS_OK);
}

static uint64_t rec_toggle_stopped_arms_body(void)
{
    setup();
    CHECK(slc(SLC_REC, SLR_TOGGLE, 0, 0, 0, 0) == NBNX_RS_OK);
    blocks(2);
    const uint8_t *s = st();
    CHECK(s[SLS_REC] == (SLS_R_ARMED | SLS_R_EMPTY));
    CHECK(s[SLS_REC_TRK] == 0 && s[SLS_FLAGS] == 0);
    return fresh_ok();
}
static void test_rec_toggle_stopped_arms(void) { CHECK_FRESH(rec_toggle_stopped_arms_body); }

static uint64_t rec_toggle_again_off_body(void)
{
    setup();
    CHECK(slc(SLC_REC, SLR_TOGGLE, 0, 0, 0, 0) == NBNX_RS_OK);
    CHECK(st()[SLS_REC] & SLS_R_ARMED);
    CHECK(slc(SLC_REC, SLR_TOGGLE, 0, 0, 0, 0) == NBNX_RS_OK);
    const uint8_t *s = st();
    CHECK(!(s[SLS_REC] & (SLS_R_ARMED | SLS_R_REC)));
    CHECK(msg_is(s, "REC OFF"));
    return fresh_ok();
}
static void test_rec_toggle_again_off(void) { CHECK_FRESH(rec_toggle_again_off_body); }

static uint64_t first_note_starts_loop_body(void)
{
    setup();
    arm_tempo();
    core_note(0, 60, 1);
    blocks(4);
    const uint8_t *s = st();
    CHECK(core_playing());
    CHECK(s[SLS_FLAGS] & SLS_F_PLAYING);
    CHECK(s[SLS_REC] & SLS_R_REC);
    CHECK(!(s[SLS_REC] & SLS_R_ARMED));
    CHECK(s[SLS_REC_TRK] == 0);
    CHECK(msg_is(s, "RECORDING"));
    core_note(0, 60, 0);
    blocks(4);
    CHECK(step_on(0, 0));                          /* the note that started the loop is step 1 */
    return fresh_ok();
}
static void test_first_note_starts_loop(void) { CHECK_FRESH(first_note_starts_loop_body); }

static uint64_t count_in_body(void)
{
    uint8_t seen[8], n = 0, last = 0xFF;
    const uint8_t *s;
    int b;
    setup();
    CHECK(slc(SLC_REC, SLR_TOGGLE, 0, 0, 0, 0) == NBNX_RS_OK);
    CHECK(EDIT_SET(SLE_REC_MODE, 1) == NBNX_RS_OK);
    CHECK(EDIT_SET(SLE_REC_START, 1) == NBNX_RS_OK);
    CHECK(st()[SLS_REC_START] == 1);
    CHECK(slc(SLC_TRANSPORT, SLC_TR_PLAY, 0, 0, 0, 0) == NBNX_RS_OK);
    blocks(1);
    s = st();
    CHECK(s[SLS_REC] & SLS_R_COUNT);
    CHECK(!(s[SLS_FLAGS] & SLS_F_PLAYING));
    /* one bar at 90 BPM: 4 beats of 29,400 samples, 3,675 blocks */
    for (b = 0; b < 3700; b++) {
        s = st();
        if (!(s[SLS_REC] & SLS_R_COUNT)) break;
        if (s[SLS_REC_BEAT] != last && n < sizeof seen) seen[n++] = last = s[SLS_REC_BEAT];
        blocks(1);
    }
    CHECK(n == 4 && seen[0] == 4 && seen[1] == 3 && seen[2] == 2 && seen[3] == 1);
    CHECK(b >= 3670 && b <= 3680);
    blocks(1);
    s = st();
    CHECK(s[SLS_REC] & SLS_R_REC);
    CHECK(!(s[SLS_REC] & (SLS_R_COUNT | SLS_R_ARMED)) && s[SLS_REC_BEAT] == 0);
    CHECK(s[SLS_FLAGS] & SLS_F_PLAYING);
    CHECK(msg_is(s, "RECORDING"));
    return fresh_ok();
}
static void test_count_in(void) { CHECK_FRESH(count_in_body); }

/* 2,757 blocks (2.0005 s) from the first note: 1 bar at 120 BPM (2 bars would be 240, 4 bars 480: out) */
#define TAKE_BLOCKS 2757
static void free_take(void)
{
    CHECK(slc(SLC_REC, SLR_TOGGLE, 0, 0, 0, 0) == NBNX_RS_OK);   /* empty project, MODE FREE (SLOOP's default) */
    CHECK(st()[SLS_REC_MODE] == 0);
    core_note(0, 64, 1);
    blocks(200);
    core_note(0, 64, 0);
    blocks(TAKE_BLOCKS - 200);
}

static uint64_t free_take_close_body(void)
{
    const uint8_t *s;
    setup();
    free_take();
    s = st();
    CHECK(s[SLS_REC] == (SLS_R_FREE | SLS_R_EMPTY));
    CHECK(s[SLS_FT_SECS] == 2 && s[SLS_FT_BARS] == 1 && i16(s, SLS_FT_BPM) == 120);
    CHECK(!(s[SLS_FLAGS] & SLS_F_PLAYING));
    CHECK(slc(SLC_REC, SLR_TOGGLE, 0, 0, 0, 0) == NBNX_RS_OK);   /* the take owns REC: SLR_CLOSE closes it */
    CHECK(st()[SLS_REC] & SLS_R_FREE);
    CHECK(slc(SLC_REC, SLR_CLOSE, 0, 0, 0, 0) == NBNX_RS_OK);
    blocks(1);
    s = st();
    CHECK(msg_is(s, "LOOP 1 BAR 120 BPM"));
    CHECK(i16(s, SLS_BPM) == 120);
    CHECK(s[SLS_FLAGS] & SLS_F_PLAYING);           /* the loop plays at once */
    CHECK(!(s[SLS_REC] & (SLS_R_FREE | SLS_R_EMPTY | SLS_R_ARMED)));
    CHECK(!(s[SLS_REC] & SLS_R_REC));              /* SLOOP ft_close: the loop plays, the recording is over */
    CHECK(s[SLS_FT_BARS] == 0 && s[SLS_FT_SECS] == 0);
    CHECK(step_on(0, 0));
    for (int k = 0; k < 4; k++) CHECK(i16(s, SLS_TRK(k) + SLS_T_SLEN) == 16);
    CHECK(s[SLS_UNDO] == 1);                       /* undo: back to the empty project */
    blocks(10);
    CHECK(msg_is(st(), "LOOP 1 BAR 120 BPM"));     /* said once: the flag is cleared */
    return fresh_ok();
}
static void test_free_take_close(void) { CHECK_FRESH(free_take_close_body); }

static uint64_t free_take_drop_body(void)
{
    const uint8_t *s;
    uint8_t seq;
    setup();
    free_take();
    seq = st()[SLS_MSG_SEQ];
    CHECK(slc(SLC_REC, SLR_DROP, 0, 0, 0, 0) == NBNX_RS_OK);
    blocks(1);
    s = st();
    CHECK(msg_is(s, "TAKE DROPPED"));
    CHECK(s[SLS_MSG_SEQ] == (uint8_t)(seq + 1));
    CHECK(!(s[SLS_FLAGS] & SLS_F_PLAYING) && !core_playing());
    CHECK(s[SLS_REC] == SLS_R_EMPTY);
    CHECK(i16(s, SLS_BPM) == 90);
    CHECK(track_empty(0));
    /* no take: SLR_CLOSE and SLR_DROP do nothing (no transport, no message) */
    CHECK(slc(SLC_REC, SLR_CLOSE, 0, 0, 0, 0) == NBNX_RS_OK);
    CHECK(slc(SLC_REC, SLR_DROP, 0, 0, 0, 0) == NBNX_RS_OK);
    blocks(2);
    s = st();
    CHECK(!(s[SLS_FLAGS] & SLS_F_PLAYING) && s[SLS_MSG_SEQ] == (uint8_t)(seq + 1));
    return fresh_ok();
}
static void test_free_take_drop(void) { CHECK_FRESH(free_take_drop_body); }

static uint64_t rec_mode_only_when_empty_body(void)
{
    const uint8_t *s;
    setup();
    put_step(1, 4, 62);
    CHECK(slc(SLC_VIEW, SLV_REC, 0, 0, 0, 0) == NBNX_RS_OK);
    CHECK(slc(SLC_REC, SLR_TOGGLE, 0, 0, 0, 0) == NBNX_RS_OK);
    s = st();
    CHECK(!(s[SLS_REC] & SLS_R_EMPTY));
    CHECK(EDIT_SET(SLE_REC_MODE, 1) == NBNX_RS_OK);
    CHECK(EDIT_ADD(SLE_REC_MODE, 1) == NBNX_RS_OK);
    s = st();
    CHECK(s[SLS_REC_MODE] == 0 && i16(s, SLS_VAL(0)) == 0);
    /* LENGTH, START and QUANT do apply (a project with notes records at the tempo) */
    CHECK(EDIT_ADD(SLE_REC_START, 1) == NBNX_RS_OK);
    CHECK(EDIT_ADD(SLE_REC_QUANT, -1) == NBNX_RS_OK);
    s = st();
    CHECK(s[SLS_REC_START] == 1 && i16(s, SLS_VAL(2)) == 1);
    CHECK(s[SLS_REC_QUANT] == 0 && i16(s, SLS_VAL(3)) == 0);
    return fresh_ok();
}
static void test_rec_mode_only_when_empty(void) { CHECK_FRESH(rec_mode_only_when_empty_body); }

static uint64_t rec_len_steps_body(void)
{
    const uint8_t *s;
    setup();
    CHECK(slc(SLC_VIEW, SLV_REC, 0, 0, 0, 0) == NBNX_RS_OK);
    CHECK(slc(SLC_REC, SLR_TOGGLE, 0, 0, 0, 0) == NBNX_RS_OK);
    CHECK(EDIT_ADD(SLE_REC_LEN, 1) == NBNX_RS_OK);  /* MODE FREE in an empty project: a free take sets its length */
    CHECK(i16(st(), SLS_TRK(0) + SLS_T_SLEN) == 16);
    CHECK(EDIT_SET(SLE_REC_MODE, 1) == NBNX_RS_OK);
    s = st();
    CHECK(s[SLS_REC_MODE] == 1 && i16(s, SLS_VAL(0)) == 1 && i16(s, SLS_VAL(1)) == 16);
    CHECK(EDIT_ADD(SLE_REC_LEN, 1) == NBNX_RS_OK);
    CHECK(i16(st(), SLS_TRK(0) + SLS_T_SLEN) == 32);
    CHECK(EDIT_ADD(SLE_REC_LEN, 5) == NBNX_RS_OK);  /* one choice per op, as one detent */
    s = st();
    CHECK(i16(s, SLS_TRK(0) + SLS_T_SLEN) == 64 && i16(s, SLS_VAL(1)) == 64);
    CHECK(EDIT_ADD(SLE_REC_LEN, 1) == NBNX_RS_OK);
    CHECK(i16(st(), SLS_TRK(0) + SLS_T_SLEN) == 64);
    CHECK(EDIT_ADD(SLE_REC_LEN, -1) == NBNX_RS_OK);
    CHECK(i16(st(), SLS_TRK(0) + SLS_T_SLEN) == 32);
    CHECK(EDIT_SET(SLE_REC_LEN, 16) == NBNX_RS_OK);
    CHECK(i16(st(), SLS_TRK(0) + SLS_T_SLEN) == 16);
    CHECK(i16(st(), SLS_TRK(1) + SLS_T_SLEN) == 16);
    /* not armed: the REC screen is gone, its fields change nothing */
    CHECK(slc(SLC_REC, SLR_TOGGLE, 0, 0, 0, 0) == NBNX_RS_OK);
    CHECK(EDIT_ADD(SLE_REC_LEN, 1) == NBNX_RS_OK);
    CHECK(i16(st(), SLS_TRK(0) + SLS_T_SLEN) == 16);
    return fresh_ok();
}
static void test_rec_len_steps(void) { CHECK_FRESH(rec_len_steps_body); }

/* armed at the tempo, a note on track 0 starts the loop and records it, then stop */
static void record_pass(uint8_t note)
{
    arm_tempo();
    core_note(0, note, 1);
    blocks(5);
    core_note(0, note, 0);
    blocks(5);
    CHECK(slc(SLC_TRANSPORT, SLC_TR_STOP, 0, 0, 0, 0) == NBNX_RS_OK);
    blocks(2);
}

static uint64_t undo_redo_body(void)
{
    const uint8_t *s;
    uint32_t before, after;
    setup();
    before = core_track_digest(0);
    record_pass(60);
    after = core_track_digest(0);
    CHECK(after != before && step_on(0, 0));
    CHECK(st()[SLS_UNDO] == 1);
    CHECK(slc(SLC_UNDO, 0, 0, 0, 0, 0) == NBNX_RS_OK);
    s = st();
    CHECK(msg_is(s, "UNDO"));
    CHECK(core_track_digest(0) == before && track_empty(0));
    CHECK(s[SLS_UNDO] == 2);
    CHECK(slc(SLC_UNDO, 1, 0, 0, 0, 0) == NBNX_RS_OK);
    s = st();
    CHECK(msg_is(s, "REDO"));
    CHECK(core_track_digest(0) == after);
    CHECK(s[SLS_UNDO] == 1);
    CHECK(slc(SLC_UNDO, 1, 0, 0, 0, 0) == NBNX_RS_OK);
    s = st();
    CHECK(msg_is(s, "NOTHING TO REDO"));
    CHECK(core_track_digest(0) == after);
    return fresh_ok();
}
static void test_undo_redo(void) { CHECK_FRESH(undo_redo_body); }

static uint64_t clear_and_undo_body(void)
{
    const uint8_t *s;
    uint32_t before;
    setup();
    put_step(1, 3, 60);
    put_step(1, 7, 67);
    put_step(0, 2, 48);
    before = core_track_digest(1);
    CHECK(slc(SLC_CLEAR, 1, 0, 0, 0, 0) == NBNX_RS_OK);
    s = st();
    CHECK(msg_is(s, "TRACK 2 CLEARED"));
    CHECK(track_empty(1) && step_on(0, 2));
    CHECK(s[SLS_UNDO] == 1);
    CHECK(slc(SLC_UNDO, 0, 0, 0, 0, 0) == NBNX_RS_OK);
    CHECK(core_track_digest(1) == before && step_on(1, 3) && step_on(1, 7));
    CHECK(msg_is(st(), "UNDO"));
    return fresh_ok();
}
static void test_clear_and_undo(void) { CHECK_FRESH(clear_and_undo_body); }

static uint64_t overdub_keeps_steps_body(void)
{
    setup();
    put_step(0, 8, 67);
    CHECK(slc(SLC_REC, SLR_TOGGLE, 0, 0, 0, 0) == NBNX_RS_OK);   /* a project with notes: at the tempo */
    CHECK(!(st()[SLS_REC] & SLS_R_EMPTY));
    core_note(0, 60, 1);
    blocks(5);
    core_note(0, 60, 0);
    blocks(5);
    CHECK(st()[SLS_REC] & SLS_R_REC);
    CHECK(step_on(0, 0) && step_on(0, 8));
    return fresh_ok();
}
static void test_overdub_keeps_steps(void) { CHECK_FRESH(overdub_keeps_steps_body); }

static uint64_t msg_seq_moves_on_repeat_body(void)
{
    const uint8_t *s;
    uint8_t seq;
    setup();
    s = st();
    seq = s[SLS_MSG_SEQ];
    CHECK(s[SLS_UNDO] == 0);
    CHECK(slc(SLC_UNDO, 0, 0, 0, 0, 0) == NBNX_RS_OK);
    s = st();
    CHECK(msg_is(s, "NOTHING TO UNDO") && s[SLS_MSG_SEQ] == (uint8_t)(seq + 1));
    CHECK(slc(SLC_UNDO, 0, 0, 0, 0, 0) == NBNX_RS_OK);
    s = st();
    CHECK(msg_is(s, "NOTHING TO UNDO") && s[SLS_MSG_SEQ] == (uint8_t)(seq + 2));
    s = st();                                      /* reading moves nothing */
    CHECK(s[SLS_MSG_SEQ] == (uint8_t)(seq + 2));
    return fresh_ok();
}
static void test_msg_seq_moves_on_repeat(void) { CHECK_FRESH(msg_seq_moves_on_repeat_body); }

/* spec 10.6: an FM-1 button named in a message is the Next key; every other word stays SLOOP's */
static uint64_t msg_names_next_keys_body(void)
{
    setup();
    edit_msg("press rec on the 1");
    CHECK(msg_is(st(), "PRESS ENTER ON THE 1"));
    edit_msg("PLAY: GO  REC: CANCEL");
    CHECK(msg_is(st(), "SPACE: GO  ENTER: CANCEL"));
    edit_msg("OCT- UNDO  OCT+ REDO");
    CHECK(msg_is(st(), "EDIT: UNDO  C+EDIT: REDO"));
    edit_msg("REC OFF");
    CHECK(msg_is(st(), "REC OFF"));
    edit_msg("A MESSAGE LONGER THAN TWENTY FOUR");      /* cut to fit */
    CHECK(!memcmp(st() + SLS_MSG, "A MESSAGE LONGER THAN TW", SLS_MSG_LEN));
    return fresh_ok();
}
static void test_msg_names_next_keys(void) { CHECK_FRESH(msg_names_next_keys_body); }

/* SLOOP rec_follow: recording follows the track selected */
static uint64_t rec_follows_select_body(void)
{
    const uint8_t *s;
    setup();
    put_step(1, 8, 67);
    CHECK(slc(SLC_TRANSPORT, SLC_TR_PLAY, 0, 0, 0, 0) == NBNX_RS_OK);
    blocks(2);
    CHECK(slc(SLC_REC, SLR_TOGGLE, 0, 0, 0, 0) == NBNX_RS_OK);   /* playing: records at once */
    blocks(1);
    s = st();
    CHECK((s[SLS_REC] & SLS_R_REC) && s[SLS_REC_TRK] == 0);
    CHECK(msg_is(s, "RECORDING"));
    CHECK(slc(SLC_SELECT, 2, 0, 0, 0, 0) == NBNX_RS_OK);
    s = st();
    CHECK((s[SLS_REC] & SLS_R_REC) && s[SLS_REC_TRK] == 2 && s[SLS_SEL] == 2);
    return fresh_ok();
}
static void test_rec_follows_select(void) { CHECK_FRESH(rec_follows_select_body); }

/* ported from ui_input.c:629 midi_entry (2.8.3): recording on a MONO sound, a key over a held one replaces it; SLOOP
 * says so once a session */
static uint64_t mono_hint_while_recording_body(void)
{
    const uint8_t *s;
    uint8_t seq;
    setup();
    core_set_param(0, P_VOICE, V_MONO);
    arm_tempo();
    core_note(0, 60, 1);
    blocks(4);
    CHECK(msg_is(st(), "RECORDING"));
    core_note(0, 64, 1);
    blocks(2);
    CHECK(msg_is(st(), "MONO: SET VOICE POLY"));
    core_note(0, 64, 0);
    core_note(0, 60, 0);
    blocks(2);
    seq = st()[SLS_MSG_SEQ];
    core_note(0, 62, 1);
    core_note(0, 65, 1);
    blocks(2);
    s = st();
    CHECK(s[SLS_MSG_SEQ] == seq);                  /* once a session */
    return fresh_ok();
}
static void test_mono_hint_while_recording(void) { CHECK_FRESH(mono_hint_while_recording_body); }

static uint64_t mono_hint_not_when_stopped_body(void)
{
    uint8_t seq;
    setup();
    core_set_param(0, P_VOICE, V_MONO);
    blocks(2);
    seq = st()[SLS_MSG_SEQ];
    core_note(0, 60, 1);
    core_note(0, 64, 1);
    blocks(2);
    CHECK(st()[SLS_MSG_SEQ] == seq);
    return fresh_ok();
}
static void test_mono_hint_not_when_stopped(void) { CHECK_FRESH(mono_hint_not_when_stopped_body); }

int main(void)
{
    RUN(test_rec_toggle_stopped_arms);
    RUN(test_rec_toggle_again_off);
    RUN(test_first_note_starts_loop);
    RUN(test_count_in);
    RUN(test_free_take_close);
    RUN(test_free_take_drop);
    RUN(test_rec_mode_only_when_empty);
    RUN(test_rec_len_steps);
    RUN(test_undo_redo);
    RUN(test_clear_and_undo);
    RUN(test_overdub_keeps_steps);
    RUN(test_msg_seq_moves_on_repeat);
    RUN(test_msg_names_next_keys);
    RUN(test_rec_follows_select);
    RUN(test_mono_hint_while_recording);
    RUN(test_mono_hint_not_when_stopped);
    T_DONE();
}
