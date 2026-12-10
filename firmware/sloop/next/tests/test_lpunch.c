/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of lpunch.c (the PUNCH layer, spec 10.19 rows 141, 142; mockup m5-performance.html screen 1) through the
 * host screen (scr_host.c): the 16 white and 11 black tiles with their key letters at the cells of layout.h (LP_*),
 * the effect held white, the sub line from the throws, FADE, the dials FILTER DUST DUCK TRK FLT and what they send;
 * its keys (the octave keys ignored, ; and " step FADE, closing); the work of a full draw. Built with savel.c and
 * song.c (the tile helpers of the bank), vals.c, names.c and shared.c. */
#include <stdint.h>
#include <string.h>
#include "t.h"
#include "scr_host.h"
#include "kbd.h"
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

static uint8_t fake_send(uint8_t op, const uint8_t *a5)
{
    if (n_ops < 64) {
        ops[n_ops] = op;
        memcpy(args[n_ops], a5, 5);
        n_ops++;
    }
    return 1;
}

/* Stopped at 92 BPM, track 2 selected, the view SLV_PUNCH applied: FILTER LP100, DUST 100, DUCK 19, TRK FLT OFF,
 * FADE 4, nothing held, no throw */
static sl_view_t state(void)
{
    sl_view_t v;
    uint8_t k;

    memset(&v, 0, sizeof v);
    v.bpm = 92;
    v.sel = 1;
    for (k = 0; k < SL_NTRACKS; k++) {
        v.trk[k].engine = k;
        v.trk[k].slen = 16;
        v.trk[k].pos = -1;
    }
    v.trk[3].engine = SLS_ENGINE_DRUMS;
    v.held_step = 0xFF;
    v.view = SLV_PUNCH;
    v.vals[0] = -64;
    v.vals[1] = 127;
    v.vals[2] = 25;
    v.vals[3] = 0;
    v.vals[4] = 4;
    v.vals[5] = -1;
    v.vals[6] = 0;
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
    return lpunch_tab_key(act(k, a), 0);
}

/* The layer opened from TRACKS and drawn in full from v (0: no state yet) */
static void show(const sl_view_t *v)
{
    scr_init();
    memset(&app_vals, 0, sizeof app_vals);
    if (v)
        app_view = *v;
    app_link.send = fake_send;
    app_screen = SCREEN_TRACKS;
    kbd_track = 1;
    lpunch_open();
    lpunch_tab_draw(v, SLD_ALL, 1);
    n_ops = 0;
}

static void again(const sl_view_t *v, sl_diff_t d)
{
    app_view = *v;
    lpunch_tab_draw(v, d, 0);
}

/* The pal of white tile i at its label row, and of black tile j */
static uint8_t wpal(uint8_t i)
{
    return host_pal[LP_TILE_Y(i >> 2) + LP_LABEL_DY][LP_WTILE_X(i) + 1];
}

static uint8_t bpal(uint8_t j)
{
    return host_pal[LP_TILE_Y(j / 3) + LP_LABEL_DY][LP_BTILE_X(j) + 1];
}

/* The label of a tile centred in w cells from x on row y */
static int label(uint8_t x, uint8_t y, uint8_t w, const char *s)
{
    return has(y, (uint8_t)(x + ((w - strlen(s)) >> 1)), s);
}

/* 16 white tiles in SLOOP order with their band and key letter, 11 black ones with their outline and key letter,
 * nothing for 8 I K M; the rule between the blocks; the header and the help line */
static void test_27_tiles_and_letters(void)
{
    static const char *const WN[16] = {
        "LOOP 4", "LOOP 8", "LOOP16", "LOOP32", "STUTT", "REV", "STOP", "HALF", "LOW", "HIGH", "PHONE", "CRUSH",
        "ALIAS", "GATE", "ECHO", "WOBBLE",
    };
    static const char *const BN[11] = {
        "K LOW", "K MID", "K HIGH", "REWIND", "OCT UP", "FLANGE", "PAN", "FREEZE", "LOOP8T", "MONO", "FADE",
    };
    static const char WK[] = "1234QWERASDFZXCV", BK[] = "567TYUGHJBN";
    sl_view_t v = state();
    uint8_t i, x, y;
    char k[2] = { 0, 0 };

    show(&v);
    CHECK(app_screen == SCREEN_PUNCH && steps_from == SCREEN_TRACKS);
    for (i = 0; i < 16; i++) {
        x = LP_WTILE_X(i);
        y = LP_TILE_Y(i >> 2);
        CHECK(label(x, y + LP_LABEL_DY, LP_WTILE_W, WN[i]));
        k[0] = WK[i];
        CHECK(has(y + LP_KEY_DY, x, k) && host_pal[y + LP_KEY_DY][x] == PAL_HELP);
        CHECK(host_ch[y][x + 4] == LPT_BAND && host_pal[y][x + 4] == PAL_INV_T(i >> 2));   /* the row band */
        CHECK(wpal(i) == PL_TILE);
    }
    for (i = 0; i < 11; i++) {
        x = LP_BTILE_X(i);
        y = LP_TILE_Y(i / 3);
        CHECK(label(x + 1, y + LP_LABEL_DY, LP_BTILE_W - 2, BN[i]));
        k[0] = BK[i];
        CHECK(has(y + LP_KEY_DY, x + 1, k));
        CHECK(host_ch[y][x] == LPT_BTL && host_ch[y][x + LP_BTILE_W - 1] == LPT_BTR);
        CHECK(host_ch[y + LP_LABEL_DY][x] == LPT_BL && host_ch[y + LP_TILE_H - 1][x + 5] == LPT_BB);
        CHECK(bpal(i) == PAL_G3);
    }
    CHECK(has(LP_TILE_Y(3) + LP_LABEL_DY, LP_BTILE_X(2), "           "));   /* M: nothing */
    CHECK(host_ch[LP_TILE_Y(1)][LP_VRULE_X] == LPT_VRULE);
    CHECK(LP_BTILE_X(2) + LP_BTILE_W <= SCR_W && LP_WTILE_X(3) + LP_WTILE_W < LP_VRULE_X);
    CHECK(has(0, 0, "~~~~~~~~~~") && host_pal[0][0] == PAL_T4);   /* PUNCH at 2 x in orange */
    CHECK(host_glyph[LPT_TITLE] == 80);                           /* P */
    CHECK(has(0, LS_BPM_X, "92 BPM") && has(0, LS_BARBEAT_X, "LOOP"));
    CHECK(has(LS_TRACK_Y, LS_TRACK_X, "TRACK") && has(LS_TRACK_Y, LS_TTILE_X + 1, "2"));
    CHECK(host_pal[LS_TRACK_Y][LS_TTILE_X] == PAL_INV_T(1));
    CHECK(has(LP_HELP_Y, 1, "HOLD KEY: PUNCH  TV REV THROW  IV ECHO THROW  ; \" FADE  ARROWS DIAL  S+F CLOSE"));
    CHECK(host_pal[LP_HELP_Y][0] == PAL_HELP);
    CHECK(LPT_END <= 256);
    lpunch_leave();
}

/* The effect held (value 5): its tile white with black text, no band; a black effect the same; none */
static void test_held_effect_white(void)
{
    sl_view_t v = state();
    uint8_t x = LP_WTILE_X(4), y = LP_TILE_Y(1);

    v.vals[5] = 4;                        /* STUTT, on Q */
    show(&v);
    CHECK(wpal(4) == PAL_INV_WHITE && host_pal[y + LP_KEY_DY][x] == PAL_INV_WHITE);
    CHECK(host_ch[y][x + 4] == 0 && host_pal[y][x + 4] == PAL_INV_WHITE);
    CHECK(wpal(5) == PL_TILE && wpal(0) == PL_TILE);
    v.vals[5] = 16 + 5;                   /* FLANGE, on U */
    again(&v, SLD_VALS);
    CHECK(wpal(4) == PL_TILE && host_ch[y][x + 4] == LPT_BAND);
    CHECK(bpal(5) == PAL_INV_WHITE && bpal(4) == PAL_G3);
    CHECK(host_ch[LP_TILE_Y(1)][LP_BTILE_X(5)] == LPT_BTL);   /* the outline stays, on white */
    v.vals[5] = -1;
    again(&v, SLD_VALS);
    CHECK(bpal(5) == PAL_G3);
    /* the view not applied yet (another view): nothing lit */
    v.vals[5] = 4;
    v.view = SLV_TRACKS;
    again(&v, SLD_VALS);
    CHECK(wpal(4) == PL_TILE);
    lpunch_leave();
}

/* The sub line from the throws (value 6): bit 0 REV, bit 1 ECHO */
static void test_sub_line_per_throw(void)
{
    static const char *const SUB[4] = { "HOLD + KEY", "REV THROW", "ECHO THROW", "REV + ECHO THROW" };
    sl_view_t v = state();
    uint8_t t;

    show(&v);
    CHECK(has(LP_SUB_Y, LP_SUB_X, "HOLD + KEY  "));
    for (t = 0; t < 4; t++) {
        v.vals[6] = t;
        again(&v, SLD_VALS);
        CHECK(has(LP_SUB_Y, LP_SUB_X, SUB[t]) && host_pal[LP_SUB_Y][LP_SUB_X] == PAL_G4);
        CHECK(host_row(LP_SUB_Y)[LP_SUB_X + strlen(SUB[t])] == CH_SPACE);
    }
    lpunch_leave();
}

/* FADE n at the top right (value 4) */
static void test_fade_shown(void)
{
    sl_view_t v = state();

    show(&v);
    CHECK(has(0, LP_FADE_X, "FADE") && has(0, LP_FADEV_X, "4  "));
    CHECK(host_pal[0][LP_FADE_X] == PAL_G3 && host_pal[0][LP_FADEV_X] == PAL_WHITE);
    v.vals[4] = 15;
    again(&v, SLD_VALS);
    CHECK(has(0, LP_FADEV_X, "15 "));
    v.vals[4] = 0;
    again(&v, SLD_VALS);
    CHECK(has(0, LP_FADEV_X, "0  "));
    lpunch_leave();
}

/* The dials: labels, values as SLOOP shows them, the frame on the first; LEFT / RIGHT send their ids through vals.h
 * (main flushes once a frame: here by hand), TRK FLT on the selected track */
static void test_dials_send_ids(void)
{
    sl_view_t v = state();

    show(&v);
    CHECK(has(LS_DLABEL_Y, LP_DIAL_CX(0) - 3, "FILTER") && has(LS_DVALUE_Y, LP_DIAL_CX(0) - 2, "LP100"));
    CHECK(has(LS_DLABEL_Y, LP_DIAL_CX(1) - 2, "DUST") && has(LS_DVALUE_Y, LP_DIAL_CX(1) - 1, "100"));
    CHECK(has(LS_DLABEL_Y, LP_DIAL_CX(2) - 2, "DUCK") && has(LS_DVALUE_Y, LP_DIAL_CX(2) - 1, "19"));
    CHECK(has(LS_DLABEL_Y, LP_DIAL_CX(3) - 3, "TRK FLT") && has(LS_DVALUE_Y, LP_DIAL_CX(3) - 1, "OFF"));
    CHECK(host_ch[LS_DFRAME_Y0][LP_DIAL_CX(0) - 7] == TL_FRAME_TL);
    CHECK(host_ch[LS_DFRAME_Y0][LP_DIAL_CX(3) - 7] == 0);
    CHECK(host_pal[LS_DVALUE_Y][LP_DIAL_CX(0)] == PAL_WHITE && host_pal[LS_DVALUE_Y][LP_DIAL_CX(1)] == PAL_G4);
    /* FILTER +1, +1: one SLC_GLOBAL SL_G_FILT +2 */
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && key(ACT_DIAL_CHANGE, 1) == 1 && n_ops == 0);
    CHECK(vals_flush(&app_vals, kbd_track, fake_send) == 1 && n_ops == 1 && ops[0] == SLC_GLOBAL);
    CHECK(args[0][0] == SL_G_FILT && args[0][1] == SLC_MODE_ADD && args[0][2] == 2 && args[0][3] == 0);
    /* DUST, DUCK: SLC_GLOBAL; TRK FLT (UP wraps to it): SLC_PARAM of the selected track */
    CHECK(key(ACT_DIAL_NEXT, 0) == 1 && key(ACT_DIAL_CHANGE, -10) == 1);
    vals_flush(&app_vals, kbd_track, fake_send);
    CHECK(ops[1] == SLC_GLOBAL && args[1][0] == SL_G_DUST && args[1][2] == 0xF6 && args[1][3] == 0xFF);
    key(ACT_DIAL_NEXT, 0);
    key(ACT_DIAL_CHANGE, 1);
    vals_flush(&app_vals, kbd_track, fake_send);
    CHECK(ops[2] == SLC_GLOBAL && args[2][0] == SL_G_DUCK);
    CHECK(key(ACT_DIAL_PREV, 0) == 1 && key(ACT_DIAL_PREV, 0) == 1 && key(ACT_DIAL_PREV, 0) == 1);
    CHECK(app_vals.sel == 3);
    key(ACT_DIAL_CHANGE, -1);
    vals_flush(&app_vals, kbd_track, fake_send);
    CHECK(n_ops == 4 && ops[3] == SLC_PARAM && args[3][0] == 1 && args[3][1] == SL_P_TFLT);
    CHECK(args[3][2] == SLC_MODE_ADD && args[3][3] == 0xFF && args[3][4] == 0xFF);
    /* the frame follows at the next draw; the new value shows when the Pi has it */
    v.vals[3] = 63;
    again(&v, SLD_VALS);
    CHECK(host_ch[LS_DFRAME_Y0][LP_DIAL_CX(3) - 7] == TL_FRAME_TL);
    CHECK(host_ch[LS_DFRAME_Y0][LP_DIAL_CX(0) - 7] == 0);
    CHECK(has(LS_DVALUE_Y, LP_DIAL_CX(3) - 2, "HP100") && host_pal[LS_DVALUE_Y][LP_DIAL_CX(3)] == PAL_WHITE);
    v.vals[0] = -38;                      /* (3800 + 32) / 64 */
    again(&v, SLD_VALS);
    CHECK(has(LS_DVALUE_Y, LP_DIAL_CX(0) - 2, "LP59 "));
    lpunch_leave();
}

/* 1 and 0: nothing (1 is a tile here), the octave stays */
static void test_oct_keys_ignored(void)
{
    sl_view_t v = state();

    show(&v);
    kbd_base = 60;
    CHECK(key(ACT_OCT_DN, 0) == 1 && key(ACT_OCT_UP, 0) == 1);
    CHECK(kbd_base == 60 && n_ops == 0 && app_vals.pend == 0);
    kbd_base = 48;
    lpunch_leave();
}

/* ; and ": FADE by the step, SLC_GLOBAL SL_G_FXFADE ADD (C+: 10), in place of the tempo */
static void test_tempo_keys_step_fade(void)
{
    sl_view_t v = state();

    show(&v);
    CHECK(key(ACT_TEMPO, 1) == 1 && n_ops == 1 && ops[0] == SLC_GLOBAL);
    CHECK(args[0][0] == SL_G_FXFADE && args[0][1] == SLC_MODE_ADD && args[0][2] == 1 && args[0][3] == 0);
    CHECK(key(ACT_TEMPO, -10) == 1 && n_ops == 2 && args[1][2] == 0xF6 && args[1][3] == 0xFF);
    lpunch_leave();
}

/* S+F or BREAK go back where the layers were opened from; another layer key goes to main; the rest main */
static void test_close(void)
{
    sl_view_t v = state();

    show(&v);
    CHECK(key(ACT_LAYER, LET_G) == 0 && app_screen == SCREEN_PUNCH);
    CHECK(key(ACT_LAYER, LET_F) == 1 && app_screen == SCREEN_TRACKS);
    show(&v);
    CHECK(key(ACT_HOME, 0) == 1 && app_screen == SCREEN_TRACKS);
    CHECK(key(ACT_PLAY, 0) == 0);
    lpunch_leave();
}

/* No state yet: the tiles unlit, the values blank, the help line; a message for 1.5 s, then the keys again */
static void test_no_state_and_message(void)
{
    uint8_t i;

    show(0);
    CHECK(label(LP_WTILE_X(0), LP_TILE_Y(0) + LP_LABEL_DY, LP_WTILE_W, "LOOP 4") && wpal(4) == PL_TILE);
    CHECK(has(LP_SUB_Y, LP_SUB_X, "HOLD + KEY") && has(0, LP_FADEV_X, "   "));
    CHECK(has(LS_DLABEL_Y, LP_DIAL_CX(0) - 3, "FILTER") && has(LS_DVALUE_Y, LP_DIAL_CX(0) - 3, "     "));
    CHECK(has(LP_HELP_Y, 1, "HOLD KEY: PUNCH"));
    lpunch_help("NOT YET");
    CHECK(has(LP_HELP_Y, 1, "NOT YET  ") && host_pal[LP_HELP_Y][1] == PAL_MSG);
    for (i = 0; i < LP_HELP_FRAMES - 1; i++)
        lpunch_tab_draw(0, 0, 0);
    CHECK(has(LP_HELP_Y, 1, "NOT YET"));
    lpunch_tab_draw(0, 0, 0);
    CHECK(has(LP_HELP_Y, 1, "HOLD KEY: PUNCH") && host_pal[LP_HELP_Y][1] == PAL_HELP);
    lpunch_leave();
    CHECK(host_styles == scr_styles_m2);
}

/* A frame with nothing new writes nothing; the playhead writes bar.beat only; a held effect its two tiles */
static void test_small_changes(void)
{
    sl_view_t v = state();

    show(&v);
    host_cells = 0;
    again(&v, 0);
    CHECK(host_cells == 0);
    v.flags = SLS_F_PLAYING;
    v.trk[1].pos = 21;
    again(&v, SLD_HEAD | SLD_POS);
    CHECK(has(0, LS_BARBEAT_X, "2.2") && host_ch[0][LS_PLAY_X] == LPT_PLAY);
    host_cells = 0;
    v.trk[1].pos = 22;
    again(&v, SLD_POS);
    CHECK(host_cells == 0);               /* the same beat */
    v.vals[5] = 0;
    memset(&lp_work, 0, sizeof lp_work);
    again(&v, SLD_VALS);
    CHECK(lp_work.tiles == 27 && host_cells <= 4 * LP_WTILE_W);
    lpunch_leave();
}

/* The work of a full draw, bounded for the 100 ms of the KS3 (O1). ERASE measured 146 calls and 3,587 cells
 * (test_erase.c test_full_draw_work), STEPS 1.47 M T-states for its full draw, 55 to 74 ms (next-memory.md); PUNCH
 * is some 17 % more calls and 14 % more cells than ERASE, so well under 100 ms. The bounds are 15 % over now. */
static void test_full_draw_work(void)
{
    sl_view_t v = state();

    v.flags = SLS_F_PLAYING;
    v.trk[1].pos = 9;
    v.vals[5] = 20;
    v.vals[6] = 3;
    scr_init();
    memset(&app_vals, 0, sizeof app_vals);
    memset(&lp_work, 0, sizeof lp_work);
    app_screen = SCREEN_TRACKS;
    lpunch_open();
    host_calls = host_cells = 0;
    lpunch_tab_draw(&v, SLD_ALL, 1);
    CHECK(lp_work.fulls == 1 && lp_work.tiles == 27);
    CHECK(host_calls <= 197);             /* measured 171 and 4,090 (the clear 2,560 of them), + 15 % */
    CHECK(host_cells <= 4700);
    lpunch_leave();
}

int main(void)
{
    RUN(test_27_tiles_and_letters);
    RUN(test_held_effect_white);
    RUN(test_sub_line_per_throw);
    RUN(test_fade_shown);
    RUN(test_dials_send_ids);
    RUN(test_oct_keys_ignored);
    RUN(test_tempo_keys_step_fade);
    RUN(test_close);
    RUN(test_no_state_and_message);
    RUN(test_small_changes);
    RUN(test_full_draw_work);
    T_DONE();
}
