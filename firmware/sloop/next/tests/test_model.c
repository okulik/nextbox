/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of model.c: state blocks encoded here in plain C with the layout of proto/sloop_state.h, as the engine
 * writes them (pi/src/sloop_engine_cmd.c, sloop_state), then decoded and diffed. */
#include <stdint.h>
#include <string.h>
#include "t.h"
#include "../model.h"

/* What the engine knows, in its own terms; enc() lays it out as sloop_state does */
typedef struct {
    int playing, sel, solo, clock, bpm, swing, tune;
    struct { int engine, sound, mute, level, pan, slen, pos; uint8_t occ[8]; } t[4];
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

int main(void)
{
    RUN(test_decode_roundtrip);
    RUN(test_bad_version);
    RUN(test_diff_bits);
    T_DONE();
}
