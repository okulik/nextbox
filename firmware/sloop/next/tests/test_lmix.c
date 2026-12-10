/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of lmix.c (the MIX layer, spec 10.19 row 143; mockup m5-performance.html screen 4) through the host
 * screen (scr_host.c): the mute tiles in the track colours (G2 when muted), the solo tiles white when on, FILL and
 * BAR from the fills, TAP> and the tempo flashing on the beat, at the cells of layout.h (LP_*); the level dials and
 * what they send (each for the track of its dial); its keys; the work of a full draw. Built with lpunch.c (the
 * helpers of the layers), savel.c and song.c, vals.c, names.c and shared.c. */
#include <stdint.h>
#include <string.h>
#include "t.h"
#include "scr_host.h"
#include "kbd.h"
#include "../lmix.h"
#include "../lpunch.h"
#include "../steps.h"
#include "../cards.h"
#include "../layout.h"
#include "../screens.h"
#include "../files.h"
#include "../../proto/sloop_cmd.h"
#define SL_IDS_NO_NAMES
#define SL_IDS_NO_LANES
#include "sloop_ids.h"

/* What kbd.asm owns on the Next */
volatile uint8_t kbd_st[2 * KBD_ROWS];
uint8_t kbd_track, kbd_base = 48;
/* What main.c, cards.c, steps.c and files.c own on the Next */
sl_view_t app_view;
vals_t app_vals;
al_t app_link;
uint8_t app_screen, steps_from;
char files_title[41];
char files_cnr[6];
char app_fname[33];
uint8_t app_again;

uint8_t app_file(uint8_t job, uint16_t arg)
{
    (void)job;
    (void)arg;
    return FR_STARTED;
}

static uint8_t ops[64], args[64][5];
static int n_ops;
static uint8_t refuse;

static uint8_t fake_send(uint8_t op, const uint8_t *a5)
{
    if (refuse)
        return 0;
    if (n_ops < 64) {
        ops[n_ops] = op;
        memcpy(args[n_ops], a5, 5);
        n_ops++;
    }
    return 1;
}

/* Stopped at 92 BPM, track 1 selected, the view SLV_MIX applied: levels 80 72 90 64, no fill, no flash, nothing
 * muted or soloed */
static sl_view_t state(void)
{
    sl_view_t v;
    uint8_t k;

    memset(&v, 0, sizeof v);
    v.bpm = 92;
    for (k = 0; k < SL_NTRACKS; k++) {
        v.trk[k].engine = k;
        v.trk[k].slen = 16;
        v.trk[k].pos = -1;
    }
    v.trk[3].engine = SLS_ENGINE_DRUMS;
    v.held_step = 0xFF;
    v.view = SLV_MIX;
    v.vals[0] = 80;
    v.vals[1] = 72;
    v.vals[2] = 90;
    v.vals[3] = 64;
    return v;
}

static int has(uint8_t y, uint8_t x, const char *s)
{
    return strncmp(host_row(y) + x, s, strlen(s)) == 0;
}

static act_t act(act_kind_t k, int a)
{
    act_t r;

    r.k = k;
    r.arg = (int8_t)a;
    return r;
}

static uint8_t key(act_kind_t k, int a)
{
    return lmix_tab_key(act(k, a), 0);
}

static void show(const sl_view_t *v)
{
    scr_init();
    memset(&app_vals, 0, sizeof app_vals);
    if (v)
        app_view = *v;
    app_link.send = fake_send;
    refuse = 0;
    app_screen = SCREEN_TRACKS;
    kbd_track = 0;
    lmix_open();
    lmix_tab_draw(v, SLD_ALL, 1);
    n_ops = 0;
}

static void again(const sl_view_t *v, sl_diff_t d)
{
    app_view = *v;
    lmix_tab_draw(v, d, 0);
}

/* The pal of tile i at its label row, and its band cell */
static uint8_t tpal(uint8_t i)
{
    return host_pal[LP_TILE_Y(i >> 2) + LP_LABEL_DY][LP_MTILE_X(i) + 1];
}

static uint8_t band(uint8_t i)
{
    return host_ch[LP_TILE_Y(i >> 2)][LP_MTILE_X(i) + 5];
}

static int label(uint8_t i, const char *s)
{
    return has(LP_TILE_Y(i >> 2) + LP_LABEL_DY, (uint8_t)(LP_MTILE_X(i) + ((LP_MTILE_W - strlen(s)) >> 1)), s);
}

/* 1-4: MUTE 1-4 in the track colours, G2 when the track is muted (SLS_TF_MUTE), back when unmuted; the key letters;
 * the header and the help line */
static void test_mute_tiles_follow_state(void)
{
    static const char K[] = "1234QWERASDFZXCV";
    sl_view_t v = state();
    uint8_t i;
    char k[2] = { 0, 0 };

    show(&v);
    CHECK(app_screen == SCREEN_MIX && steps_from == SCREEN_TRACKS);
    for (i = 0; i < 4; i++)
        CHECK(tpal(i) == PAL_INV_T(i) && band(i) == 0);
    CHECK(label(0, "MUTE 1") && label(3, "MUTE 4") && label(4, "SOLO 1") && label(7, "SOLO 4"));
    for (i = 0; i < 16; i++) {
        k[0] = K[i];
        CHECK(has(LP_TILE_Y(i >> 2) + LP_KEY_DY, LP_MTILE_X(i), k));
    }
    CHECK(has(0, 0, "~~~~~~") && host_pal[0][0] == PAL_WHITE && host_glyph[LPT_TITLE] == 77);   /* MIX, M */
    CHECK(has(LP_SUB_Y, LP_SUB_X, "MUTE  SOLO  FILL  TAP") && has(0, LS_BPM_X, "92 BPM"));
    CHECK(has(LP_HELP_Y, 1, "1-4 MUTE  Q-R SOLO  A FILL  S BAR  V TAP  ARROWS LEVELS  S+G CLOSE"));
    v.trk[2].flags = SLS_TF_MUTE;
    again(&v, SLD_TRK(2));
    CHECK(tpal(2) == PL_MUTED && host_pal[LP_TILE_Y(0)][LP_MTILE_X(2)] == PL_MUTED && label(2, "MUTE 3"));
    CHECK(tpal(1) == PAL_INV_T(1) && tpal(3) == PAL_INV_T(3));
    v.trk[2].flags = 0;
    again(&v, SLD_TRK(2));
    CHECK(tpal(2) == PAL_INV_T(2));
    lmix_leave();
}

/* Q-R: SOLO white when on (the solos of the state), else with the band of the track */
static void test_solo_white(void)
{
    sl_view_t v = state();

    show(&v);
    CHECK(tpal(4) == PL_TILE && band(4) == LPT_BAND && host_pal[LP_TILE_Y(1)][LP_MTILE_X(4) + 5] == PAL_INV_T(0));
    CHECK(band(5) == LPT_BAND && host_pal[LP_TILE_Y(1)][LP_MTILE_X(5) + 5] == PAL_INV_T(1));
    v.solo = 0x01;
    again(&v, SLD_HEAD);
    CHECK(tpal(4) == PAL_INV_WHITE && band(4) == 0 && host_pal[LP_TILE_Y(1)][LP_MTILE_X(4) + 5] == PAL_INV_WHITE);
    CHECK(tpal(5) == PL_TILE && band(5) == LPT_BAND);
    v.solo = 0x0A;
    again(&v, SLD_HEAD);
    CHECK(tpal(4) == PL_TILE && tpal(5) == PAL_INV_WHITE && tpal(6) == PL_TILE && tpal(7) == PAL_INV_WHITE);
    lmix_leave();
}

/* A FILL white while a fill plays; S BAR white while the fill bar plays, a white band while the next bar is armed;
 * D F Z X blank */
static void test_fill_bar_states(void)
{
    sl_view_t v = state();

    show(&v);
    CHECK(label(8, "FILL") && label(9, "BAR") && tpal(8) == PL_TILE && tpal(9) == PL_TILE);
    CHECK(band(8) == 0 && band(9) == 0);
    CHECK(has(LP_TILE_Y(2) + LP_LABEL_DY, LP_MTILE_X(10), "           ") && tpal(10) == PL_TILE);
    v.vals[4] = SLS_MF_ARM;
    again(&v, SLD_VALS);
    CHECK(tpal(9) == PL_TILE && band(9) == LPT_BAND_W && tpal(8) == PL_TILE);
    v.vals[4] = SLS_MF_NOW | SLS_MF_BAR;
    again(&v, SLD_VALS);
    CHECK(tpal(8) == PAL_INV_WHITE && tpal(9) == PAL_INV_WHITE && band(9) == 0);
    v.vals[4] = SLS_MF_NOW;
    again(&v, SLD_VALS);
    CHECK(tpal(8) == PAL_INV_WHITE && tpal(9) == PL_TILE);
    v.vals[4] = 0;
    again(&v, SLD_VALS);
    CHECK(tpal(8) == PL_TILE);
    lmix_leave();
}

/* C TAP>, V the tempo on G2, white on the beat (value 5) */
static void test_bpm_flash(void)
{
    sl_view_t v = state();

    show(&v);
    CHECK(label(14, "TAP>") && tpal(14) == PAL_G4);
    CHECK(label(15, "92") && tpal(15) == PL_BPM);
    v.vals[5] = 1;
    again(&v, SLD_VALS);
    CHECK(tpal(15) == PAL_INV_WHITE && host_pal[LP_TILE_Y(3)][LP_MTILE_X(15)] == PAL_INV_WHITE);
    v.vals[5] = 0;
    v.bpm = 128;
    again(&v, SLD_VALS | SLD_HEAD);
    CHECK(tpal(15) == PL_BPM && label(15, "128") && has(0, LS_BPM_X, "128 BPM"));
    lmix_leave();
}

/* The dials 1-4: the levels 0..100; LEFT / RIGHT send SL_P_LEVEL for the track of the dial (not the selected one)
 * at once, and SL_G_DRLVL for the drum track; nothing left pending for main; a full ring drops the step */
static void test_level_dials(void)
{
    sl_view_t v = state();

    show(&v);
    CHECK(has(LS_DLABEL_Y, LP_DIAL_CX(0), "1") && has(LS_DVALUE_Y, LP_DIAL_CX(0) - 1, "80"));
    CHECK(has(LS_DLABEL_Y, LP_DIAL_CX(3), "4") && has(LS_DVALUE_Y, LP_DIAL_CX(3) - 1, "64"));
    CHECK(has(LS_DVALUE_Y, LP_DIAL_CX(1) - 1, "72") && has(LS_DVALUE_Y, LP_DIAL_CX(2) - 1, "90"));
    CHECK(host_ch[LS_DFRAME_Y0][LP_DIAL_CX(0) - 7] == TL_FRAME_TL);
    kbd_track = 3;                        /* the drum track selected: dial 1 is still track 1 */
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && n_ops == 1 && ops[0] == SLC_PARAM);
    CHECK(args[0][0] == 0 && args[0][1] == SL_P_LEVEL && args[0][2] == SLC_MODE_ADD && args[0][3] == 1);
    CHECK(args[0][4] == 0 && app_vals.pend == 0);
    CHECK(key(ACT_DIAL_NEXT, 0) == 1 && key(ACT_DIAL_CHANGE, -10) == 1 && n_ops == 2 && ops[1] == SLC_PARAM);
    CHECK(args[1][0] == 1 && args[1][1] == SL_P_LEVEL && args[1][3] == 0xF6 && args[1][4] == 0xFF);
    key(ACT_DIAL_NEXT, 0);
    key(ACT_DIAL_CHANGE, 1);
    CHECK(n_ops == 3 && args[2][0] == 2 && args[2][1] == SL_P_LEVEL);
    key(ACT_DIAL_NEXT, 0);
    key(ACT_DIAL_CHANGE, -1);
    CHECK(n_ops == 4 && ops[3] == SLC_GLOBAL && args[3][0] == SL_G_DRLVL && args[3][1] == SLC_MODE_ADD);
    CHECK(args[3][2] == 0xFF && args[3][3] == 0xFF && app_vals.pend == 0);
    CHECK(vals_flush(&app_vals, kbd_track, fake_send) == 0 && n_ops == 4);   /* main: nothing to send */
    refuse = 1;
    key(ACT_DIAL_CHANGE, 1);
    CHECK(app_vals.pend == 0);
    refuse = 0;
    /* the frame on dial 4 at the next draw, the new level when the Pi has it */
    v.vals[3] = 63;
    again(&v, SLD_VALS);
    CHECK(host_ch[LS_DFRAME_Y0][LP_DIAL_CX(3) - 7] == TL_FRAME_TL && host_ch[LS_DFRAME_Y0][LP_DIAL_CX(0) - 7] == 0);
    CHECK(has(LS_DVALUE_Y, LP_DIAL_CX(3) - 1, "63") && host_pal[LS_DVALUE_Y][LP_DIAL_CX(3)] == PAL_WHITE);
    /* a sum PUNCH left pending in the frame of the switch (TRK FLT) goes for the selected track, not the dial */
    app_vals.pend = 3;
    app_vals.pkind = VK_PARAM;
    app_vals.pid = SL_P_TFLT;
    key(ACT_DIAL_PREV, 0);
    key(ACT_DIAL_CHANGE, 1);
    CHECK(n_ops == 6 && ops[4] == SLC_PARAM && args[4][0] == 3 && args[4][1] == SL_P_TFLT && args[4][3] == 3);
    CHECK(ops[5] == SLC_PARAM && args[5][0] == 2 && args[5][1] == SL_P_LEVEL && app_vals.pend == 0);
    kbd_track = 0;
    lmix_leave();
}

/* 1 and 0 nothing; the tempo keys go to main; S+G or BREAK close; another layer key goes to main */
static void test_keys(void)
{
    sl_view_t v = state();

    show(&v);
    kbd_base = 60;
    CHECK(key(ACT_OCT_DN, 0) == 1 && key(ACT_OCT_UP, 0) == 1 && kbd_base == 60 && n_ops == 0);
    kbd_base = 48;
    CHECK(key(ACT_TEMPO, 1) == 0 && n_ops == 0);
    CHECK(key(ACT_LAYER, LET_F) == 0 && app_screen == SCREEN_MIX);
    CHECK(key(ACT_LAYER, LET_G) == 1 && app_screen == SCREEN_TRACKS);
    show(&v);
    CHECK(key(ACT_HOME, 0) == 1 && app_screen == SCREEN_TRACKS);
    lmix_leave();
}

/* No state yet, then a frame with nothing new (writes nothing) */
static void test_no_state(void)
{
    show(0);
    CHECK(label(0, "MUTE 1") && tpal(0) == PAL_INV_T(0) && label(15, "0") && tpal(15) == PL_BPM);
    CHECK(has(LS_DLABEL_Y, LP_DIAL_CX(0), "1") && has(LS_DVALUE_Y, LP_DIAL_CX(0) - 2, "    "));
    host_cells = 0;
    lmix_tab_draw(0, 0, 0);
    CHECK(host_cells == 0);
    lmix_leave();
}

/* The work of a full draw, bounded for the 100 ms of the KS3 (as test_lpunch.c) */
static void test_full_draw_work(void)
{
    sl_view_t v = state();

    v.flags = SLS_F_PLAYING;
    v.trk[0].pos = 9;
    v.trk[2].flags = SLS_TF_MUTE;
    v.solo = 1;
    v.vals[4] = SLS_MF_NOW | SLS_MF_ARM;
    v.vals[5] = 1;
    scr_init();
    memset(&app_vals, 0, sizeof app_vals);
    memset(&lp_work, 0, sizeof lp_work);
    app_screen = SCREEN_TRACKS;
    lmix_open();
    host_calls = host_cells = 0;
    lmix_tab_draw(&v, SLD_ALL, 1);
    CHECK(lp_work.fulls == 1 && lp_work.tiles == 16);
    CHECK(host_calls <= 143);             /* measured 124 and 3,699 (the clear 2,560 of them), + 15 % */
    CHECK(host_cells <= 4250);
    lmix_leave();
}

int main(void)
{
    RUN(test_mute_tiles_follow_state);
    RUN(test_solo_white);
    RUN(test_fill_bar_states);
    RUN(test_bpm_flash);
    RUN(test_level_dials);
    RUN(test_keys);
    RUN(test_no_state);
    RUN(test_full_draw_work);
    T_DONE();
}
