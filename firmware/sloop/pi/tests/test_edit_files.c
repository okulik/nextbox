/* SPDX-License-Identifier: GPL-3.0-only */
/* Milestone 4 on the Pi engine: the file jobs (SLC_FILE through the file_poll and file_taken hooks), user sounds
 * (SLC_USER), favourites (SLC_FAV), the change and settings counters, the fresh flag, and --dump-dir. Through the
 * engine table (fm1_engine: command, state, file_poll, file_taken, detached), the test playing the daemon. Each test
 * runs in a fresh process: SLOOP keeps global state. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "t.h"
#include "fresh.h"
#include "capture.h"
#include "parse.h"
#include "nbnx.h"
#include "sloop_cmd.h"
#include "sloop_state.h"
#include "sloop_ids.h"
#include "sloop_page.h"
#include "../src/sloop_core.h"
#include "../src/sloop_files.h"
#include "../src/sloop_engine_cmd.h"

/* SLOOP firmware/host/preview.c: the step a preview_step writes is read from its transfer buffer */
uint8_t *preview_buffer(void);
void     preview_step(uint32_t k, uint32_t i);

extern const engine_t fm1_engine;
static const engine_t *const engines[] = { &fm1_engine, NULL };
static nb_opts_t g_o;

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
    return fm1_engine.command(c);
}
#define LO(v) ((uint8_t)((uint16_t)(int16_t)(v) & 0xFF))
#define HI(v) ((uint8_t)((uint16_t)(int16_t)(v) >> 8))
#define EDIT_SET(f, v) slc(SLC_EDIT, (f), SLC_MODE_SET, LO(v), HI(v), 0)
#define EDIT_ADD(f, v) slc(SLC_EDIT, (f), SLC_MODE_ADD, LO(v), HI(v), 0)
#define VIEW(v, g)     slc(SLC_VIEW, (v), (g), 0, 0, 0)
#define SEC3(op, s, c) slc(SLC_SECTION, (op), (s), (c), 0, 0)
#define SONG(op)       slc(SLC_SONG, (op), 0, 0, 0, 0)
#define FILEOP(op)     slc(SLC_FILE, (op), 0, 0, 0, 0)
#define SAVED(op, c)   slc(SLC_FILE, (op), LO(c), HI(c), 0, 0)
#define OK             NBNX_RS_OK
#define BAD            NBNX_RS_BADARG

static uint8_t g_s[SLS_LEN];
static const uint8_t *st(void)
{
    uint8_t ver = 0;
    memset(g_s, 0xEE, SLS_LEN);
    CHECK(fm1_engine.state(g_s, SLS_LEN, &ver) == SLS_LEN);
    CHECK(ver == SLS_VER);
    return g_s;
}
static uint16_t u16(const uint8_t *b, int off) { return (uint16_t)(b[off] | b[off + 1] << 8); }
static uint16_t chg(void) { return u16(st(), SLS_CHG); }
static uint16_t cfg_chg(void) { return u16(st(), SLS_CFG_CHG); }
static int fresh(void) { return (st()[SLS_SONG] & SLS_G_FRESH) != 0; }
static void blocks(int n) { int16_t b[CORE_FRAMES * 2]; while (n-- > 0) fm1_engine.render(b); }
/* 240 BPM: a bar is one second */
static void bars(double n) { blocks((int)(n * 44100.0 / CORE_FRAMES)); }
static void play(int on) { CHECK(slc(SLC_TRANSPORT, on ? SLC_TR_PLAY : SLC_TR_STOP, 0, 0, 0, 0) == OK); blocks(2); }
static int msg_is(const uint8_t *s, const char *m)
{
    int ok = strncmp((const char *)s + SLS_MSG, m, SLS_MSG_LEN) == 0;
    for (int i = (int)strlen(m); i < SLS_MSG_LEN; i++) ok &= s[SLS_MSG + i] == 0;   /* NUL padded */
    if (!ok) printf("  message: '%.24s', expected '%s'\n", (const char *)s + SLS_MSG, m);
    return ok;
}
/* a NOTE step on synth track k (step_t: note[0], n 1, time ST_NOTE, vel 100), written as the test hook does */
static void put_step(uint32_t k, uint32_t i, uint8_t note)
{
    uint8_t *b = preview_buffer();
    memset(b, 0, 12); b[0] = note; b[4] = 1; b[7] = 100;
    preview_step(k, i);
}
/* an ERASE key through the event hook (proto/sloop_cmd.h SLK_*): pitch p down (1) or up (0), octave 0; a block */
static void erase_key(uint8_t p, int down)
{
    uint8_t e[4] = { down ? NBNX_EV_ON : NBNX_EV_OFF, p, SLK_L_ERASE | 3 << SLK_OCT_SHIFT, 0 };
    fm1_engine.event(e);
    blocks(1);
}
/* the engine as nextboxd starts it (no option): a new project; the new project's stop taken by the first blocks */
static void setup_args(const char *args)
{
    CHECK(parse_with(engines, args, &g_o) == 0);
    CHECK(fm1_engine.init() == 0);
    CHECK(fm1_engine.attach_setup() == 0);
    blocks(2);
    CHECK(slc(SLC_GLOBAL, SL_G_BPM, SLC_MODE_SET, LO(240), HI(240), 0) == OK);   /* (a change: counted) */
}
static void setup(void) { setup_args(""); }

/* the daemon's side of the file hooks: file_poll once per period with nothing in flight */
static uint8_t g_buf[NBNX_FILE_MAX];
static uint16_t g_len;
static uint8_t g_kind;
static int poll(void)
{
    g_len = 0; g_kind = 0;
    return fm1_engine.file_poll(g_buf, NBNX_FILE_MAX, &g_len, &g_kind);
}
static uint8_t job(void) { return st()[SLS_JOB]; }
static uint8_t res(void) { return st()[SLS_JOB_RES]; }

/* a MAKE through the hooks: MAKING, the image sent, then (the next poll) MADE. The image stays in g_buf. */
static void make(uint8_t op, uint8_t kind)
{
    CHECK(FILEOP(op) == OK);
    CHECK(job() == SLS_J_MAKING && st()[SLS_JOB_KIND] == kind);
    CHECK(poll() == NB_FILE_SEND && g_kind == kind && g_len > 0);
    CHECK(job() == SLS_J_MAKING);               /* in flight: not MADE before the area holds it */
    uint8_t keep[NBNX_FILE_MAX];
    uint16_t n = g_len;
    memcpy(keep, g_buf, n);
    CHECK(poll() == NB_FILE_NONE);              /* the send has ended (landed) */
    CHECK(job() == SLS_J_MADE && res() == SLF_R_OK);
    memcpy(g_buf, keep, n);
    g_len = n;
    g_kind = kind;
}
/* a TAKE through the hooks, of img: TAKING, the take asked, file_taken with ok; the result */
static uint8_t take(uint8_t op, const uint8_t *img, uint16_t len, uint8_t kind, int ok)
{
    CHECK(FILEOP(op) == OK);
    CHECK(job() == SLS_J_TAKING);
    CHECK(poll() == NB_FILE_TAKE);
    CHECK(job() == SLS_J_TAKING);
    fm1_engine.file_taken(img, ok ? len : 0, kind, ok);
    blocks(2);                                  /* (a load stops the transport: taken by the next block) */
    CHECK(job() == SLS_J_TAKEN && st()[SLS_JOB_KIND] == (op == SLF_TAKE_SONG ? SLF_K_SONG : SLF_K_CFG));
    CHECK(poll() == NB_FILE_NONE);
    return res();
}

/* ----------------------------------------------------------------------------------------------- counters --- */
static uint16_t g_last;
static int bumped(const char *what, int n)
{
    uint16_t c = chg();
    int ok = c == (uint16_t)(g_last + n);
    if (!ok) printf("  %s: the counter %u -> %u, expected +%d\n", what, g_last, c, n);
    g_last = c;
    return ok;
}

/* one of each counted command bumps SLS_CHG once; the view-only fields, the refusals and AGAINs do not */
static uint64_t counter_bumps_body(void)
{
    setup();
    g_last = chg();
    CHECK(g_last == 1);                         /* (setup's BPM) */
    CHECK(slc(SLC_GLOBAL, SL_G_SWING, SLC_MODE_SET, 10, 0, 0) == OK && bumped("GLOBAL", 1));
    CHECK(slc(SLC_PARAM, 0, SL_P_LEVEL, SLC_MODE_SET, 100, 0) == OK && bumped("PARAM", 1));
    CHECK(slc(SLC_SOUND, 0, SLC_MODE_SET, 1, 0, 0) == OK && bumped("SOUND", 1));
    CHECK(slc(SLC_SELECT, 1, 0, 0, 0, 0) == OK && slc(SLC_SOLO, 2, 0, 0, 0, 0) == OK && bumped("SELECT, SOLO", 0));
    CHECK(slc(SLC_SELECT, 0, 0, 0, 0, 0) == OK && slc(SLC_SOLO, 0, 0, 0, 0, 0) == OK);
    CHECK(EDIT_SET(SLE_REC_QUANT, 1) == OK && bumped("EDIT REC QUANT", 1));
    CHECK(VIEW(SLV_NOTES, 0) == OK && bumped("VIEW", 0));
    CHECK(EDIT_ADD(SLE_N_CURSOR, 1) == OK && bumped("EDIT N_CURSOR", 0));
    CHECK(EDIT_ADD(SLE_PEN, 1) == OK && bumped("EDIT PEN", 0));
    CHECK(EDIT_SET(SLE_S_ENTRY, 0) == OK && bumped("EDIT S_ENTRY", 0));
    CHECK(EDIT_SET(SLE_N_PITCH, 64) == OK && bumped("EDIT N_PITCH", 1));
    CHECK(slc(SLC_EDIT, SLE_N_PITCH, SLC_MODE_SET, 0, 0, 0) == BAD && bumped("EDIT refused", 0));
    CHECK(slc(SLC_CLEAR, 0, 0, 0, 0, 0) == OK && bumped("CLEAR", 1));
    CHECK(slc(SLC_UNDO, 0, 0, 0, 0, 0) == OK && bumped("UNDO", 1));
    CHECK(slc(SLC_UNDO, 0, 0, 0, 0, 0) == OK && bumped("NOTHING TO UNDO", 0));
    CHECK(VIEW(SLV_STEPS, 0) == OK);
    CHECK(slc(SLC_STEP, 2, 1, 0, 0, 0) == OK && bumped("STEP down", 1));
    CHECK(slc(SLC_STEP, 2, 0, 0, 0, 0) == OK && bumped("STEP up", 1));
    CHECK(slc(SLC_SELECT, 3, 0, 0, 0, 0) == OK && VIEW(SLV_DRUMS, SLV_D_GRID) == OK);
    CHECK(slc(SLC_GRID, 0, 0, 0, 0, 0) == OK && bumped("GRID", 1));
    CHECK(slc(SLC_SELECT, 0, 0, 0, 0, 0) == OK);
    put_step(0, 4, 36);                         /* (track 0: 808 BOOM, TRANSP -24: the key C4 is note 36) */
    CHECK(VIEW(SLV_ERASE, 0) == OK);
    erase_key(62, 1);
    CHECK(bumped("ERASE nothing", 0));
    erase_key(62, 0);
    erase_key(60, 1);
    CHECK(bumped("ERASE erased", 1));
    erase_key(60, 0);
    CHECK(bumped("ERASE up", 0));
    CHECK(VIEW(SLV_TRACKS, 0) == OK);
    put_step(0, 0, 48);
    CHECK(SEC3(SLS_SEC_STORE, 0, 0) == OK && bumped("SECTION STORE", 1));
    CHECK(SEC3(SLS_SEC_STORE, 0, 0) == OK && msg_is(st(), "AGAIN: A") && bumped("SECTION STORE AGAIN", 0));
    CHECK(SEC3(SLS_SEC_STORE, 1, 1) == OK && bumped("SECTION STORE confirmed", 1));
    CHECK(SEC3(SLS_SEC_LOAD, 1, 0) == OK && bumped("SECTION LOAD", 1));
    blocks(2);                                  /* (a load stops the transport: taken by the next block) */
    CHECK(SEC3(SLS_SEC_LOAD, 2, 0) == OK && msg_is(st(), "EMPTY SECTION C") && bumped("SECTION LOAD empty", 0));
    CHECK(SEC3(SLS_SEC_ERASE, 1, 0) == OK && bumped("SECTION ERASE", 1));
    CHECK(SONG(SLG_MODE) == OK && bumped("SONG MODE", 0));
    CHECK(SONG(SLG_MODE) == OK && bumped("SONG MODE back", 0));
    CHECK(VIEW(SLV_SONG, 0) == OK && EDIT_SET(SLE_S_SECTION, 3) == OK && bumped("EDIT S_SECTION", 1));
    CHECK(SONG(SLG_STORE) == OK && bumped("SONG STORE (D empty)", 1));
    CHECK(SONG(SLG_LOAD) == OK && bumped("SONG LOAD, AGAIN", 0));
    CHECK(SONG(SLG_LOAD) == OK && bumped("SONG LOAD", 1));
    blocks(2);
    CHECK(VIEW(SLV_TRACKS, 0) == OK);
    CHECK(slc(SLC_TOOL, SLT_CLRSQ, 0, 0, 0, 0) == OK && bumped("TOOL CLRSQ", 1));
    CHECK(slc(SLC_TOOL, SLT_INIT, 0, 0, 0, 0) == OK && bumped("TOOL INIT", 1));
    CHECK(slc(SLC_NEW, 0, 0, 0, 0, 0) == OK && bumped("NEW", 1));
    blocks(2);
    /* SONG REC: the parts it writes */
    CHECK(SEC3(SLS_SEC_PLAY, 0, 0) == OK && msg_is(st(), "LOADED A") && bumped("SECTION PLAY stopped", 1));   /* R14 */
    blocks(2);
    CHECK(SONG(SLG_SREC) == OK && bumped("SONG REC on", 0));
    play(1);
    bars(1.5);
    CHECK(bumped("SONG REC playing", 0));
    play(0);
    CHECK(msg_is(st(), "SONG PARTS 1") && bumped("SONG REC parts", 1));
    /* a recording pass */
    put_step(1, 8, 67);
    play(1);
    CHECK(slc(SLC_REC, SLR_TOGGLE, 0, 0, 0, 0) == OK);   /* playing: records at once */
    blocks(4);
    CHECK((st()[SLS_REC] & SLS_R_REC) && bumped("recording", 0));
    play(0);
    CHECK(!(st()[SLS_REC] & SLS_R_REC) && bumped("recording pass ended", 1));
    /* R14: a section PLAY while playing (the next bar) is no change */
    play(1);
    CHECK(SEC3(SLS_SEC_PLAY, 0, 0) == OK && msg_is(st(), "NEXT: A") && bumped("SECTION PLAY playing", 0));
    play(0);
    CHECK(bumped("stop", 0));
    return fresh_ok();
}
static void test_counter_bumps(void) { CHECK_FRESH(counter_bumps_body); }

static uint64_t saved_clears_unsaved_body(void)
{
    setup();
    CHECK(slc(SLC_PARAM, 1, SL_P_LEVEL, SLC_MODE_SET, 90, 0) == OK);
    uint16_t c = chg();
    CHECK(c == 2 && u16(st(), SLS_CHG_SAVED) == 0);
    CHECK(SAVED(SLF_SAVED, c) == OK);
    CHECK(u16(st(), SLS_CHG_SAVED) == c && u16(st(), SLS_CHG) == c);
    CHECK(SAVED(SLF_CFG_SAVED, 7) == OK && u16(st(), SLS_CFG_SAVED) == 7);
    CHECK(slc(SLC_FILE, 6, 0, 0, 0, 0) == BAD);
    return fresh_ok();
}
static void test_saved_clears_unsaved(void) { CHECK_FRESH(saved_clears_unsaved_body); }

static uint64_t saved_with_old_counter_body(void)
{
    setup();
    for (int i = 0; i < 4; i++) CHECK(slc(SLC_PARAM, 0, SL_P_PAN, SLC_MODE_ADD, 1, 0) == OK);
    CHECK(chg() == 5);
    make(SLF_MAKE_SONG, SLF_K_SONG);
    uint16_t at = u16(st(), SLS_JOB_CHG);
    CHECK(at == 5);
    CHECK(slc(SLC_PARAM, 0, SL_P_PAN, SLC_MODE_ADD, 1, 0) == OK && chg() == 6);
    CHECK(SAVED(SLF_SAVED, at) == OK);
    CHECK(u16(st(), SLS_CHG_SAVED) == 5 && u16(st(), SLS_CHG) == 6);   /* still unsaved */
    return fresh_ok();
}
static void test_saved_with_old_counter_stays_unsaved(void) { CHECK_FRESH(saved_with_old_counter_body); }

/* ------------------------------------------------------------------------------------------------- jobs --- */
static uint64_t make_song_job_body(void)
{
    static uint8_t want[NXB_MAX];
    setup();
    CHECK(job() == SLS_J_IDLE && st()[SLS_JOB_KIND] == 0 && u16(st(), SLS_JOB_CHG) == 0);
    put_step(0, 0, 48);
    CHECK(SEC3(SLS_SEC_STORE, 2, 0) == OK);
    uint16_t c = chg();
    uint16_t n = nxb_make(want, sizeof want);
    CHECK(poll() == NB_FILE_NONE);              /* no job: nothing */
    make(SLF_MAKE_SONG, SLF_K_SONG);
    CHECK(g_len == n && !memcmp(g_buf, want, n));
    const uint8_t *s = st();
    CHECK(s[SLS_JOB] == SLS_J_MADE && s[SLS_JOB_KIND] == SLF_K_SONG && s[SLS_JOB_RES] == SLF_R_OK);
    CHECK(u16(s, SLS_JOB_CHG) == c && s[290] == 0 && s[291] == 0);
    CHECK(chg() == c);                          /* (a make changes nothing) */
    CHECK(poll() == NB_FILE_NONE && job() == SLS_J_MADE);   /* MADE stays */
    make(SLF_MAKE_SONG, SLF_K_SONG);            /* a MADE job is no job running: again */
    return fresh_ok();
}
static void test_make_song_job(void) { CHECK_FRESH(make_song_job_body); }

static uint64_t take_song_ok_and_bad_body(void)
{
    static uint8_t img[NXB_MAX];
    setup();
    put_step(0, 0, 48);
    CHECK(SEC3(SLS_SEC_STORE, 1, 0) == OK);
    put_step(0, 2, 50);
    uint32_t d = nxb_song_digest();
    uint16_t n = nxb_make(img, sizeof img);
    CHECK(slc(SLC_NEW, 0, 0, 0, 0, 0) == OK);
    blocks(2);
    CHECK(nxb_song_digest() != d);
    uint16_t c = chg();
    CHECK(take(SLF_TAKE_SONG, img, n, SLF_K_SONG, 1) == SLF_R_OK);
    CHECK(nxb_song_digest() == d && core_section_used(1));
    const uint8_t *s = st();
    CHECK(u16(s, SLS_CHG) != c && u16(s, SLS_CHG_SAVED) == u16(s, SLS_CHG));   /* a load: saved */
    CHECK(arr_valid(core_song(), 15u));
    /* a bad image: TAKEN BAD, the song untouched */
    CHECK(slc(SLC_PARAM, 0, SL_P_PAN, SLC_MODE_SET, 5, 0) == OK);
    d = nxb_song_digest();
    c = chg();
    img[100] ^= 0x55;
    CHECK(take(SLF_TAKE_SONG, img, n, SLF_K_SONG, 1) == SLF_R_BAD);
    CHECK(nxb_song_digest() == d && chg() == c && u16(st(), SLS_CHG_SAVED) != c);
    img[100] ^= 0x55;
    img[8] = 2;                                 /* fmt 2: a newer SLOOP made it (the CRC is checked after) */
    CHECK(take(SLF_TAKE_SONG, img, n, SLF_K_SONG, 1) == SLF_R_NEWER && nxb_song_digest() == d);
    img[8] = 1;
    CHECK(take(SLF_TAKE_SONG, img, n, SLF_K_CFG, 1) == SLF_R_BAD && nxb_song_digest() == d);   /* another kind */
    CHECK(take(SLF_TAKE_SONG, img, n, SLF_K_SONG, 0) == SLF_R_BAD && nxb_song_digest() == d);  /* the take failed */
    return fresh_ok();
}
static void test_take_song_ok_and_bad(void) { CHECK_FRESH(take_song_ok_and_bad_body); }

static uint64_t make_refused_body(void)
{
    setup();
    put_step(0, 0, 48);
    CHECK(slc(SLC_TRANSPORT, SLC_TR_PLAY, 0, 0, 0, 0) == OK);
    CHECK(FILEOP(SLF_MAKE_SONG) == BAD);        /* (PLAY asked, not yet started) */
    blocks(2);
    CHECK(FILEOP(SLF_MAKE_SONG) == BAD && FILEOP(SLF_MAKE_CFG) == BAD);
    CHECK(FILEOP(SLF_TAKE_SONG) == BAD && FILEOP(SLF_TAKE_CFG) == BAD);
    CHECK(job() == SLS_J_IDLE && poll() == NB_FILE_NONE);
    play(0);
    CHECK(slc(SLC_REC, SLR_TOGGLE, 0, 0, 0, 0) == OK && (st()[SLS_REC] & SLS_R_ARMED));
    CHECK(FILEOP(SLF_MAKE_SONG) == BAD && FILEOP(SLF_TAKE_SONG) == BAD);   /* REC armed */
    CHECK(slc(SLC_REC, SLR_TOGGLE, 0, 0, 0, 0) == OK && !(st()[SLS_REC] & SLS_R_ARMED));
    CHECK(SAVED(SLF_SAVED, 3) == OK);           /* (SAVED is no job) */
    CHECK(FILEOP(SLF_MAKE_SONG) == OK);
    CHECK(FILEOP(SLF_MAKE_SONG) == BAD && FILEOP(SLF_TAKE_CFG) == BAD);    /* a job running */
    CHECK(poll() == NB_FILE_SEND);
    CHECK(FILEOP(SLF_MAKE_CFG) == BAD);         /* in flight */
    CHECK(poll() == NB_FILE_NONE && job() == SLS_J_MADE);
    CHECK(FILEOP(SLF_TAKE_SONG) == OK);
    CHECK(FILEOP(SLF_MAKE_SONG) == BAD && FILEOP(SLF_TAKE_SONG) == BAD);   /* TAKING */
    return fresh_ok();
}
static void test_make_refused_while_playing(void) { CHECK_FRESH(make_refused_body); }

static uint64_t cfg_job_body(void)
{
    static uint8_t want[NXC_LEN];
    setup();
    CHECK(slc(SLC_USER, SLU_SAVE, 5, 0, 0, 0) == OK);
    CHECK(slc(SLC_PAGE, SLG_B_HOME, 0, 1, 0, 0) == OK && st()[SLS_THEME] == 0);   /* HOME COLOR: GREEN */
    uint16_t cc = cfg_chg();
    CHECK(cc == 2);
    CHECK(cfg_make(want, sizeof want) == NXC_LEN);
    make(SLF_MAKE_CFG, SLF_K_CFG);
    CHECK(g_len == NXC_LEN && !memcmp(g_buf, want, NXC_LEN));
    CHECK(u16(st(), SLS_JOB_CHG) == cc);        /* a settings image: the settings counter */
    uint8_t img[NXC_LEN];
    memcpy(img, g_buf, NXC_LEN);
    CHECK(slc(SLC_USER, SLU_ERASE, 5, 0, 0, 0) == OK && !core_user_used(5) && cfg_chg() == cc + 1);
    CHECK(slc(SLC_PAGE, SLG_B_HOME, 0, 1, 0, 0) == OK && st()[SLS_THEME] == 1 && cfg_chg() == cc + 2);
    uint16_t c = chg();
    CHECK(take(SLF_TAKE_CFG, img, NXC_LEN, SLF_K_CFG, 1) == SLF_R_OK);
    CHECK(core_user_used(5) && st()[SLS_THEME] == 0);
    const uint8_t *s = st();
    CHECK(u16(s, SLS_CFG_SAVED) == u16(s, SLS_CFG_CHG) && u16(s, SLS_CHG) == c);
    img[8] = 9;                                 /* fmt 9 */
    CHECK(take(SLF_TAKE_CFG, img, NXC_LEN, SLF_K_CFG, 1) == SLF_R_NEWER && core_user_used(5));
    img[0] = 'X';
    CHECK(take(SLF_TAKE_CFG, img, NXC_LEN, SLF_K_CFG, 1) == SLF_R_BAD && core_user_used(5));
    return fresh_ok();
}
static void test_cfg_job(void) { CHECK_FRESH(cfg_job_body); }

/* hook timing: a detach ends a job; a cut send never looks MADE; a take result with no take asked is ignored */
static uint64_t detach_resets_job_body(void)
{
    static uint8_t img[NXB_MAX];
    setup();
    uint16_t n = nxb_make(img, sizeof img);
    CHECK(FILEOP(SLF_MAKE_SONG) == OK && poll() == NB_FILE_SEND);
    fm1_engine.detached();                    /* the send cut */
    CHECK(job() == SLS_J_IDLE);
    CHECK(poll() == NB_FILE_NONE && job() == SLS_J_IDLE);   /* (the next attach) not MADE */
    CHECK(FILEOP(SLF_MAKE_SONG) == OK);         /* asked, not yet sent: a detach drops it too */
    fm1_engine.detached();
    CHECK(job() == SLS_J_IDLE && poll() == NB_FILE_NONE);
    /* a take cut: its file_taken (ok 0) just before the detached hook */
    CHECK(FILEOP(SLF_TAKE_SONG) == OK && poll() == NB_FILE_TAKE);
    fm1_engine.file_taken(NULL, 0, 0, 0);
    fm1_engine.detached();
    CHECK(job() == SLS_J_TAKEN && res() == SLF_R_BAD);   /* (ended before the detach: its result stays) */
    /* a take cut, its file_taken after the detached hook: ignored */
    CHECK(FILEOP(SLF_TAKE_SONG) == OK && poll() == NB_FILE_TAKE);
    fm1_engine.detached();
    CHECK(job() == SLS_J_IDLE);
    fm1_engine.file_taken(NULL, 0, 0, 0);
    CHECK(job() == SLS_J_IDLE);
    /* ... or on the next attach, after a new TAKE was asked but before its poll: ignored, the new take goes on */
    CHECK(FILEOP(SLF_TAKE_SONG) == OK && poll() == NB_FILE_TAKE);
    fm1_engine.detached();
    CHECK(FILEOP(SLF_TAKE_SONG) == OK);
    fm1_engine.file_taken(NULL, 0, 0, 0);
    CHECK(job() == SLS_J_TAKING);
    CHECK(poll() == NB_FILE_TAKE);
    fm1_engine.file_taken(img, n, SLF_K_SONG, 1);
    CHECK(job() == SLS_J_TAKEN && res() == SLF_R_OK);
    fm1_engine.file_taken(img, n, SLF_K_SONG, 1);   /* (a second result for one take: ignored) */
    CHECK(job() == SLS_J_TAKEN && res() == SLF_R_OK);
    return fresh_ok();
}
static void test_detach_resets_job(void) { CHECK_FRESH(detach_resets_job_body); }

/* ------------------------------------------------------------------------------------------------ fresh --- */
static uint64_t fresh_until_first_change_body(void)
{
    CHECK(parse_with(engines, "", &g_o) == 0);
    CHECK(fm1_engine.init() == 0 && fm1_engine.attach_setup() == 0);
    blocks(2);
    CHECK(fresh() && chg() == 0 && cfg_chg() == 0);
    CHECK(slc(SLC_SELECT, 2, 0, 0, 0, 0) == OK && VIEW(SLV_CARDS, 0) == OK && fresh());
    play(1);
    play(0);
    CHECK(fresh());
    /* (final review, minor 2) a fresh engine makes no image to save: its empty song or settings would go over a file */
    CHECK(FILEOP(SLF_MAKE_SONG) == BAD && FILEOP(SLF_MAKE_CFG) == BAD && job() == SLS_J_IDLE);
    CHECK(poll() == NB_FILE_NONE && fresh());
    CHECK(FILEOP(SLF_TAKE_CFG) == OK && job() == SLS_J_TAKING);   /* a take is the come-back: allowed */
    fm1_engine.detached();                    /* (ends the take asked) */
    CHECK(job() == SLS_J_IDLE && fresh());
    CHECK(SAVED(SLF_SAVED, 0) == OK && fresh());
    fm1_engine.detached();
    CHECK(fresh());
    CHECK(slc(SLC_PARAM, 0, SL_P_LEVEL, SLC_MODE_ADD, 1, 0) == OK);
    CHECK(!fresh() && chg() == 1);
    return fresh_ok();
}
static void test_fresh_until_first_change(void) { CHECK_FRESH(fresh_until_first_change_body); }

static uint64_t fresh_settings_change_body(void)
{
    CHECK(parse_with(engines, "", &g_o) == 0);
    CHECK(fm1_engine.init() == 0);
    CHECK(fresh());
    CHECK(slc(SLC_FAV, 1, 0, 0, 0, 0) == OK);
    CHECK(!fresh() && chg() == 0 && cfg_chg() == 1);
    return fresh_ok();
}
static void test_fresh_cleared_by_settings_change(void) { CHECK_FRESH(fresh_settings_change_body); }

static uint64_t fresh_cleared_by_take_body(void)
{
    static uint8_t img[NXB_MAX];
    CHECK(parse_with(engines, "", &g_o) == 0);
    CHECK(fm1_engine.init() == 0);
    blocks(2);
    uint16_t n = nxb_make(img, sizeof img);
    CHECK(fresh());
    CHECK(take(SLF_TAKE_SONG, img, n, SLF_K_SONG, 0) == SLF_R_BAD && fresh());   /* a failed take: no load */
    img[50] ^= 1;
    CHECK(take(SLF_TAKE_SONG, img, n, SLF_K_SONG, 1) == SLF_R_BAD && fresh());
    img[50] ^= 1;
    CHECK(take(SLF_TAKE_SONG, img, n, SLF_K_SONG, 1) == SLF_R_OK);
    CHECK(!fresh());
    return fresh_ok();
}
static void test_fresh_cleared_by_take(void) { CHECK_FRESH(fresh_cleared_by_take_body); }

static uint64_t fresh_cleared_by_cfg_take_body(void)
{
    static uint8_t img[NXC_LEN];
    CHECK(parse_with(engines, "", &g_o) == 0);
    CHECK(fm1_engine.init() == 0);
    CHECK(cfg_make(img, sizeof img) == NXC_LEN && fresh());
    CHECK(take(SLF_TAKE_CFG, img, NXC_LEN, SLF_K_CFG, 1) == SLF_R_OK);
    const uint8_t *s = st();
    CHECK(!(s[SLS_SONG] & SLS_G_FRESH) && u16(s, SLS_CFG_SAVED) == u16(s, SLS_CFG_CHG) && u16(s, SLS_CHG) == 0);
    return fresh_ok();
}
static void test_fresh_cleared_by_cfg_take(void) { CHECK_FRESH(fresh_cleared_by_cfg_take_body); }

/* ------------------------------------------------------------------------------------- user sounds, favs --- */
static uint64_t user_and_fav_bump_cfg_body(void)
{
    setup();
    uint16_t c = chg(), cc = cfg_chg();
    CHECK(slc(SLC_USER, SLU_SAVE, 6, 0, 0, 0) == OK);
    CHECK(msg_is(st(), "SAVED U07") && core_user_used(6));
    CHECK(cfg_chg() == cc + 1 && chg() == c);
    CHECK(slc(SLC_FAV, 1, 0, 0, 0, 0) == OK);
    CHECK(msg_is(st(), "FAV ADDED") && cfg_chg() == cc + 2 && chg() == c);
    CHECK(slc(SLC_USER, SLU_ERASE, 6, 0, 0, 0) == OK);
    CHECK(msg_is(st(), "ERASED U07") && !core_user_used(6) && cfg_chg() == cc + 3 && chg() == c);
    return fresh_ok();
}
static void test_user_and_fav_bump_cfg(void) { CHECK_FRESH(user_and_fav_bump_cfg_body); }

/* SLOOP's USER page (upreset.c up_ui): LOAD a sound (a change of the song), SAVE and ERASE (of the settings) */
static uint64_t user_page_body(void)
{
    setup();
    uint32_t e0 = core_track_engine(0), e1 = core_track_engine(1);
    CHECK(e0 != e1);
    CHECK(slc(SLC_USER, SLU_LOAD, 3, 0, 0, 0) == OK && msg_is(st(), "EMPTY SLOT"));
    CHECK(slc(SLC_USER, SLU_ERASE, 3, 0, 0, 0) == OK && msg_is(st(), "EMPTY SLOT"));
    uint16_t cc = cfg_chg();
    CHECK(slc(SLC_USER, SLU_SAVE, 3, 0, 0, 0) == OK && msg_is(st(), "SAVED U04") && cfg_chg() == cc + 1);
    CHECK(slc(SLC_SELECT, 1, 0, 0, 0, 0) == OK);
    uint16_t c = chg();
    CHECK(slc(SLC_USER, SLU_LOAD, 3, 0, 0, 0) == OK && msg_is(st(), "LOADED U04"));
    CHECK(core_track_engine(1) == e0 && chg() == c + 1 && cfg_chg() == cc + 1);
    /* its sound now: the user slot, as a favourite too */
    CHECK(slc(SLC_FAV, 1, 0, 0, 0, 0) == OK && msg_is(st(), "FAV ADDED") && core_fav(0) == (0x8000u | 3u));
    CHECK(slc(SLC_SELECT, 3, 0, 0, 0, 0) == OK);
    CHECK(slc(SLC_USER, SLU_SAVE, 4, 0, 0, 0) == OK && msg_is(st(), "DRUM TRACK: NO SOUND"));
    CHECK(slc(SLC_USER, SLU_LOAD, 3, 0, 0, 0) == OK && msg_is(st(), "DRUM TRACK: NO SOUND"));
    CHECK(!core_user_used(4) && cfg_chg() == cc + 2);
    CHECK(slc(SLC_SELECT, 0, 0, 0, 0, 0) == OK);
    play(1);
    /* playing: SAVE and ERASE too (the settings reach the card once stopped) */
    CHECK(slc(SLC_USER, SLU_SAVE, 4, 0, 0, 0) == OK && msg_is(st(), "SAVED U05") && core_user_used(4));
    CHECK(cfg_chg() == cc + 3);
    CHECK(slc(SLC_USER, SLU_ERASE, 3, 0, 0, 0) == OK && msg_is(st(), "ERASED U04") && !core_user_used(3));
    CHECK(cfg_chg() == cc + 4);
    CHECK(slc(SLC_USER, SLU_LOAD, 4, 0, 0, 0) == OK && msg_is(st(), "LOADED U05"));   /* (a load plays on) */
    play(0);
    CHECK(slc(SLC_USER, 3, 0, 0, 0, 0) == BAD && slc(SLC_USER, SLU_LOAD, 32, 0, 0, 0) == BAD);
    return fresh_ok();
}
static void test_user_page(void) { CHECK_FRESH(user_page_body); }

/* SLOOP 2.7 favourites (ui.c fav_toggle): the selected track's sound */
static uint64_t fav_body(void)
{
    setup();
    uint16_t cc = cfg_chg();
    uint16_t row = u16(st(), SLS_TRK(0) + SLS_T_SOUND);
    CHECK(row != SLS_SOUND_NONE);
    CHECK(slc(SLC_FAV, 0, 0, 0, 0, 0) == OK && cfg_chg() == cc);   /* not there: nothing */
    CHECK(slc(SLC_FAV, 1, 0, 0, 0, 0) == OK && msg_is(st(), "FAV ADDED") && core_fav(0) == row);
    CHECK(slc(SLC_FAV, 1, 0, 0, 0, 0) == OK && msg_is(st(), "FAV: ALREADY") && cfg_chg() == cc + 1);
    CHECK(slc(SLC_SELECT, 1, 0, 0, 0, 0) == OK && slc(SLC_FAV, 1, 0, 0, 0, 0) == OK);
    CHECK(core_fav(1) == u16(st(), SLS_TRK(1) + SLS_T_SOUND) && cfg_chg() == cc + 2);
    CHECK(slc(SLC_SELECT, 0, 0, 0, 0, 0) == OK && slc(SLC_FAV, 0, 0, 0, 0, 0) == OK);
    CHECK(msg_is(st(), "FAV REMOVED") && core_fav(0) == u16(st(), SLS_TRK(1) + SLS_T_SOUND) && core_fav(1) == 0xFFFF);
    CHECK(cfg_chg() == cc + 3);
    CHECK(slc(SLC_SELECT, 3, 0, 0, 0, 0) == OK && slc(SLC_FAV, 1, 0, 0, 0, 0) == OK && cfg_chg() == cc + 3);
    CHECK(slc(SLC_SELECT, 0, 0, 0, 0, 0) == OK);
    for (uint8_t r = 0; r < 20; r++)
        CHECK(slc(SLC_SOUND, 0, SLC_MODE_SET, r, 0, 0) == OK && slc(SLC_FAV, 1, 0, 0, 0, 0) == OK);
    CHECK(msg_is(st(), "FAVS FULL (16)"));
    CHECK(slc(SLC_FAV, 2, 0, 0, 0, 0) == BAD);
    return fresh_ok();
}
static void test_fav(void) { CHECK_FRESH(fav_body); }

/* --------------------------------------------------------------------------------------------- --dump-dir --- */
static char g_dir[64];
static int file_is(const char *name, const uint8_t *want, uint16_t n)
{
    char path[128];
    static uint8_t got[NBNX_FILE_MAX + 1];
    snprintf(path, sizeof path, "%s/%s", g_dir, name);
    for (int tries = 0; tries < 200; tries++) {     /* (the engine writes from a thread of its own: up to 2 s) */
        FILE *f = fopen(path, "rb");
        if (f) {
            size_t r = fread(got, 1, sizeof got, f);
            fclose(f);
            if (r == n && !memcmp(got, want, n)) return 1;
        }
        struct timespec ts = { 0, 10000000 };
        nanosleep(&ts, NULL);
    }
    printf("  %s: missing or not the image\n", path);
    return 0;
}
static uint64_t dump_dir_body(void)
{
    static uint8_t img[NXB_MAX], cimg[NXC_LEN];
    char args[96];
    snprintf(args, sizeof args, "--dump-dir %s", g_dir);
    setup_args(args);
    put_step(0, 0, 48);
    make(SLF_MAKE_SONG, SLF_K_SONG);
    uint16_t n = g_len;
    memcpy(img, g_buf, n);
    CHECK(take(SLF_TAKE_SONG, img, n, SLF_K_SONG, 1) == SLF_R_OK);
    CHECK(file_is("made-1.nxb", img, n) && file_is("took-1.nxb", img, n));
    make(SLF_MAKE_CFG, SLF_K_CFG);
    memcpy(cimg, g_buf, NXC_LEN);
    CHECK(file_is("made-1.cfg", cimg, NXC_LEN));
    put_step(0, 2, 50);
    make(SLF_MAKE_SONG, SLF_K_SONG);
    CHECK(file_is("made-2.nxb", g_buf, g_len) && file_is("made-1.nxb", img, n));
    CHECK(take(SLF_TAKE_SONG, img, n, SLF_K_SONG, 0) == SLF_R_BAD);   /* (a failed take: no image to keep) */
    char path[128];
    snprintf(path, sizeof path, "%s/took-2.nxb", g_dir);
    usleep(100000);
    CHECK(access(path, F_OK) != 0);
    return fresh_ok();
}
static void test_dump_dir(void)
{
    snprintf(g_dir, sizeof g_dir, "/tmp/nextbox-dump-XXXXXX");
    CHECK(mkdtemp(g_dir) != NULL);
    CHECK_FRESH(dump_dir_body);
    char cmd[128];
    snprintf(cmd, sizeof cmd, "rm -rf %s", g_dir);
    CHECK(system(cmd) == 0);
}

static uint64_t dump_dir_off_body(void)
{
    setup();                                    /* (no --dump-dir: the hooks work as ever, nothing written) */
    make(SLF_MAKE_SONG, SLF_K_SONG);
    return fresh_ok();
}
static void test_dump_dir_off(void) { CHECK_FRESH(dump_dir_off_body); }

static uint64_t dump_dir_demo_refused_body(void)
{
    cap_begin(STDERR_FILENO);
    int r = parse_with(engines, "--demo --dump-dir /tmp", &g_o);
    const char *err = cap_end();
    CHECK(r == 2 && strstr(err, "--dump-dir takes DIR, attach mode only") != NULL);
    return fresh_ok();
}
static void test_dump_dir_demo_refused(void) { CHECK_FRESH(dump_dir_demo_refused_body); }

static void test_hooks(void)
{
    CHECK(fm1_engine.file_poll != NULL && fm1_engine.file_taken != NULL && fm1_engine.detached != NULL);
}

int main(void)
{
    RUN(test_hooks);
    RUN(test_counter_bumps);
    RUN(test_saved_clears_unsaved);
    RUN(test_saved_with_old_counter_stays_unsaved);
    RUN(test_make_song_job);
    RUN(test_take_song_ok_and_bad);
    RUN(test_make_refused_while_playing);
    RUN(test_cfg_job);
    RUN(test_detach_resets_job);
    RUN(test_fresh_until_first_change);
    RUN(test_fresh_cleared_by_settings_change);
    RUN(test_fresh_cleared_by_take);
    RUN(test_fresh_cleared_by_cfg_take);
    RUN(test_user_and_fav_bump_cfg);
    RUN(test_user_page);
    RUN(test_fav);
    RUN(test_dump_dir);
    RUN(test_dump_dir_off);
    RUN(test_dump_dir_demo_refused);
    T_DONE();
}
