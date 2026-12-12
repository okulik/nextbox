/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of model.c: state blocks encoded here in plain C with the layout of proto/sloop_state.h (version 5, the
 * layout of version 3 with SLS_THEME), as
 * the engine writes them (pi/src/sloop_engine_cmd.c, sloop_state), then decoded and diffed. */
#include <stdint.h>
#include <string.h>
#include "t.h"
#include "../model.h"
#include "../../proto/sloop_cmd.h"

/* What the engine knows, in its own terms; enc() lays it out as sloop_state does */
typedef struct {
    int playing, sel, solo, clock, bpm, swing, tune, theme;
    struct { int engine, sound, mute, level, pan, slen, pos; uint8_t occ[8]; } t[4];
    /* version 2 */
    int rec, rec_trk, rec_beat, rec_mode, rec_start, rec_quant, ft_secs, ft_bars, ft_bpm;
    int undo, view, vgroup, held_n, held_step, msg_seq, er, dmute;
    const char *msg, *txt0, *txt1;
    int vals[SLS_NVALS];
    /* version 3 */
    int song, sec_used, sec_live, sec_next, chain_n, chain[8], song_n, song_pos, song_bar, song_cur;
    int song_e[16][2];
    int chg, chg_saved, cfg_chg, cfg_saved, job, job_kind, job_res, job_chg;
} proj_t;

static void put16(uint8_t *b, int v)
{
    b[0] = (uint8_t)((unsigned)v & 0xFF);
    b[1] = (uint8_t)(((unsigned)v >> 8) & 0xFF);
}

static void enc(const proj_t *p, uint8_t *buf)
{
    memset(buf, 0, SLS_LEN);
    buf[SLS_FLAGS] = p->playing ? SLS_F_PLAYING : 0;
    buf[SLS_SEL] = (uint8_t)p->sel;
    buf[SLS_SOLO] = (uint8_t)p->solo;
    buf[SLS_CLICK] = (uint8_t)p->clock;
    put16(buf + SLS_BPM, p->bpm);
    put16(buf + SLS_SWING, p->swing);
    put16(buf + SLS_TUNE, p->tune);
    buf[SLS_THEME] = (uint8_t)p->theme;
    for (int k = 0; k < 4; k++) {
        uint8_t *t = buf + SLS_TRK(k), steps = 0;
        t[SLS_T_ENGINE] = k == 3 ? SLS_ENGINE_DRUMS : (uint8_t)p->t[k].engine;
        put16(t + SLS_T_SOUND, p->t[k].sound);
        memcpy(t + SLS_T_OCC, p->t[k].occ, 8);
        for (int i = 0; i < 8; i++)
            steps |= p->t[k].occ[i];
        t[SLS_T_FLAGS] = (uint8_t)((p->t[k].mute ? SLS_TF_MUTE : 0) | (steps ? SLS_TF_STEPS : 0));
        put16(t + SLS_T_LEVEL, p->t[k].level);
        put16(t + SLS_T_PAN, p->t[k].pan);
        put16(t + SLS_T_SLEN, p->t[k].slen);
        t[SLS_T_POS] = (uint8_t)(int8_t)p->t[k].pos;
    }
    buf[SLS_REC] = (uint8_t)p->rec;
    buf[SLS_REC_TRK] = (uint8_t)p->rec_trk;
    buf[SLS_REC_BEAT] = (uint8_t)p->rec_beat;
    buf[SLS_REC_MODE] = (uint8_t)p->rec_mode;
    buf[SLS_REC_START] = (uint8_t)p->rec_start;
    buf[SLS_REC_QUANT] = (uint8_t)p->rec_quant;
    buf[SLS_FT_SECS] = (uint8_t)p->ft_secs;
    buf[SLS_FT_BARS] = (uint8_t)p->ft_bars;
    put16(buf + SLS_FT_BPM, p->ft_bpm);
    buf[SLS_UNDO] = (uint8_t)p->undo;
    buf[SLS_VIEW] = (uint8_t)p->view;
    buf[SLS_VGROUP] = (uint8_t)p->vgroup;
    buf[SLS_HELD_N] = (uint8_t)p->held_n;
    buf[SLS_HELD_STEP] = (uint8_t)p->held_step;
    buf[SLS_MSG_SEQ] = (uint8_t)p->msg_seq;
    buf[SLS_ER] = (uint8_t)p->er;
    put16(buf + SLS_DMUTE, p->dmute);
    if (p->msg)
        memcpy(buf + SLS_MSG, p->msg, strlen(p->msg) < SLS_MSG_LEN ? strlen(p->msg) : SLS_MSG_LEN);
    if (p->txt0)
        memcpy(buf + SLS_TXT(0), p->txt0, strlen(p->txt0));
    if (p->txt1)
        memcpy(buf + SLS_TXT(1), p->txt1, strlen(p->txt1));
    for (int i = 0; i < SLS_NVALS; i++)
        put16(buf + SLS_VAL(i), p->vals[i]);
    buf[SLS_SONG] = (uint8_t)p->song;
    buf[SLS_SEC_USED] = (uint8_t)p->sec_used;
    buf[SLS_SEC_LIVE] = (uint8_t)p->sec_live;
    buf[SLS_SEC_NEXT] = (uint8_t)p->sec_next;
    buf[SLS_CHAIN_N] = (uint8_t)p->chain_n;
    for (int i = 0; i < 8; i++)
        buf[SLS_CHAIN + i] = (uint8_t)p->chain[i];
    buf[SLS_SONG_N] = (uint8_t)p->song_n;
    buf[SLS_SONG_POS] = (uint8_t)p->song_pos;
    buf[SLS_SONG_BAR] = (uint8_t)p->song_bar;
    buf[SLS_SONG_CUR] = (uint8_t)p->song_cur;
    for (int i = 0; i < 16; i++) {
        buf[SLS_SONG_E + 2 * i] = (uint8_t)p->song_e[i][0];
        buf[SLS_SONG_E + 2 * i + 1] = (uint8_t)p->song_e[i][1];
    }
    put16(buf + SLS_CHG, p->chg);
    put16(buf + SLS_CHG_SAVED, p->chg_saved);
    put16(buf + SLS_CFG_CHG, p->cfg_chg);
    put16(buf + SLS_CFG_SAVED, p->cfg_saved);
    buf[SLS_JOB] = (uint8_t)p->job;
    buf[SLS_JOB_KIND] = (uint8_t)p->job_kind;
    buf[SLS_JOB_RES] = (uint8_t)p->job_res;
    put16(buf + SLS_JOB_CHG, p->job_chg);
}

/* A new project: 90 BPM, the four default sounds, stopped */
static proj_t fresh(void)
{
    proj_t p;
    memset(&p, 0, sizeof p);
    p.bpm = 90;
    for (int k = 0; k < 4; k++) {
        p.t[k].engine = k;
        p.t[k].level = 104;
        p.t[k].slen = 16;
        p.t[k].pos = -1;
    }
    p.t[0].sound = 0;
    p.t[1].sound = 22;
    p.t[2].sound = 90;
    p.t[3].sound = 5;
    p.held_step = 0xFF;
    p.rec_quant = 1;
    p.rec_trk = 0;
    p.sec_live = -1;
    p.sec_next = -1;
    p.song_n = 1;
    p.song_pos = 0xFF;
    return p;
}

static sl_view_t view_of(const proj_t *p)
{
    uint8_t buf[SLS_LEN];
    sl_view_t v;
    memset(&v, 0x55, sizeof v);
    enc(p, buf);
    CHECK(sl_decode(buf, SLS_LEN, SLS_VER, &v) == 1);
    return v;
}

static void test_decode_roundtrip(void)
{
    proj_t p = fresh();
    p.playing = 1;
    p.sel = 2;
    p.solo = 0x05;
    p.clock = 2;
    p.bpm = 240;
    p.swing = 50;
    p.tune = -50;
    p.t[1].mute = 1;
    p.t[1].level = 127;
    p.t[2].pan = -64;
    p.t[2].slen = 64;
    p.t[2].pos = 63;
    p.t[0].pos = 0;
    p.t[0].occ[0] = 0x11;
    p.t[0].occ[7] = 0x80;
    p.t[3].sound = 45;
    p.t[1].sound = SLS_SOUND_NONE;
    sl_view_t v = view_of(&p);
    CHECK(v.flags == SLS_F_PLAYING);
    CHECK(v.sel == 2);
    CHECK(v.solo == 0x05);
    CHECK(v.click == 2);
    CHECK(v.bpm == 240);
    CHECK(v.swing == 50);
    CHECK(v.tune == -50);
    CHECK(v.trk[0].engine == 0 && v.trk[1].engine == 1 && v.trk[2].engine == 2);
    CHECK(v.trk[3].engine == SLS_ENGINE_DRUMS);
    CHECK(v.trk[0].sound == 0);
    CHECK(v.trk[1].sound == SLS_SOUND_NONE);
    CHECK(v.trk[2].sound == 90);
    CHECK(v.trk[3].sound == 45);
    CHECK(v.trk[0].flags == SLS_TF_STEPS);
    CHECK(v.trk[1].flags == SLS_TF_MUTE);
    CHECK(v.trk[1].level == 127);
    CHECK(v.trk[3].level == 104);
    CHECK(v.trk[2].pan == -64);
    CHECK(v.trk[2].slen == 64);
    CHECK(v.trk[0].slen == 16);
    CHECK(v.trk[2].pos == 63);
    CHECK(v.trk[0].pos == 0);
    CHECK(v.trk[1].pos == -1);
    CHECK(v.trk[0].occ[0] == 0x11 && v.trk[0].occ[7] == 0x80);
    CHECK(v.trk[0].occ[1] == 0 && v.trk[1].occ[0] == 0);
}

static void test_bad_version(void)
{
    proj_t p = fresh();
    uint8_t buf[SLS_LEN + 8];
    sl_view_t v, before;
    enc(&p, buf);
    memset(&v, 0x55, sizeof v);
    memcpy(&before, &v, sizeof v);
    CHECK(sl_decode(buf, SLS_LEN, SLS_VER + 1, &v) == 0);   /* another layout version */
    CHECK(sl_decode(buf, SLS_LEN, 0, &v) == 0);
    CHECK(sl_decode(buf, SLS_LEN - 1, SLS_VER, &v) == 0);
    CHECK(sl_decode(buf, 0, SLS_VER, &v) == 0);
    CHECK(memcmp(&v, &before, sizeof v) == 0);
    CHECK(sl_decode(buf, SLS_LEN + 8, SLS_VER, &v) == 1);   /* a longer block (a later layout) is fine */
    CHECK(v.bpm == 90);
}

/* A version 1 block (112 bytes, the four tracks only) is not taken: the app reads version 2 only */
static void test_v1_refused(void)
{
    proj_t p = fresh();
    uint8_t buf[SLS_LEN];
    sl_view_t v, before;
    enc(&p, buf);
    memset(&v, 0x55, sizeof v);
    memcpy(&before, &v, sizeof v);
    CHECK(sl_decode(buf, SLS_V2, 1, &v) == 0);
    CHECK(sl_decode(buf, SLS_LEN, 1, &v) == 0);
    CHECK(sl_decode(buf, SLS_V2, SLS_VER, &v) == 0);
    CHECK(memcmp(&v, &before, sizeof v) == 0);
}

static void test_decode_v2(void)
{
    proj_t p = fresh();
    p.rec = SLS_R_FREE | SLS_R_EMPTY;
    p.rec_trk = 2;
    p.rec_beat = 3;
    p.rec_mode = 1;
    p.rec_start = 1;
    p.rec_quant = 0;
    p.ft_secs = 7;
    p.ft_bars = 4;
    p.ft_bpm = 123;
    p.undo = 3;
    p.view = SLV_DRUMS;
    p.vgroup = SLV_D_SOUND;
    p.held_n = 2;
    p.held_step = 37;
    p.msg_seq = 200;
    p.er = SLS_ER_MUTE | SLS_ER_NOW;
    p.dmute = 0x8005;
    p.msg = "STEP FULL: 4 NOTES      ";               /* 24 characters: no NUL in the block */
    p.txt0 = "CUT";
    p.txt1 = "-123456789AB";                          /* 12: no NUL either */
    for (int i = 0; i < SLS_NVALS; i++)
        p.vals[i] = i * 1000 - 12000;
    sl_view_t v = view_of(&p);
    CHECK(v.rec == (SLS_R_FREE | SLS_R_EMPTY));
    CHECK(v.rec_trk == 2 && v.rec_beat == 3 && v.rec_mode == 1 && v.rec_start == 1 && v.rec_quant == 0);
    CHECK(v.ft_secs == 7 && v.ft_bars == 4 && v.ft_bpm == 123);
    CHECK(v.undo == 3 && v.view == SLV_DRUMS && v.vgroup == SLV_D_SOUND);
    CHECK(v.held_n == 2 && v.held_step == 37);
    CHECK(v.msg_seq == 200);
    CHECK(v.er == (SLS_ER_MUTE | SLS_ER_NOW));
    CHECK(v.dmute == 0x8005);
    CHECK(strcmp(v.msg, "STEP FULL: 4 NOTES      ") == 0);
    CHECK(strcmp(v.txt[0], "CUT") == 0);
    CHECK(strcmp(v.txt[1], "-123456789AB") == 0);
    CHECK(v.vals[0] == -12000 && v.vals[12] == 0 && v.vals[23] == 11000);
    p.msg = "UNDO";
    v = view_of(&p);
    CHECK(strcmp(v.msg, "UNDO") == 0);
    /* the version 1 part is still there */
    CHECK(v.bpm == 90 && v.trk[3].engine == SLS_ENGINE_DRUMS);
}

static void test_diff_v2_bits(void)
{
    proj_t p = fresh(), q;
    sl_view_t a = view_of(&p), b;

    q = p; q.rec = SLS_R_ARMED; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_REC);
    q = p; q.rec_trk = 3; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_REC);
    q = p; q.rec_beat = 4; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_REC);
    q = p; q.rec_mode = 1; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_REC);
    q = p; q.ft_secs = 1; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_REC);
    q = p; q.ft_bpm = 100; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_REC);

    q = p; q.msg_seq = 1; q.msg = "UNDO"; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_MSG);
    q = p; q.msg_seq = 1; b = view_of(&q);           /* the same text again: still a new message */
    CHECK(sl_diff(&a, &b) == SLD_MSG);

    q = p; q.vals[5] = 3; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_VALS);
    q = p; q.txt1 = "30"; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_VALS);
    q = p; q.undo = 1; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_VALS);
    q = p; q.view = SLV_STEPS; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_VALS);
    q = p; q.held_step = 4; q.held_n = 1; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_VALS);
    q = p; q.dmute = 4; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_VALS);
    q = p; q.er = SLS_ER_NOW; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_VALS);

    /* the bits are distinct, and the pattern bits (al_slots) above all of them */
    CHECK((SLD_REC & SLD_MSG) == 0 && (SLD_MSG & SLD_VALS) == 0 && (SLD_REC & SLD_VALS) == 0);
    CHECK(((SLD_REC | SLD_MSG | SLD_VALS) & 0x3FF) == 0);
    CHECK(SLD_PAT(0) > SLD_VALS && SLD_PAT(3) == SLD_PAT(0) << 3);
    CHECK(((SLD_PAT(0) | SLD_PAT(1) | SLD_PAT(2) | SLD_PAT(3)) & (SLD_REC | SLD_MSG | SLD_VALS | 0x3FF)) == 0);
    CHECK((SLD_ALL & SLD_PAT(3)) && (SLD_ALL & SLD_REC) && (SLD_ALL & SLD_POS));
}

static void test_diff_bits(void)
{
    proj_t p = fresh(), q;
    sl_view_t a = view_of(&p), b;

    b = view_of(&p);
    CHECK(sl_diff(&a, &b) == 0);

    q = p; q.bpm = 91; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_HEAD);
    q = p; q.sel = 1; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_HEAD);
    q = p; q.playing = 1; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_HEAD);

    q = p; q.t[2].level = 50; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_TRK(2));
    q = p; q.t[1].sound = 23; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_TRK(1));
    q = p; q.t[3].mute = 1; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_TRK(3));
    q = p; q.t[0].slen = 64; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_TRK(0));

    /* occupancy: the steps only, though the engine also sets SLS_TF_STEPS for the first step on */
    q = p; q.t[0].occ[1] = 0x02; b = view_of(&q);          /* step 9 */
    CHECK(sl_diff(&a, &b) == SLD_STEPS(0));
    q = p; q.t[3].occ[7] = 0x80; b = view_of(&q);          /* step 63 */
    CHECK(sl_diff(&a, &b) == SLD_STEPS(3));

    q = p; q.t[2].pos = 5; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_POS);

    /* several at once */
    q = p; q.bpm = 120; q.t[1].pan = 3; q.t[2].occ[0] = 1; q.t[0].pos = 0; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == (SLD_HEAD | SLD_TRK(1) | SLD_STEPS(2) | SLD_POS));
    CHECK(sl_diff(&b, &a) == (SLD_HEAD | SLD_TRK(1) | SLD_STEPS(2) | SLD_POS));
}

static proj_t song_proj(void)
{
    proj_t p = fresh();
    p.song = SLS_G_SONGMODE | SLS_G_SREC | SLS_G_SONGRUN | SLS_G_FRESH;
    p.sec_used = 0x0B;
    p.sec_live = 2;
    p.sec_next = 3;
    p.chain_n = 3;
    for (int i = 0; i < 8; i++)
        p.chain[i] = i < 3 ? (i * 2) % 4 : 0;
    p.song_n = 9;
    p.song_pos = 4;
    p.song_bar = 17;
    p.song_cur = 8;
    for (int i = 0; i < 16; i++) {
        p.song_e[i][0] = i & 3;
        p.song_e[i][1] = 1 + i * 4;
    }
    p.chg = 0xFFFE;
    p.chg_saved = 0x1234;
    p.cfg_chg = 300;
    p.cfg_saved = 299;
    p.job = SLS_J_MADE;
    p.job_kind = 2;
    p.job_res = SLF_R_NEWER;
    p.job_chg = 0xABCD;
    return p;
}

static void test_decode_v3_song(void)
{
    proj_t p = song_proj();
    sl_view_t v = view_of(&p);
    CHECK(v.song == (SLS_G_SONGMODE | SLS_G_SREC | SLS_G_SONGRUN | SLS_G_FRESH));
    CHECK(v.sec_used == 0x0B && v.sec_live == 2 && v.sec_next == 3);
    CHECK(v.chain_n == 3 && v.chain[0] == 0 && v.chain[1] == 2 && v.chain[2] == 0 && v.chain[7] == 0);
    CHECK(v.song_n == 9 && v.song_pos == 4 && v.song_bar == 17 && v.song_cur == 8);
    for (int i = 0; i < 16; i++)
        CHECK(v.song_e[i][0] == (i & 3) && v.song_e[i][1] == 1 + i * 4);
    CHECK(v.chg == 0xFFFE && v.chg_saved == 0x1234 && v.cfg_chg == 300 && v.cfg_saved == 299);
    CHECK(v.job == SLS_J_MADE && v.job_kind == 2 && v.job_res == SLF_R_NEWER && v.job_chg == 0xABCD);
    CHECK(SL_FRESH(&v));
    p = fresh();
    p.sec_live = -1;
    v = view_of(&p);
    CHECK((int8_t)v.sec_live == -1 && (int8_t)v.sec_next == -1 && v.song_pos == 0xFF);
    CHECK(!SL_FRESH(&v));
}

static void test_decode_v2_refused(void)
{
    proj_t p = song_proj();
    uint8_t buf[SLS_LEN];
    sl_view_t v, before;
    enc(&p, buf);
    memset(&v, 0x55, sizeof v);
    memcpy(&before, &v, sizeof v);
    CHECK(sl_decode(buf, SLS_LEN, 2, &v) == 0);
    CHECK(sl_decode(buf, 228, 2, &v) == 0);
    CHECK(sl_decode(buf, 228, SLS_VER, &v) == 0);
    CHECK(memcmp(&v, &before, sizeof v) == 0);
}

/* State v5 (plan 5b: SLS_THEME, the page views) and nothing else: a v4 block of the same layout is refused, so a
 * Next app and a Pi of another plan show NO PI */
static void test_v5_only(void)
{
    proj_t p = fresh();
    uint8_t buf[SLS_LEN];
    sl_view_t v, before;
    enc(&p, buf);
    memset(&v, 0x55, sizeof v);
    memcpy(&before, &v, sizeof v);
    CHECK(SLS_VER == 5);
    CHECK(sl_decode(buf, SLS_LEN, 4, &v) == 0);
    CHECK(sl_decode(buf, SLS_LEN, 6, &v) == 0);
    CHECK(memcmp(&v, &before, sizeof v) == 0);
    CHECK(sl_decode(buf, SLS_LEN, 5, &v) == 1);
}

/* SLS_THEME (v5): the HOME COLOR, 0..4 (GREEN .. MONO); a change is a header change (the screens recolour) */
static void test_theme_decoded(void)
{
    proj_t p = fresh(), q;
    sl_view_t a, b;

    for (int t = 0; t < 5; t++) {
        q = p;
        q.theme = t;
        b = view_of(&q);
        CHECK(b.theme == t);
    }
    p.theme = 4;                   /* SLOOP default: MONO */
    a = view_of(&p);
    CHECK(a.theme == 4);
    q = p;
    q.theme = 1;
    b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_HEAD);
}

static void test_diff_song_and_file(void)
{
    proj_t p = fresh(), q;
    sl_view_t a = view_of(&p), b;
    CHECK(sl_diff(&a, &a) == 0);
    q = p; q.song = SLS_G_SONGRUN; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_SONG);
    q = p; q.sec_used = 1; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_SONG);
    q = p; q.sec_live = 1; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_SONG);
    q = p; q.sec_next = 1; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_SONG);
    q = p; q.chain_n = 2; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_SONG);
    q = p; q.chain[7] = 3; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_SONG);
    q = p; q.song_n = 2; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_SONG);
    q = p; q.song_pos = 1; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_SONG);
    q = p; q.song_bar = 1; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_SONG);
    q = p; q.song_cur = 1; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_SONG);
    q = p; q.song_e[15][1] = 7; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_SONG);
    q = p; q.chg = 1; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_FILE);
    q = p; q.chg_saved = 1; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_FILE);
    q = p; q.cfg_chg = 1; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_FILE);
    q = p; q.cfg_saved = 1; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_FILE);
    q = p; q.job = SLS_J_MAKING; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_FILE);
    q = p; q.job_kind = 1; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_FILE);
    q = p; q.job_res = SLF_R_BAD; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_FILE);
    q = p; q.job_chg = 9; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == SLD_FILE);
    q = p; q.song = 1; q.chg = 5; b = view_of(&q);
    CHECK(sl_diff(&a, &b) == (SLD_SONG | SLD_FILE));
    CHECK((SLD_ALL & (SLD_SONG | SLD_FILE)) == (SLD_SONG | SLD_FILE));
}

static void test_unsaved_macro(void)
{
    proj_t p = fresh();
    sl_view_t v = view_of(&p);
    CHECK(!SL_UNSAVED(&v) && !SL_CFG_UNSAVED(&v));
    p.chg = 1;
    v = view_of(&p);
    CHECK(SL_UNSAVED(&v) && !SL_CFG_UNSAVED(&v));
    p.chg_saved = 1;
    p.cfg_chg = 65535;
    v = view_of(&p);
    CHECK(!SL_UNSAVED(&v) && SL_CFG_UNSAVED(&v));
    p.cfg_saved = 65535;
    v = view_of(&p);
    CHECK(!SL_CFG_UNSAVED(&v));
}

int main(void)
{
    RUN(test_decode_roundtrip);
    RUN(test_bad_version);
    RUN(test_v1_refused);
    RUN(test_decode_v2);
    RUN(test_diff_bits);
    RUN(test_diff_v2_bits);
    RUN(test_decode_v3_song);
    RUN(test_decode_v2_refused);
    RUN(test_v5_only);
    RUN(test_theme_decoded);
    RUN(test_diff_song_and_file);
    RUN(test_unsaved_macro);
    T_DONE();
}
