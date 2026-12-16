/* SPDX-License-Identifier: GPL-3.0-only */
/* The edit port (sloop_edit.c), milestone 4: sections (play, the quick chain, store, load, erase), song mode, SONG
 * REC, the SONG screen values, TOOLS, and the state block version 3 song fields. Through sloop_command and
 * sloop_state, on the host core. Each test runs in a fresh process: SLOOP keeps global state. The song order every
 * op leaves must be one a song image can carry (arr_valid with every section ready, as nxb_take checks it). */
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
#define VIEW(v)        slc(SLC_VIEW, (v), 0, 0, 0, 0)
#define SEC(op, s)     slc(SLC_SECTION, (op), (s), 0, 0, 0)
#define SEC3(op, s, c) slc(SLC_SECTION, (op), (s), (c), 0, 0)
#define SONG(op)       slc(SLC_SONG, (op), 0, 0, 0, 0)
#define TOOL(op)       slc(SLC_TOOL, (op), 0, 0, 0, 0)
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
static void blocks(int n) { int16_t b[CORE_FRAMES * 2]; while (n-- > 0) core_render(b); }
/* 240 BPM: a bar is one second, 44100 / 32 = 1378.125 blocks */
#define BAR_BLOCKS 1378
static void bars(double n) { blocks((int)(n * 44100.0 / CORE_FRAMES)); }
/* the new project's stop (transport_req 2) is taken by the first block, as nextboxd's blocks run before any op */
static void setup(void)
{
    core_init();
    core_new_project();
    CHECK(sloop_cmd_init() == 0);
    blocks(2);
    core_set_global(SL_G_BPM, 240);
}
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
static int track_empty(uint32_t k)
{
    uint8_t occ[8], any = 0;
    core_steps(k, occ);
    for (int i = 0; i < 8; i++) any |= occ[i];
    return !any;
}
static int song_ok(void) { return arr_valid(core_song(), 15u); }
static void play(int on) { core_play((uint32_t)on); blocks(2); }
/* stopped: three sections, A (16 steps, 1 bar), B (32 steps, 2 bars), C (16 steps, 1 bar); the loop is left as C */
static uint32_t g_da, g_db, g_dc;
static void store_abc(void)
{
    put_step(0, 0, 48);
    g_da = core_track_digest(0);
    CHECK(SEC(SLS_SEC_STORE, 0) == OK);
    put_step(0, 0, 55);
    core_set_param(0, SL_P_SLEN, 32);
    g_db = core_track_digest(0);
    CHECK(SEC(SLS_SEC_STORE, 1) == OK);
    put_step(0, 0, 60);
    core_set_param(0, SL_P_SLEN, 16);
    g_dc = core_track_digest(0);
    CHECK(SEC(SLS_SEC_STORE, 2) == OK);
    CHECK(core_section_used(0) && core_section_used(1) && core_section_used(2) && !core_section_used(3));
}

/* ------------------------------------------------------------------------------------------------- PLAY --- */
static uint64_t play_stopped_loads_body(void)
{
    setup();
    put_step(0, 0, 50);
    uint32_t b = core_track_digest(0);
    CHECK(SEC(SLS_SEC_STORE, 1) == OK);
    CHECK(msg_is(st(), "SAVED B"));
    put_step(0, 4, 62);
    CHECK(core_track_digest(0) != b);
    CHECK(SEC(SLS_SEC_PLAY, 1) == OK);
    blocks(2);
    const uint8_t *s = st();
    CHECK(msg_is(s, "LOADED B"));
    CHECK(core_track_digest(0) == b && !core_playing());
    CHECK((int8_t)s[SLS_SEC_LIVE] == 1 && (int8_t)s[SLS_SEC_NEXT] == -1);
    CHECK(s[SLS_SEC_USED] == 0x02);
    return fresh_ok();
}
static void test_play_stopped_loads(void) { CHECK_FRESH(play_stopped_loads_body); }

static uint64_t play_playing_queues_body(void)
{
    setup();
    store_abc();
    play(1);
    CHECK(SEC(SLS_SEC_PLAY, 2) == OK);
    const uint8_t *s = st();
    CHECK(msg_is(s, "NEXT: C"));
    CHECK((int8_t)s[SLS_SEC_NEXT] == 2);
    bars(1.2);
    s = st();
    CHECK((int8_t)s[SLS_SEC_LIVE] == 2 && (int8_t)s[SLS_SEC_NEXT] == -1);
    CHECK(core_playing() && core_track_digest(0) == g_dc);
    CHECK(s[SLS_CHAIN_N] == 0);
    return fresh_ok();
}
static void test_play_playing_queues(void) { CHECK_FRESH(play_playing_queues_body); }

static uint64_t play_empty_body(void)
{
    setup();
    put_step(0, 0, 48);
    uint32_t d = core_state_digest();
    CHECK(SEC(SLS_SEC_PLAY, 3) == OK);
    const uint8_t *s = st();
    CHECK(msg_is(s, "EMPTY D"));
    CHECK(core_state_digest() == d && !core_playing());
    CHECK((int8_t)s[SLS_SEC_LIVE] == -1 && (int8_t)s[SLS_SEC_NEXT] == -1 && s[SLS_SEC_USED] == 0);
    play(1);
    CHECK(SEC(SLS_SEC_PLAY, 3) == OK);          /* playing too: nothing asked for */
    CHECK(msg_is(st(), "EMPTY D") && (int8_t)st()[SLS_SEC_NEXT] == -1);
    return fresh_ok();
}
static void test_play_empty(void) { CHECK_FRESH(play_empty_body); }

/* --------------------------------------------------------------------------------------------- the chain --- */
/* each change of the live section, with its block (B then B again shows as B playing four bars) */
static int chain_watch(int n_blocks, int8_t *sec, int *at, int max)
{
    int n = 0;
    int8_t last = core_live_sec();
    for (int i = 0; i < n_blocks && n < max; i++) {
        blocks(1);
        int8_t ls = core_live_sec();
        if (ls != last) {
            sec[n] = ls;
            at[n++] = i;
        }
        last = ls;
    }
    return n;
}

static uint64_t chain_on_leaving_layer_body(void)
{
    int8_t sec[16];
    int at[16], n;
    setup();
    store_abc();
    CHECK(VIEW(SLV_SAVE) == OK);
    play(1);
    CHECK(SEC(SLS_SEC_PLAY, 0) == OK);
    CHECK(msg_is(st(), "NEXT: A"));
    CHECK(SEC(SLS_SEC_PLAY, 1) == OK);
    CHECK(SEC(SLS_SEC_PLAY, 1) == OK);
    CHECK(SEC(SLS_SEC_PLAY, 2) == OK);
    const uint8_t *s = st();
    CHECK(s[SLS_CHAIN_N] == 4);
    CHECK(s[SLS_CHAIN] == 0 && s[SLS_CHAIN + 1] == 1 && s[SLS_CHAIN + 2] == 1 && s[SLS_CHAIN + 3] == 2);
    CHECK((int8_t)s[SLS_SEC_NEXT] == 0);
    CHECK(VIEW(SLV_TRACKS) == OK);              /* the layer closed: the chain plays */
    s = st();
    CHECK(s[SLS_CHAIN_N] == 4 && s[SLS_CHAIN + 3] == 2);
    n = chain_watch(8 * BAR_BLOCKS, sec, at, 16);
    for (int i = 0; i < n; i++) printf("  chain: %c at block %d\n", 'A' + sec[i], at[i]);
    /* A for 1 bar, then B for 2 bars and B again for 2, C for 1, then A again: each on its bar */
    CHECK(n >= 4);
    if (n >= 4) {
        CHECK(sec[0] == 0 && sec[1] == 1 && sec[2] == 2 && sec[3] == 0);
        CHECK(at[1] - at[0] >= BAR_BLOCKS - 2 && at[1] - at[0] <= BAR_BLOCKS + 2);
        CHECK(at[2] - at[0] >= 5 * BAR_BLOCKS - 2 && at[2] - at[0] <= 5 * BAR_BLOCKS + 3);
        CHECK(at[3] - at[0] >= 6 * BAR_BLOCKS - 2 && at[3] - at[0] <= 6 * BAR_BLOCKS + 3);
    }
    play(0);                                    /* STOP ends the chain */
    CHECK(st()[SLS_CHAIN_N] == 0);
    return fresh_ok();
}
static void test_chain_on_leaving_layer(void) { CHECK_FRESH(chain_on_leaving_layer_body); }

static uint64_t one_tap_no_chain_body(void)
{
    setup();
    store_abc();
    CHECK(VIEW(SLV_SAVE) == OK);
    play(1);
    CHECK(SEC(SLS_SEC_PLAY, 1) == OK);
    CHECK(st()[SLS_CHAIN_N] == 0);
    CHECK(VIEW(SLV_TRACKS) == OK);
    CHECK(st()[SLS_CHAIN_N] == 0);
    bars(4.5);
    CHECK(core_live_sec() == 1 && st()[SLS_CHAIN_N] == 0);   /* B plays on: no chain */
    return fresh_ok();
}
static void test_one_tap_no_chain(void) { CHECK_FRESH(one_tap_no_chain_body); }

/* ------------------------------------------------------------------------------------------------- STORE --- */
static uint64_t store_again_body(void)
{
    setup();
    put_step(0, 0, 48);
    uint32_t a = core_track_digest(0);
    CHECK(SEC(SLS_SEC_STORE, 0) == OK);         /* A empty: stored at once */
    CHECK(msg_is(st(), "SAVED A"));
    put_step(0, 2, 50);
    uint32_t a2 = core_track_digest(0);
    CHECK(SEC(SLS_SEC_STORE, 0) == OK);         /* over a used A: asks first */
    CHECK(msg_is(st(), "AGAIN: A"));
    blocks(3 * 44100 / CORE_FRAMES + 2);        /* after 3 s */
    CHECK(SEC(SLS_SEC_STORE, 0) == OK);
    CHECK(msg_is(st(), "AGAIN: A"));            /* it asks again */
    CHECK(SEC(SLS_SEC_PLAY, 0) == OK);          /* A kept (stopped, PLAY loads it) */
    blocks(2);
    CHECK(core_track_digest(0) == a);
    put_step(0, 2, 50);
    CHECK(core_track_digest(0) == a2);
    blocks(100);
    CHECK(SEC(SLS_SEC_STORE, 0) == OK);         /* again within 3 s: stored */
    CHECK(msg_is(st(), "SAVED A"));
    put_step(0, 4, 52);
    CHECK(SEC(SLS_SEC_PLAY, 0) == OK);
    blocks(2);
    CHECK(core_track_digest(0) == a2);
    CHECK(SEC(SLS_SEC_STORE, 0) == OK);         /* stored: the next one asks again */
    CHECK(msg_is(st(), "AGAIN: A"));
    return fresh_ok();
}
static void test_store_again(void) { CHECK_FRESH(store_again_body); }

/* R12: STORE with a2 1 (the SECTION card, confirmed by its GO) is SLOOP SECTION page SAVE (project.c:583
 * project_save): stopped only, at once over a used section (no AGAIN), SAVED SECTION A, the section not lit */
static uint64_t store_confirmed_body(void)
{
    setup();
    put_step(0, 0, 48);
    CHECK(SEC(SLS_SEC_STORE, 0) == OK);
    put_step(0, 2, 50);
    uint32_t a2 = core_track_digest(0);
    uint32_t d = core_state_digest();
    CHECK(SEC3(SLS_SEC_STORE, 0, 2) == BAD && SEC3(SLS_SEC_STORE, 0, 0xFF) == BAD);
    CHECK(core_state_digest() == d && msg_is(st(), "SAVED A"));
    CHECK(SEC3(SLS_SEC_STORE, 0, 1) == OK);     /* used A: no AGAIN */
    CHECK(msg_is(st(), "SAVED SECTION A"));
    put_step(0, 4, 52);
    CHECK(SEC(SLS_SEC_PLAY, 0) == OK);
    blocks(2);
    CHECK(core_track_digest(0) == a2);          /* A holds the loop stored at once */
    CHECK(SEC3(SLS_SEC_STORE, 1, 1) == OK && msg_is(st(), "SAVED SECTION B") && core_section_used(1));   /* empty B */
    CHECK((int8_t)st()[SLS_SEC_LIVE] == 0);     /* (B not lit: A stays the section played) */
    CHECK(SEC3(SLS_SEC_PLAY, 1, 7) == OK);      /* (a2 ignored by the other ops) */
    blocks(2);
    uint32_t b = core_track_digest(0);
    play(1);
    put_step(0, 6, 54);
    CHECK(SEC3(SLS_SEC_STORE, 1, 1) == OK);     /* playing: nothing stored */
    CHECK(msg_is(st(), "STOP BEFORE SAVE"));
    play(0);
    CHECK(SEC(SLS_SEC_PLAY, 1) == OK);
    blocks(2);
    CHECK(core_track_digest(0) == b);
    return fresh_ok();
}
static void test_store_confirmed(void) { CHECK_FRESH(store_confirmed_body); }

/* ---------------------------------------------------------------------------------- song mode, SONG REC --- */
static uint64_t song_mode_and_srec_body(void)
{
    setup();
    store_abc();
    CHECK(SONG(SLG_MODE) == OK);
    const uint8_t *s = st();
    CHECK(msg_is(s, "SONG MODE") && (s[SLS_SONG] & SLS_G_SONGMODE) && core_song_mode());
    CHECK(SONG(SLG_MODE) == OK);
    s = st();
    CHECK(msg_is(s, "LOOP MODE") && !(s[SLS_SONG] & SLS_G_SONGMODE));
    CHECK(SEC(SLS_SEC_PLAY, 0) == OK);          /* stopped: A is the loop */
    blocks(2);
    CHECK(SONG(SLG_SREC) == OK);
    s = st();
    CHECK(msg_is(s, "REC: NEXT BAR") && (s[SLS_SONG] & SLS_G_SREC));
    CHECK(SONG(SLG_MODE) == OK);
    CHECK(msg_is(st(), "REC IS ON") && !core_song_mode());
    play(1);
    bars(1.5);
    CHECK(SONG(SLG_MODE) == OK);                /* SONG REC records */
    CHECK(msg_is(st(), "REC IS ON"));
    CHECK(SEC(SLS_SEC_PLAY, 1) == OK);          /* B from the next bar */
    bars(1.0);
    CHECK(core_live_sec() == 1);
    bars(1.5);
    play(0);                                    /* STOP: the order played is the song */
    s = st();
    CHECK(msg_is(s, "SONG PARTS 2"));
    CHECK(!(s[SLS_SONG] & SLS_G_SREC));
    CHECK(core_song()->count == 2 && s[SLS_SONG_N] == 2);
    CHECK(core_song()->entry[0].scene == 0 && core_song()->entry[1].scene == 1);
    printf("  song: A %u bars, B %u bars\n", core_song()->entry[0].bars, core_song()->entry[1].bars);
    CHECK(core_song()->entry[0].bars == 2 && core_song()->entry[1].bars == 2);
    CHECK(s[SLS_SONG_E] == 0 && s[SLS_SONG_E + 1] == 2 && s[SLS_SONG_E + 2] == 1 && s[SLS_SONG_E + 3] == 2);
    CHECK(song_ok());
    return fresh_ok();
}
static void test_song_mode_and_srec(void) { CHECK_FRESH(song_mode_and_srec_body); }

static uint64_t srec_pick_a_part_body(void)
{
    setup();
    CHECK(SONG(SLG_SREC) == OK);                /* no section played yet */
    CHECK(msg_is(st(), "PICK A PART") && (st()[SLS_SONG] & SLS_G_SREC));
    CHECK(SONG(SLG_SREC) == OK);                /* again: off, nothing recorded */
    CHECK(!(st()[SLS_SONG] & SLS_G_SREC));
    CHECK(core_song()->count == 4 && song_ok());
    return fresh_ok();
}
static void test_srec_pick_a_part(void) { CHECK_FRESH(srec_pick_a_part_body); }

/* song mode, every entry used: the song plays, the state shows its entry and bar; an empty section cannot play */
static uint64_t song_plays_state_body(void)
{
    arr_config_t o;
    setup();
    store_abc();
    memset(&o, 0, sizeof o);
    o.count = 2;
    o.entry[0].scene = 1; o.entry[0].bars = 2;
    o.entry[1].scene = 0; o.entry[1].bars = 1;
    core_set_song(&o);
    CHECK(slc(SLC_TRANSPORT, SLC_TR_PLAY, 0, 0, 0, 0) == OK);   /* loop mode: the loop */
    blocks(2);
    CHECK(core_playing() && !(st()[SLS_SONG] & SLS_G_SONGRUN) && st()[SLS_SONG_POS] == 0xFF);
    play(0);
    CHECK(SONG(SLG_MODE) == OK);
    CHECK(slc(SLC_TRANSPORT, SLC_TR_PLAY, 0, 0, 0, 0) == OK);
    blocks(2);
    const uint8_t *s = st();
    CHECK(core_playing() && (s[SLS_SONG] & SLS_G_SONGRUN) && (s[SLS_SONG] & SLS_G_SONGMODE));
    CHECK(s[SLS_SONG_POS] == 0 && s[SLS_SONG_BAR] == 0);
    CHECK((int8_t)s[SLS_SEC_LIVE] == -1);       /* the song plays: no section lit (SLOOP ui_layers.c:1012) */
    bars(1.2);
    s = st();
    CHECK(s[SLS_SONG_POS] == 0 && s[SLS_SONG_BAR] == 1);
    CHECK(SEC(SLS_SEC_PLAY, 0) == OK);
    CHECK(msg_is(st(), "SONG PLAYS"));
    bars(1.0);
    CHECK(st()[SLS_SONG_POS] == 1);
    play(0);
    o.entry[1].scene = 3;                       /* D is empty */
    core_set_song(&o);
    CHECK(slc(SLC_TRANSPORT, SLC_TR_PLAY, 0, 0, 0, 0) == OK);
    blocks(2);
    CHECK(msg_is(st(), "EMPTY SECTION: REC") && !core_playing());
    return fresh_ok();
}
static void test_song_plays_state(void) { CHECK_FRESH(song_plays_state_body); }

/* the song playing does not record or take step edits (SLOOP rec_toggle, step_down, grid_key); arming REC stopped
 * takes song mode off */
static uint64_t song_plays_guards_body(void)
{
    arr_config_t o;
    setup();
    store_abc();
    memset(&o, 0, sizeof o);
    o.count = 1;
    o.entry[0].scene = 0; o.entry[0].bars = 4;
    core_set_song(&o);
    CHECK(SONG(SLG_MODE) == OK);
    play(1);
    CHECK(st()[SLS_SONG] & SLS_G_SONGRUN);
    CHECK(slc(SLC_REC, SLR_TOGGLE, 0, 0, 0, 0) == OK);
    CHECK(msg_is(st(), "STOP THE SONG FIRST") && !(st()[SLS_REC] & (SLS_R_ARMED | SLS_R_REC)));
    uint32_t d = core_track_digest(0);
    CHECK(VIEW(SLV_STEPS) == OK);
    CHECK(slc(SLC_STEP, 5, 1, 0, 0, 0) == OK);
    CHECK(msg_is(st(), "STOP THE SONG FIRST") && core_track_digest(0) == d);
    CHECK(slc(SLC_STEP, 5, 0, 0, 0, 0) == OK && core_track_digest(0) == d);
    play(0);
    CHECK(slc(SLC_REC, SLR_TOGGLE, 0, 0, 0, 0) == OK);
    CHECK((st()[SLS_REC] & SLS_R_ARMED) && !core_song_mode());
    return fresh_ok();
}
static void test_song_plays_guards(void) { CHECK_FRESH(song_plays_guards_body); }

/* --------------------------------------------------------------------------------------------- SONG screen --- */
static uint64_t song_fields_need_stop_body(void)
{
    setup();
    CHECK(VIEW(SLV_SONG) == OK);
    const uint8_t *s = st();
    CHECK(s[SLS_SONG_N] == 4 && s[SLS_SONG_CUR] == 0 && s[SLS_SONG_POS] == 0xFF);
    CHECK(i16(s, SLS_VAL(0)) == 0 && i16(s, SLS_VAL(1)) == 0 && i16(s, SLS_VAL(2)) == 4 && i16(s, SLS_VAL(3)) == 4);
    for (int i = 0; i < 16; i++) CHECK(s[SLS_SONG_E + 2 * i] == i % 4 && s[SLS_SONG_E + 2 * i + 1] == 4);
    play(1);
    CHECK(EDIT_ADD(SLE_S_BARS, 1) == OK);
    CHECK(msg_is(st(), "STOP FIRST") && core_song()->entry[0].bars == 4);
    CHECK(EDIT_SET(SLE_S_SECTION, 2) == OK);
    CHECK(msg_is(st(), "STOP FIRST") && core_song()->entry[0].scene == 0);
    CHECK(EDIT_ADD(SLE_S_ENTRY, 1) == OK);      /* the cursor moves while playing */
    CHECK(st()[SLS_SONG_CUR] == 1);
    play(0);
    CHECK(EDIT_ADD(SLE_S_BARS, 100) == OK);
    CHECK(core_song()->entry[1].bars == 64 && song_ok());
    CHECK(EDIT_ADD(SLE_S_BARS, -100) == OK);
    CHECK(core_song()->entry[1].bars == 1 && song_ok());
    CHECK(EDIT_SET(SLE_S_BARS, 7) == OK);
    CHECK(EDIT_SET(SLE_S_BARS, 0) == BAD && EDIT_SET(SLE_S_BARS, 65) == BAD);
    CHECK(core_song()->entry[1].bars == 7);
    CHECK(EDIT_ADD(SLE_S_SECTION, 5) == OK);
    CHECK(core_song()->entry[1].scene == 3 && song_ok());
    CHECK(EDIT_SET(SLE_S_ENTRY, 10) == OK);     /* past the count: on the last entry */
    CHECK(st()[SLS_SONG_CUR] == 3);
    CHECK(EDIT_ADD(SLE_S_COUNT, -2) == OK);     /* fewer entries: the cursor on the last one */
    s = st();
    CHECK(s[SLS_SONG_N] == 2 && s[SLS_SONG_CUR] == 1 && song_ok());
    CHECK(i16(s, SLS_VAL(0)) == 1 && i16(s, SLS_VAL(1)) == 3 && i16(s, SLS_VAL(2)) == 7 && i16(s, SLS_VAL(3)) == 2);
    CHECK(EDIT_ADD(SLE_S_COUNT, 100) == OK);
    CHECK(core_song()->count == 16 && song_ok());
    CHECK(EDIT_SET(SLE_S_COUNT, 0) == BAD && EDIT_SET(SLE_S_COUNT, 17) == BAD);
    CHECK(VIEW(SLV_TRACKS) == OK);              /* off the SONG screen the fields change nothing */
    CHECK(EDIT_SET(SLE_S_BARS, 9) == OK && core_song()->entry[1].bars == 7);
    return fresh_ok();
}
static void test_song_fields_need_stop(void) { CHECK_FRESH(song_fields_need_stop_body); }

/* SONG's ENTER (store the entry's section) and 0 (load it), each twice within 3 s where SLOOP asks */
static uint64_t song_store_load_body(void)
{
    setup();
    CHECK(VIEW(SLV_SONG) == OK);
    put_step(0, 0, 48);
    uint32_t a = core_track_digest(0);
    CHECK(SONG(SLG_STORE) == OK);               /* entry 1 is A, empty: stored at once */
    CHECK(msg_is(st(), "SAVED SECTION A") && core_section_used(0));
    put_step(0, 3, 51);
    CHECK(SONG(SLG_STORE) == OK);
    CHECK(msg_is(st(), "ENTER AGAIN: REPLACE"));
    CHECK(SONG(SLG_LOAD) == OK);
    CHECK(msg_is(st(), "0 AGAIN: LOAD") && core_track_digest(0) != a);
    CHECK(SONG(SLG_LOAD) == OK);
    blocks(2);
    CHECK(msg_is(st(), "LOADED SECTION A") && core_track_digest(0) == a);
    play(1);
    CHECK(SONG(SLG_STORE) == OK);
    CHECK(msg_is(st(), "STOP FIRST"));
    CHECK(SONG(SLG_LOAD) == OK);
    CHECK(msg_is(st(), "STOP FIRST"));
    return fresh_ok();
}
static void test_song_store_load(void) { CHECK_FRESH(song_store_load_body); }

/* ------------------------------------------------------------------------------------- the SECTION page --- */
static uint64_t section_erase_drops_entries_body(void)
{
    arr_config_t o;
    setup();
    store_abc();
    memset(&o, 0, sizeof o);
    o.count = 4;
    o.entry[0].scene = 0; o.entry[0].bars = 1;
    o.entry[1].scene = 1; o.entry[1].bars = 2;
    o.entry[2].scene = 0; o.entry[2].bars = 3;
    o.entry[3].scene = 2; o.entry[3].bars = 4;
    for (int i = 4; i < 16; i++) { o.entry[i].scene = (uint8_t)(i % 4); o.entry[i].bars = 4; }
    core_set_song(&o);
    play(1);
    CHECK(SEC(SLS_SEC_ERASE, 0) == OK);         /* playing: stopped only */
    CHECK(msg_is(st(), "STOP BEFORE ERASE") && core_section_used(0) && core_song()->count == 4);
    play(0);
    CHECK(SEC(SLS_SEC_ERASE, 0) == OK);
    const uint8_t *s = st();
    CHECK(msg_is(s, "ERASED SECTION A"));
    CHECK(!core_section_used(0) && s[SLS_SEC_USED] == 0x06);
    CHECK(core_song()->count == 2 && s[SLS_SONG_N] == 2);
    CHECK(core_song()->entry[0].scene == 1 && core_song()->entry[0].bars == 2);
    CHECK(core_song()->entry[1].scene == 2 && core_song()->entry[1].bars == 4);
    CHECK(song_ok());
    CHECK(SEC(SLS_SEC_ERASE, 3) == OK);
    CHECK(msg_is(st(), "EMPTY SECTION D"));
    CHECK(SEC(SLS_SEC_ERASE, 1) == OK && SEC(SLS_SEC_ERASE, 2) == OK);   /* none left: the default song */
    arr_config_t d;
    arr_defaults(&d);
    CHECK(memcmp(core_song(), &d, sizeof d) == 0 && st()[SLS_SEC_USED] == 0);
    return fresh_ok();
}
static void test_section_erase_drops_entries(void) { CHECK_FRESH(section_erase_drops_entries_body); }

static uint64_t section_load_body(void)
{
    setup();
    store_abc();
    CHECK(SEC(SLS_SEC_LOAD, 3) == OK);
    CHECK(msg_is(st(), "EMPTY SECTION D"));
    CHECK(SEC(SLS_SEC_LOAD, 0) == OK);
    blocks(2);
    CHECK(msg_is(st(), "LOADED SECTION A") && core_track_digest(0) == g_da);
    play(1);
    CHECK(SEC(SLS_SEC_LOAD, 1) == OK);
    CHECK(msg_is(st(), "STOP BEFORE LOAD") && core_track_digest(0) == g_da);
    return fresh_ok();
}
static void test_section_load(void) { CHECK_FRESH(section_load_body); }

/* ------------------------------------------------------------------------------------------------- TOOLS --- */
static uint64_t newsong_clears_all_body(void)
{
    setup();
    store_abc();
    CHECK(SONG(SLG_MODE) == OK);
    CHECK(VIEW(SLV_SONG) == OK && EDIT_ADD(SLE_S_ENTRY, 2) == OK && EDIT_ADD(SLE_S_BARS, 3) == OK);
    CHECK(TOOL(SLT_NEWSONG) == OK);
    blocks(2);
    const uint8_t *s = st();
    arr_config_t d;
    arr_defaults(&d);
    CHECK(!core_section_used(0) && !core_section_used(1) && !core_section_used(2) && s[SLS_SEC_USED] == 0);
    CHECK(memcmp(core_song(), &d, sizeof d) == 0 && song_ok());
    CHECK(track_empty(0) && core_global(SL_G_BPM) == 90);
    CHECK(s[SLS_SONG] == 0 && s[SLS_SONG_CUR] == 0 && (int8_t)s[SLS_SEC_LIVE] == -1);
    CHECK(msg_is(s, "NEW SONG"));
    return fresh_ok();
}
static void test_newsong_clears_all(void) { CHECK_FRESH(newsong_clears_all_body); }

static uint64_t tool_new_keeps_sections_body(void)
{
    setup();
    store_abc();
    arr_config_t o = *core_song();
    CHECK(!track_empty(0));
    CHECK(TOOL(SLT_NEW) == OK);
    blocks(2);
    CHECK(msg_is(st(), "NEW LOOP, A-D KEPT"));
    CHECK(track_empty(0) && core_global(SL_G_BPM) == 90);
    CHECK(core_section_used(0) && core_section_used(1) && core_section_used(2));
    CHECK(memcmp(core_song(), &o, sizeof o) == 0);
    CHECK(SEC(SLS_SEC_PLAY, 1) == OK);          /* B is still B */
    blocks(2);
    CHECK(core_track_digest(0) == g_db);
    return fresh_ok();
}
static void test_tool_new_keeps_sections(void) { CHECK_FRESH(tool_new_keeps_sections_body); }

static uint64_t tool_new_song_plays_body(void)
{
    arr_config_t o;
    setup();
    store_abc();
    memset(&o, 0, sizeof o);
    o.count = 1;
    o.entry[0].scene = 0; o.entry[0].bars = 4;
    core_set_song(&o);
    CHECK(SONG(SLG_MODE) == OK);
    play(1);
    CHECK(TOOL(SLT_NEW) == OK);                 /* it stops, and the stop brings no old loop back */
    blocks(2);
    CHECK(!core_playing());
    CHECK(msg_is(st(), "NEW LOOP, A-D KEPT"));
    CHECK(track_empty(0));
    CHECK(core_section_used(0) && core_section_used(1) && core_section_used(2));
    CHECK(memcmp(core_song(), &o, sizeof o) == 0 && core_song_mode() == 1);
    blocks(2 * BAR_BLOCKS);
    CHECK(track_empty(0));
    return fresh_ok();
}
static void test_tool_new_song_plays(void) { CHECK_FRESH(tool_new_song_plays_body); }

static uint64_t tool_clrsq_init_body(void)
{
    setup();
    put_step(1, 0, 60);
    put_step(0, 0, 48);
    CHECK(slc(SLC_SELECT, 1, 0, 0, 0, 0) == OK);
    CHECK(TOOL(SLT_CLRSQ) == OK);
    CHECK(msg_is(st(), "PATTERN CLEARED"));
    CHECK(track_empty(1) && !track_empty(0));
    CHECK(slc(SLC_UNDO, 0, 0, 0, 0, 0) == OK && !track_empty(1));
    CHECK(slc(SLC_SOUND, 1, SLC_MODE_ADD, 1, 0, 0) == OK);
    uint32_t e = core_track_engine(1);
    CHECK(TOOL(SLT_INIT) == OK);
    CHECK(msg_is(st(), "SOUND INIT"));
    CHECK(core_track_engine(1) == e && core_track_has_preset(1, e, 0));
    return fresh_ok();
}
static void test_tool_clrsq_init(void) { CHECK_FRESH(tool_clrsq_init_body); }

/* ------------------------------------------------------------------------------------------- bad arguments --- */
static uint64_t bad_args_body(void)
{
    setup();
    store_abc();
    CHECK(VIEW(SLV_SONG) == OK);
    uint32_t d = core_state_digest();
    arr_config_t o = *core_song();
    CHECK(SEC(SLS_SEC_PLAY, 4) == BAD && SEC(SLS_SEC_STORE, 4) == BAD);
    CHECK(SEC(SLS_SEC_LOAD, 4) == BAD && SEC(SLS_SEC_ERASE, 4) == BAD);
    CHECK(SEC(9, 0) == BAD && SONG(9) == BAD && TOOL(9) == BAD);
    CHECK(EDIT_SET(SLE_S_ENTRY, 16) == BAD && EDIT_SET(SLE_S_ENTRY, -1) == BAD);
    CHECK(EDIT_SET(SLE_S_SECTION, 4) == BAD);
    CHECK(VIEW(SLV_N) == BAD);
    CHECK(core_state_digest() == d && memcmp(core_song(), &o, sizeof o) == 0);
    CHECK(core_section_used(0) && core_section_used(1) && core_section_used(2) && st()[SLS_SONG_CUR] == 0);
    return fresh_ok();
}
static void test_bad_args(void) { CHECK_FRESH(bad_args_body); }

int main(void)
{
    RUN(test_play_stopped_loads);
    RUN(test_play_playing_queues);
    RUN(test_play_empty);
    RUN(test_chain_on_leaving_layer);
    RUN(test_one_tap_no_chain);
    RUN(test_store_again);
    RUN(test_store_confirmed);
    RUN(test_song_mode_and_srec);
    RUN(test_srec_pick_a_part);
    RUN(test_song_plays_state);
    RUN(test_song_plays_guards);
    RUN(test_song_fields_need_stop);
    RUN(test_song_store_load);
    RUN(test_section_erase_drops_entries);
    RUN(test_section_load);
    RUN(test_newsong_clears_all);
    RUN(test_tool_new_keeps_sections);
    RUN(test_tool_new_song_plays);
    RUN(test_tool_clrsq_init);
    RUN(test_bad_args);
    T_DONE();
}
