/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of rec.c through the host screen (scr_host.c): what the REC screens (REC READY, COUNT-IN, FREE TAKE)
 * put where (layout.h LR_*), in which tile and text style; that the screen follows the state; and the keys of
 * the REC screens. Built with tracks.c (the header helpers, same bank), vals.c, names.c and shared.c. */
#include <stdint.h>
#include <string.h>
#include "t.h"
#include "scr_host.h"
#include "../rec.h"
#include "../tracks.h"
#include "../cards.h"
#include "../layout.h"
#include "../shared.h"
#include "../screens.h"
#include "../../proto/sloop_cmd.h"

/* What kbd.asm owns on the Next */
uint8_t kbd_track, kbd_base = 48;
uint8_t app_screen;               /* cards.c owns it in the app */
/* What main.c owns on the Next (screens.h): the values REC frames; the state, the dials and the link the
 * adapters of tracks.c and rec.c read */
sl_view_t app_view;
vals_t app_vals;
dials_t app_dials;
al_t app_link;

/* What files.c owns (resident): the song name and the corner TRACKS draws */
char files_title[41];
char files_cnr[6];

static uint8_t ops[32], args[32][5];
static int n_ops;

static uint8_t fake_send(uint8_t op, const uint8_t *a5)
{
    if (n_ops < 32) {
        ops[n_ops] = op;
        memcpy(args[n_ops], a5, 5);
        n_ops++;
    }
    return 1;
}

/* Armed on track trk, a project with notes (not empty), TEMPO, START NOTE, QUANT ON, the REC view applied */
static sl_view_t armed(uint8_t trk)
{
    sl_view_t v;
    uint8_t k;

    memset(&v, 0, sizeof v);
    v.bpm = 124;
    for (k = 0; k < SL_NTRACKS; k++) {
        v.trk[k].engine = k;
        v.trk[k].level = 104;
        v.trk[k].slen = 16;
        v.trk[k].pos = -1;
    }
    v.trk[3].engine = SLS_ENGINE_DRUMS;
    v.trk[0].occ[0] = 0x11;
    v.sel = trk;
    v.rec = SLS_R_ARMED;
    v.rec_trk = trk;
    v.rec_mode = 1;
    v.rec_quant = 1;
    v.view = SLV_REC;
    return v;
}

static void show(const sl_view_t *v)
{
    scr_init();
    memset(&app_vals, 0, sizeof app_vals);
    rec_draw(v, SLD_ALL, 1);
}

static int has(uint8_t y, uint8_t x, const char *s)
{
    return strncmp(host_row(y) + x, s, strlen(s)) == 0;
}

static int blank(uint8_t y, uint8_t x, uint8_t w)
{
    for (; w; w--, x++)
        if (host_ch[y][x] != 0)
            return 0;
    return 1;
}

/* The definition of cell (cx, cy) of ch drawn at 2 x (sh 1) or 4 x (sh 2): each glyph pixel 2 or 4 pixels across
 * and down, ink in colour index 1; 1 if any pixel is ink */
static int quad(uint8_t *d, uint8_t ch, uint8_t cx, uint8_t cy, uint8_t sh)
{
    const uint8_t *g = scr_font8(ch);
    uint8_t px, py, gx, gy, on, any = 0;

    memset(d, 0, 32);
    for (py = 0; py < 8; py++)
        for (px = 0; px < 8; px++) {
            gx = (uint8_t)((cx * 8 + px) >> sh);
            gy = (uint8_t)((cy * 8 + py) >> sh);
            on = (g[gy] >> (7 - gx)) & 1;
            if (on) {
                d[py * 4 + px / 2] |= (uint8_t)((px & 1) ? 0x01 : 0x10);
                any = 1;
            }
        }
    return any;
}

/* s drawn large (sh 1: 2 x, sh 2: 4 x) from (x, y) in text style pal: each cell a pool tile of the right pixels,
 * or a space where the character has none */
static int big_is(uint8_t x, uint8_t y, const char *s, uint8_t sh, uint8_t pal)
{
    uint8_t d[32], n = (uint8_t)(1 << sh), cx, cy, t;

    for (; *s; s++, x += n)
        for (cy = 0; cy < n; cy++)
            for (cx = 0; cx < n; cx++) {
                t = host_ch[y + cy][x + cx];
                if (!quad(d, (uint8_t)*s, cx, cy, sh)) {
                    if (t != 0)
                        return 0;
                } else if (t < TRK_POOL0 || host_pal[y + cy][x + cx] != pal || memcmp(host_tdef[t], d, 32)) {
                    return 0;
                }
            }
    return 1;
}

static void test_ready_title_red(void)
{
    sl_view_t v = armed(1);

    show(&v);
    CHECK(big_is(LR_TITLE_END - 18, 0, "REC READY", 1, PAL_RED));
    CHECK(big_is(LR_LINE_X, LR_LINE_Y(0), "PLAY A NOTE", 1, PAL_WHITE));          /* START NOTE */
    CHECK(big_is(LR_LINE_X, LR_LINE_Y(1), "IT STARTS THE LOOP", 1, PAL_G4));
    CHECK(big_is(LR_LINE_X, LR_LINE_Y(2), "SPACE: GO  ENTER: CANCEL", 1, PAL_G3));
    CHECK(has(LY_BPM_UNIT_Y, LY_BPM_UNIT_X, "BPM"));                               /* the header of TRACKS */
    CHECK(big_is(LY_BPM_X, LY_BPM_Y, "124", 1, PAL_G4));
    CHECK(has(LY_BARBEAT_Y, LY_BARBEAT_X, "LOOP"));
    CHECK(!has(LY_TITLE_Y, LY_TITLE_X, "TRACKS"));
    CHECK(!rec_pool_out);
    /* START COUNT, then an empty project with MODE FREE: SLOOP other lines, with the keys of the Next */
    v.rec_start = 1;
    rec_draw(&v, SLD_REC, 0);
    CHECK(big_is(LR_LINE_X, LR_LINE_Y(0), "PRESS SPACE", 1, PAL_WHITE));
    CHECK(big_is(LR_LINE_X, LR_LINE_Y(1), "4 CLICKS, THEN REC", 1, PAL_G4));
    CHECK(big_is(LR_LINE_X, LR_LINE_Y(2), "ENTER: CANCEL", 1, PAL_G3));
    CHECK(blank(LR_LINE_Y(2), LR_LINE_X + 26, 20));                              /* the longer line went */
    v.rec |= SLS_R_EMPTY;
    v.rec_mode = 0;
    rec_draw(&v, SLD_REC, 0);
    CHECK(big_is(LR_LINE_X, LR_LINE_Y(0), "PLAY FREELY", 1, PAL_WHITE));
    CHECK(big_is(LR_LINE_X, LR_LINE_Y(1), "THEN ENTER ON THE 1", 1, PAL_G4));
    CHECK(big_is(LR_LINE_X, LR_LINE_Y(2), "THE TEMPO FOLLOWS YOU", 1, PAL_G3));
}

static void test_mode_blank_unless_empty(void)
{
    sl_view_t v = armed(0);

    show(&v);                                        /* not empty: LENGTH, START, QUANT */
    CHECK(blank(LY_DLABEL_Y, LY_DIAL_CX(0) - 7, 14) && blank(LY_DVALUE_Y, LY_DIAL_CX(0) - 7, 14));
    CHECK(has(LY_DLABEL_Y, LY_DIAL_CX(1) - 3, "LENGTH") && has(LY_DVALUE_Y, LY_DIAL_CX(1) - 2, "1 BAR"));
    CHECK(has(LY_DLABEL_Y, LY_DIAL_CX(2) - 2, "START") && has(LY_DVALUE_Y, LY_DIAL_CX(2) - 2, "NOTE"));
    CHECK(has(LY_DLABEL_Y, LY_DIAL_CX(3) - 2, "QUANT") && has(LY_DVALUE_Y, LY_DIAL_CX(3) - 1, "ON"));
    CHECK(host_pal[LY_DLABEL_Y][LY_DIAL_CX(1)] == PAL_G3);
    CHECK(host_pal[LY_DVALUE_Y][LY_DIAL_CX(1)] == PAL_WHITE);                     /* framed: the first that shows */
    CHECK(host_pal[LY_DVALUE_Y][LY_DIAL_CX(2)] == PAL_G4);
    CHECK(host_ch[LY_DRULE_Y][LY_FRAME_X0(1)] == TL_FRAME_RTL);
    v.rec |= SLS_R_EMPTY;                            /* empty, TEMPO: all four */
    v.trk[0].slen = 40;
    rec_draw(&v, SLD_REC | SLD_TRK(0), 0);
    CHECK(has(LY_DLABEL_Y, LY_DIAL_CX(0) - 2, "MODE") && has(LY_DVALUE_Y, LY_DIAL_CX(0) - 2, "TEMPO"));
    CHECK(has(LY_DVALUE_Y, LY_DIAL_CX(1) - 2, "40 ST"));
    CHECK(host_ch[LY_DRULE_Y][LY_FRAME_X0(0)] == TL_FRAME_RTL);                   /* the frame on MODE now */
    CHECK(host_ch[LY_DRULE_Y][LY_FRAME_X0(1)] == TL_RULE);
    v.rec_mode = 0;                                  /* empty, FREE: MODE and QUANT */
    rec_draw(&v, SLD_REC, 0);
    CHECK(has(LY_DVALUE_Y, LY_DIAL_CX(0) - 2, "FREE"));
    CHECK(blank(LY_DLABEL_Y, LY_DIAL_CX(1) - 7, 14) && blank(LY_DLABEL_Y, LY_DIAL_CX(2) - 7, 14));
    CHECK(has(LY_DLABEL_Y, LY_DIAL_CX(3) - 2, "QUANT"));
}

/* The cell (x, y) is a white segment cell */
static int seg(uint8_t x, uint8_t y)
{
    return host_ch[y][x] == TL_SOLID + ART_WHITE;
}

static void test_countin_digit(void)
{
    sl_view_t v = armed(0);
    uint8_t x = LR_CI_DIG_X, y = LR_DIG_Y, r = LR_CI_DIG_X + LR_CI_DIG_W - 1;

    v.rec = SLS_R_COUNT;
    v.rec_beat = 3;
    show(&v);
    CHECK(big_is(LR_TITLE_END - 16, 0, "COUNT-IN", 1, PAL_RED));
    CHECK(big_is(LR_CI_TEXT_X, LR_CI_TEXT_Y(0), "COUNT-IN", 1, PAL_G4));
    CHECK(big_is(LR_CI_TEXT_X, LR_CI_TEXT_Y(1), "ENTER: CANCEL", 1, PAL_G3));
    /* 3: a, b, c, d, g */
    CHECK(seg(x + 3, y) && seg(x + 3, y + 4) && seg(x + 3, y + 8));
    CHECK(seg(r, y + 2) && seg(r, y + 6));
    CHECK(!seg(x, y + 2) && !seg(x, y + 6));
    v.rec_beat = 2;                                  /* 2: a, b, d, e, g */
    rec_draw(&v, SLD_REC, 0);
    CHECK(seg(x, y + 6) && !seg(r, y + 6) && seg(r, y + 2) && !seg(x, y + 2));
    v.rec_beat = 1;                                  /* 1: b, c */
    rec_draw(&v, SLD_REC, 0);
    CHECK(!seg(x + 3, y) && !seg(x + 3, y + 4) && seg(r, y + 2) && seg(r, y + 6));
    /* the first beat light red as the count starts */
    v.rec_beat = 4;
    rec_draw(&v, SLD_REC, 0);
    CHECK(host_ch[LY_BEAT_Y][LY_BEAT_X] == TL_LIGHT_RED);
    CHECK(!rec_pool_out);
}

static void test_freetake_text(void)
{
    sl_view_t v = armed(2);

    v.rec = SLS_R_FREE | SLS_R_EMPTY;
    v.ft_secs = 12;
    v.ft_bars = 2;
    v.ft_bpm = 150;
    show(&v);
    CHECK(big_is(LR_TITLE_END - 18, 0, "FREE TAKE", 1, PAL_RED));
    CHECK(big_is(LR_FT_PRESS_X, LR_FT_PRESS_Y, "PRESS ENTER ON THE 1", 1, PAL_RED));
    CHECK(big_is(LR_FT_BARS_X, LR_FT_BARS_Y, "2", 2, PAL_T(2)));                 /* in the track colour */
    CHECK(big_is(LR_FT_BUNIT_X, LR_FT_BUNIT_Y, "BARS", 1, PAL_G4));
    CHECK(big_is(LR_FT_BARS_X, LR_FT_BPM_Y, "150", 1, PAL_WHITE));
    CHECK(has(LR_FT_BPM_Y + 1, LR_FT_BARS_X + 7, "BPM"));
    CHECK(big_is(LR_FT_CLOSE_X, LR_FT_FOOT_Y, "ENTER: CLOSE", 1, PAL_G3));
    CHECK(big_is(LR_FT_DROP_X, LR_FT_FOOT_Y, "SPACE: DROP", 1, PAL_G3));
    CHECK(has(LR_FT_S_Y, LR_FT_S_X, "S"));
    /* the seconds: 1 (b, c) then 2 (a on) */
    CHECK(!seg(LR_FT_DIG_X(0) + 3, LR_DIG_Y) && seg(LR_FT_DIG_X(0) + LR_FT_DIG_W - 1, LR_DIG_Y + 2));
    CHECK(seg(LR_FT_DIG_X(1) + 3, LR_DIG_Y));
    CHECK(blank(LY_DLABEL_Y, 0, 80));                /* no dials */
    /* under 10 s: no tens; one bar; none yet: a dash */
    v.ft_secs = 7;
    v.ft_bars = 1;
    v.ft_bpm = 95;
    rec_draw(&v, SLD_REC, 0);
    CHECK(blank(LR_DIG_Y, LR_FT_DIG_X(0), LR_FT_DIG_W));
    CHECK(big_is(LR_FT_BUNIT_X, LR_FT_BUNIT_Y, "BAR ", 1, PAL_G4));
    CHECK(big_is(LR_FT_BARS_X, LR_FT_BPM_Y, "95", 1, PAL_WHITE) && blank(LR_FT_BPM_Y, LR_FT_BARS_X + 4, 2));
    CHECK(has(LR_FT_BPM_Y + 1, LR_FT_BARS_X + 5, "BPM "));
    v.ft_bars = 0;
    rec_draw(&v, SLD_REC, 0);
    CHECK(big_is(LR_FT_BARS_X, LR_FT_BARS_Y, "-", 2, PAL_G3));
    CHECK(blank(LR_FT_BUNIT_Y, LR_FT_BUNIT_X, 8) && blank(LR_FT_BPM_Y, LR_FT_BARS_X, 12));
    CHECK(!rec_pool_out);
}

static void test_screen_follows_state(void)
{
    app_screen = SCREEN_CARDS;
    CHECK(rec_follow(0) == 0 && app_screen == SCREEN_CARDS);
    CHECK(rec_follow(SLS_R_REC | SLS_R_EMPTY) == 0 && app_screen == SCREEN_CARDS);   /* recording: no screen */
    CHECK(rec_follow(SLS_R_ARMED) == 1 && app_screen == SCREEN_REC);
    CHECK(rec_follow(SLS_R_ARMED) == 0 && app_screen == SCREEN_REC);
    CHECK(rec_follow(SLS_R_COUNT) == 0 && app_screen == SCREEN_REC);                  /* armed, then counting */
    CHECK(rec_follow(SLS_R_REC) == 1 && app_screen == SCREEN_CARDS);                  /* back where it came from */
    app_screen = SCREEN_TRACKS;
    CHECK(rec_follow(SLS_R_FREE | SLS_R_EMPTY) == 1 && app_screen == SCREEN_REC);
    CHECK(rec_follow(SLS_R_EMPTY) == 1 && app_screen == SCREEN_TRACKS);
    CHECK(rec_mode(SLS_R_ARMED) == REC_READY && rec_mode(SLS_R_COUNT) == REC_COUNT);
    CHECK(rec_mode(SLS_R_FREE | SLS_R_ARMED) == REC_FREE && rec_mode(SLS_R_REC) == REC_NONE);
}

static act_t act(act_kind_t k, int8_t arg)
{
    act_t a;

    a.k = k;
    a.arg = arg;
    return a;
}

static void test_freetake_keys(void)
{
    sl_view_t v = armed(0);

    v.rec = SLS_R_FREE | SLS_R_EMPTY;
    show(&v);
    n_ops = 0;
    CHECK(rec_key(act(ACT_REC, 0), &v, &app_vals, 0, fake_send) == 1);
    CHECK(n_ops == 1 && ops[0] == SLC_REC && args[0][0] == SLR_CLOSE);
    CHECK(rec_key(act(ACT_PLAY, 0), &v, &app_vals, 0, fake_send) == 1);
    CHECK(n_ops == 2 && ops[1] == SLC_REC && args[1][0] == SLR_DROP);
    CHECK(rec_key(act(ACT_DIAL_CHANGE, 1), &v, &app_vals, 0, fake_send) == 1);   /* no dials on FREE TAKE */
    CHECK(app_vals.pend == 0);
    /* REC READY: ENTER toggles (REC OFF), SPACE is main transport toggle */
    v = armed(0);
    show(&v);
    n_ops = 0;
    CHECK(rec_key(act(ACT_REC, 0), &v, &app_vals, 0, fake_send) == 1);
    CHECK(n_ops == 1 && ops[0] == SLC_REC && args[0][0] == SLR_TOGGLE);
    CHECK(rec_key(act(ACT_PLAY, 0), &v, &app_vals, 0, fake_send) == 0);
    CHECK(rec_key(act(ACT_TRACK, 2), &v, &app_vals, 0, fake_send) == 0);          /* S+3: main sends SLC_SELECT */
    CHECK(rec_key(act(ACT_PAGES, LET_G), &v, &app_vals, 0, fake_send) == 1);      /* REC stays while armed */
    CHECK(n_ops == 1);
}

static void test_dial_keys(void)
{
    sl_view_t v = armed(0);

    show(&v);                                        /* LENGTH, START, QUANT; the frame on LENGTH */
    n_ops = 0;
    CHECK(rec_key(act(ACT_DIAL_NEXT, 0), &v, &app_vals, 0, fake_send) == 1);
    CHECK(rec_key(act(ACT_DIAL_CHANGE, 1), &v, &app_vals, 0, fake_send) == 1);
    CHECK(vals_flush(&app_vals, 0, fake_send) == 1);
    CHECK(n_ops == 1 && ops[0] == SLC_EDIT && args[0][0] == SLE_REC_START && args[0][1] == SLC_MODE_ADD &&
          args[0][2] == 1);
    rec_draw(&v, 0, 0);                         /* the frame follows */
    CHECK(host_ch[LY_DRULE_Y][LY_FRAME_X0(2)] == TL_FRAME_RTL);
    CHECK(host_ch[LY_DRULE_Y][LY_FRAME_X0(1)] == TL_RULE);
    CHECK(host_pal[LY_DVALUE_Y][LY_DIAL_CX(2)] == PAL_WHITE && host_pal[LY_DVALUE_Y][LY_DIAL_CX(1)] == PAL_G4);
    CHECK(rec_key(act(ACT_DIAL_PREV, 0), &v, &app_vals, 0, fake_send) == 1);
    CHECK(rec_key(act(ACT_DIAL_PREV, 0), &v, &app_vals, 0, fake_send) == 1);
    CHECK(app_vals.sel == 2);                              /* wraps to QUANT */
    /* the count-in: no frame, the keys do nothing */
    v.rec = SLS_R_COUNT;
    v.rec_beat = 4;
    rec_draw(&v, SLD_REC, 0);
    CHECK(host_ch[LY_DRULE_Y][LY_FRAME_X0(3)] == TL_RULE);
    CHECK(rec_key(act(ACT_DIAL_CHANGE, 1), &v, &app_vals, 0, fake_send) == 1 && app_vals.pend == 0);
}

/* A tile of the red frame: one of 102..108 (the quarter rings of scr.h, which no screen of the app draws; out of
 * the pool since task 13G), with row r all ink */
static int frame_tile(uint8_t t, uint8_t r)
{
    static const uint8_t ink[4] = { 0x11, 0x11, 0x11, 0x11 };

    return t >= TL_RING_0 && t < TL_RING_0 + 7 && memcmp(host_tdef[t] + 4 * r, ink, 4) == 0;
}

static void test_armed_track_frame(void)
{
    sl_view_t v = armed(2);
    uint8_t y = LR_TRK_Y(2);

    show(&v);
    CHECK(host_pal[y - 1][40] == PAL_RED && frame_tile(host_ch[y - 1][40], 6));
    CHECK(host_pal[y + 1][40] == PAL_RED && frame_tile(host_ch[y + 1][40], 1));
    CHECK(host_ch[y - 1][40] != host_ch[y + 1][40]);                         /* the top and the bottom edge */
    CHECK(host_pal[y][0] == PAL_RED && host_pal[y][LR_FRAME_X1] == PAL_RED);
    CHECK(host_ch[y][0] == host_ch[y][LR_FRAME_X1]);
    CHECK(blank(LR_TRK_Y(0) - 1, 0, 80) && host_ch[LR_TRK_Y(1)][0] == 0);
    /* the armed track in full colour, the others dim */
    CHECK(host_ch[y][LR_BOX_X] == TL_SOLID + ART_FULL && host_pal[y][LR_BOX_X] == PAL_T(2));
    CHECK(host_ch[LR_TRK_Y(1)][LR_BOX_X] == TL_SOLID + ART_DIM);
    CHECK(host_pal[y][LR_NAME_X] == PAL_WHITE && host_pal[LR_TRK_Y(0)][LR_NAME_X] == PAL_G3);
    /* steps: 0 and 4 on track 0 (dim: the two-thirds shade), 16 steps then blank */
    CHECK(host_ch[LR_TRK_Y(0)][LR_STEP_X(0)] == TL_STEP_MID && host_ch[LR_TRK_Y(0)][LR_STEP_X(1)] == TL_STEP_OFF);
    CHECK(host_ch[LR_TRK_Y(0)][LR_STEP_X(4)] == TL_STEP_MID && host_ch[LR_TRK_Y(0)][LR_STEP_X(16)] == 0);
    /* S+1 moves the arm (SLOOP rec_follow): the frame goes with it */
    v.sel = v.rec_trk = 0;
    v.trk[0].occ[0] = 0x01;
    rec_draw(&v, SLD_REC | SLD_HEAD | SLD_STEPS(0), 0);
    CHECK(blank(y - 1, 0, 80) && blank(y + 1, 0, 80) && host_ch[y][0] == 0);
    CHECK(host_pal[LR_TRK_Y(0) - 1][40] == PAL_RED);
    CHECK(host_ch[LR_TRK_Y(0)][LR_STEP_X(0)] == TL_STEP_ON && host_ch[LR_TRK_Y(0)][LR_STEP_X(4)] == TL_STEP_OFF);
    CHECK(host_ch[y][LR_BOX_X] == TL_SOLID + ART_DIM);
}

/* The donut blinks: its tiles go from red (ART_RED) to the dim orange (ART_DIM of PAL_T4) and back */
static void test_donut_blinks(void)
{
    sl_view_t v = armed(0);
    uint8_t t, i, red = 0, dim = 0;
    int f;

    show(&v);
    t = host_ch[LR_DONUT_Y / 8][LR_DONUT_X / 8 - 2];
    CHECK(t >= TRK_POOL0 && host_pal[LR_DONUT_Y / 8][LR_DONUT_X / 8 - 2] == PAL_T4);
    for (i = 0; i < 32; i++)
        red |= host_tdef[t][i] == (ART_RED << 4 | ART_RED);
    CHECK(red);
    for (f = 0; f < 13; f++)
        rec_draw(&v, 0, 0);
    for (i = 0; i < 32; i++)
        dim |= host_tdef[t][i] == (ART_DIM << 4 | ART_DIM);
    CHECK(dim);
}

/* The five looks: REC READY with START NOTE, START COUNT and an empty project in MODE FREE, COUNT-IN, FREE TAKE */
static sl_view_t look(int l)
{
    sl_view_t v = armed(1);

    if (l == 1)
        v.rec_start = 1;
    if (l == 2) {
        v.rec |= SLS_R_EMPTY;
        v.rec_mode = 0;
    }
    if (l == 3) {
        v.rec = SLS_R_COUNT;
        v.rec_beat = 3;
    }
    if (l == 4) {
        v.rec = SLS_R_FREE | SLS_R_EMPTY;
        v.ft_secs = 38;
        v.ft_bars = 4;
        v.ft_bpm = 179;
    }
    return v;
}

/* The numbers of FREE TAKE drawn and checked: the BPM of the header, and with bars the bars at 4 x, BAR or BARS,
 * and the tempo of the take; 1 if one is not exact or the pool ran out */
static int ft_bad(sl_view_t *v)
{
    char b[7];

    rec_draw(v, SLD_HEAD | SLD_REC, 0);
    if (rec_pool_out || !big_is(LY_BPM_X, LY_BPM_Y, sh_int(b, v->bpm), 1, PAL_G4))
        return 1;
    if (!v->ft_bars)                                         /* no bars: the dash, no tempo */
        return !big_is(LR_FT_BARS_X, LR_FT_BARS_Y, "-", 2, PAL_G3);
    return !big_is(LR_FT_BARS_X, LR_FT_BPM_Y, sh_int(b, v->ft_bpm), 1, PAL_WHITE) ||
           !big_is(LR_FT_BARS_X, LR_FT_BARS_Y, sh_int(b, v->ft_bars), 2, PAL_T(1)) ||
           !big_is(LR_FT_BUNIT_X, LR_FT_BUNIT_Y, v->ft_bars == 1 ? "BAR" : "BARS", 1, PAL_G4);
}

/* Every look fits the pool, and a number that changes never draws in full: the BPM of the header through every
 * value on each look (the reviewer found 6 full draws in 33 tempo steps on REC READY), and on FREE TAKE the bars
 * and tempo of the take with it. The end of the pool is emptied and the numbers drawn again instead (renews); the
 * pool never runs out, and every number shows exact. On FREE TAKE also every BPM of the header beside the takes
 * that need the most tiles in unscii-8 (25 with the bars 8 and the header 709, 679, 609, ...: task 13G fix round 1,
 * where the frame left the pool) and beside BAR. */
static void test_pool_fits(void)
{
    static const int16_t TAKE[6] = { 204, 245, 246, 247, 249, 567 };
    static const uint8_t BARS[3] = { 1, 8, 9 };
    sl_view_t v;
    char b[7];
    int l, n, i, j, bad, title;

    for (l = 0; l < 5; l++) {
        v = look(l);
        show(&v);
        CHECK(!rec_pool_out);
        memset(&rec_work, 0, sizeof rec_work);
        for (n = 0, bad = 0; n < 1000; n++) {
            v.bpm = (int16_t)((n * 7) % 1000);               /* every value, in steps that change each digit */
            if (l == 4) {
                v.ft_bpm = (int16_t)((n * 13) % 1000);
                v.ft_bars = (uint8_t)((n * 3) % 10);         /* 10 and up runs into BARS (layout.h) */
                bad += ft_bad(&v);
                continue;
            }
            rec_draw(&v, SLD_HEAD | SLD_REC, 0);
            bad += rec_pool_out || !big_is(LY_BPM_X, LY_BPM_Y, sh_int(b, v.bpm), 1, PAL_G4);
        }
        if (l == 4)
            for (i = 0; i < 6; i++)
                for (j = 0; j < 3; j++)
                    for (n = 0; n < 1000; n++) {
                        v.bpm = (int16_t)n;
                        v.ft_bpm = TAKE[i];
                        v.ft_bars = BARS[j];
                        bad += ft_bad(&v);
                    }
        CHECK(bad == 0);
        CHECK(rec_work.fulls == 0);
        CHECK(l > 1 || rec_work.renews > 0);                 /* REC READY: the end of the pool did run out */
        title = l == 3 ? big_is(LR_TITLE_END - 16, 0, "COUNT-IN", 1, PAL_RED)
                       : big_is(LR_TITLE_END - 18, 0, l == 4 ? "FREE TAKE" : "REC READY", 1, PAL_RED);
        CHECK(title);                                        /* what stays was not touched */
    }
    v = look(4);                                             /* no take yet: the dash, at 4 x */
    v.ft_bars = 0;
    rec_draw(&v, SLD_REC, 0);
    CHECK(big_is(LR_FT_BARS_X, LR_FT_BARS_Y, "-", 2, PAL_G3) && !rec_pool_out);
}

/* The work of a full draw, bounded for the 100 ms of the KS3 (O1: a REC full draw of 521 ms stopped the heartbeat
 * for longer than MB_HB_TIMEOUT_US, and nextboxd detached). z88dk-ticks times the full draws of the zsdcc build
 * (-SO3, z80n) at 1.5 to 1.6 M T-states (FREE TAKE the most), against 2.42 M for the TRACKS full draw that took
 * 91 ms at O1 (26.6 T-states a microsecond) and 10.4 to 11.8 M for the REC frame of 521 ms (20 to 22.6): 60 to
 * 80 ms (the KS3 gave 59 to 60 ms at the second O1). Each bound is some 15 % over the most any look takes now, so
 * a draw within them stays under 92 ms by the slowest rate. The draw of 521 ms looked up every text and disc cell by its pixels (some 300 a draw, each a
 * checksum and a scan of the pool) and wrote a cell a call (some 600 calls). */
static void test_full_draw_work(void)
{
    sl_view_t v;
    int l;

    for (l = 0; l < 5; l++) {
        v = look(l);
        scr_init();
        memset(&app_vals, 0, sizeof app_vals);
        memset(&rec_work, 0, sizeof rec_work);
        host_calls = host_cells = 0;
        rec_draw(&v, SLD_ALL, 1);
        CHECK(rec_work.fulls == 1 && !rec_pool_out);
        CHECK(rec_work.text <= 300);                         /* text cells looked up by their font bits */
        CHECK(rec_work.glyphs <= 62);                        /* of those, drawn into a new tile */
        CHECK(rec_work.probes <= 188);                       /* hash steps: 163 most in the OR font */
        CHECK(rec_work.keeps <= 34 && rec_work.cmps <= 14);  /* disc cells looked up by their pixels */
        CHECK(host_calls <= 140);                            /* calls of scr.h */
        CHECK(host_cells <= 4900);                           /* cells written, a clear screen of 2,560 among them */
    }
}

/* What each cell shows: its text style and its tile, or for a tile of the screen its pixels (and glyph) */
typedef uint8_t snap_t[SCR_H][SCR_W][35];

static void snap(snap_t sn)
{
    uint8_t x, y, t;

    memset(sn, 0, sizeof(snap_t));
    for (y = 0; y < SCR_H; y++)
        for (x = 0; x < SCR_W; x++) {
            t = host_ch[y][x];
            sn[y][x][0] = host_pal[y][x];
            if (t < TL_COUNT) {
                sn[y][x][1] = t;
            } else {
                sn[y][x][1] = 0xFF;
                sn[y][x][2] = host_glyph[t];
                memcpy(&sn[y][x][3], host_tdef[t], 32);
            }
        }
}

/* Cells that differ between a and b, but the lines of REC READY and the dials (rows LY_DRULE_Y..LY_FRAME_Y1) */
static int changed(snap_t a, snap_t b)
{
    uint8_t x, y, i;
    int n = 0;

    for (y = 0; y < SCR_H; y++)
        for (x = 0; x < SCR_W; x++) {
            for (i = 0; i < 3; i++)
                if (x >= LR_LINE_X && (y == LR_LINE_Y(i) || y == LR_LINE_Y(i) + 1))
                    break;
            if (i < 3 || (y >= LY_DRULE_Y && y <= LY_FRAME_Y1))
                continue;
            n += memcmp(a[y][x], b[y][x], 35) != 0;
        }
    return n;
}

/* REC READY, START COUNT -> NOTE -> COUNT -> NOTE, then an empty project MODE FREE -> TEMPO: another text, not a
 * full draw (O1: the full draw flickered). Each step shows what a full draw of the same state shows, cell by cell;
 * outside the lines and the dials nothing changed (a BPM of 144 has the 4 of 4 CLICKS: the numbers must not take
 * the tiles of the lines, which are drawn again); the pool never ran out. */
static void test_relook(void)
{
    static snap_t want[6], before, got;
    static const char *const L0[6] = {
        "PRESS SPACE", "PLAY A NOTE", "PRESS SPACE", "PLAY A NOTE", "PLAY FREELY", "PLAY A NOTE",
    };
    sl_view_t s[6];
    int k;

    s[0] = armed(1);
    s[0].bpm = 144;
    s[0].rec_start = 1;
    s[1] = s[0];
    s[1].rec_start = 0;
    s[2] = s[0];
    s[3] = s[1];
    s[4] = s[1];
    s[4].rec |= SLS_R_EMPTY;
    s[4].rec_mode = 0;
    s[5] = s[4];
    s[5].rec_mode = 1;
    for (k = 0; k < 6; k++) {                        /* what a full draw shows */
        show(&s[k]);
        snap(want[k]);
    }
    show(&s[0]);
    memset(&rec_work, 0, sizeof rec_work);
    for (k = 1; k < 6; k++) {
        snap(before);
        rec_draw(&s[k], SLD_REC, 0);
        snap(got);
        CHECK(!rec_pool_out);
        CHECK(big_is(LR_LINE_X, LR_LINE_Y(0), L0[k], 1, PAL_WHITE));
        CHECK(memcmp(got, want[k], sizeof got) == 0);
        CHECK(changed(before, got) == 0);
    }
    CHECK(rec_work.fulls == 0);
    CHECK(has(LY_DVALUE_Y, LY_DIAL_CX(0) - 2, "TEMPO"));     /* MODE shows on the empty project */
    /* a project with notes: QUANT, MODE (not shown, the same text) and LENGTH of the armed track draw the dials
     * (LENGTH the row of the track too: its steps end there) */
    s[0] = armed(1);
    s[0].bpm = 144;
    show(&s[0]);
    memset(&rec_work, 0, sizeof rec_work);
    for (k = 0; k < 3; k++) {
        snap(before);
        if (k == 0)
            s[0].rec_quant ^= 1;
        if (k == 1)
            s[0].rec_mode ^= 1;
        if (k == 2)
            s[0].trk[1].slen = 32;
        rec_draw(&s[0], k == 2 ? SLD_TRK(1) : SLD_REC, 0);
        snap(got);
        if (k == 2) {
            CHECK(memcmp(got[LR_TRK_Y(1)], before[LR_TRK_Y(1)], sizeof got[0]) != 0);
            memcpy(got[LR_TRK_Y(1)], before[LR_TRK_Y(1)], sizeof got[0]);
        }
        CHECK(changed(before, got) == 0);
    }
    CHECK(rec_work.fulls == 0 && !rec_pool_out);
}

/* The section badges of the TRACKS header (item 8): k lit, a space and its letter in black on the track colour; or
 * dim, the DIM box and a tile with its letter (black on DIM) in the track style */
static int sect_lit(uint8_t k)
{
    uint8_t x = (uint8_t)(LY_SECT_X + LY_SECT_DX * k);

    return host_ch[LY_SECT_Y][x] == 0 && host_pal[LY_SECT_Y][x] == PAL_INV_T(k)
        && host_ch[LY_SECT_Y][x + 1] == CH_A + k - CH_SPACE && host_pal[LY_SECT_Y][x + 1] == PAL_INV_T(k);
}

static int sect_dim(uint8_t k)
{
    uint8_t x = (uint8_t)(LY_SECT_X + LY_SECT_DX * k), t = host_ch[LY_SECT_Y][x + 1];

    return host_ch[LY_SECT_Y][x] == TL_SOLID + ART_DIM && host_pal[LY_SECT_Y][x] == PAL_T(k)
        && t >= TL_COUNT && host_glyph[t] == CH_A + k && host_pal[LY_SECT_Y][x + 1] == PAL_T(k);
}

/* REC READY lights the section playing as TRACKS does: the song entry while the order runs, else sec_live. The dim
 * letters are below the pool (TRK_POOL0), so the numbers drawn again and again never take their tiles. */
static void test_lit_section(void)
{
    sl_view_t v = armed(0);
    uint8_t a[32], t;
    int n;

    v.song = SLS_G_SONGRUN;
    v.song_pos = 2;
    v.song_e[2][0] = 2;
    show(&v);
    CHECK(sect_lit(2) && sect_dim(0) && sect_dim(1) && sect_dim(3));
    v.song = 0;
    v.sec_live = 1;
    rec_draw(&v, SLD_SONG, 0);
    CHECK(sect_lit(1) && sect_dim(0) && sect_dim(2) && sect_dim(3));
    t = host_ch[LY_SECT_Y][LY_SECT_X + 1];
    CHECK(t < TRK_POOL0);
    memcpy(a, host_tdef[t], 32);
    for (n = 0; n < 1000; n++) {                     /* the end of the pool runs out and is drawn again */
        v.bpm = (int16_t)((n * 7) % 1000);
        rec_draw(&v, SLD_HEAD, 0);
    }
    CHECK(!memcmp(a, host_tdef[t], 32) && sect_dim(0));
}

int main(void)
{
    RUN(test_ready_title_red);
    RUN(test_mode_blank_unless_empty);
    RUN(test_countin_digit);
    RUN(test_freetake_text);
    RUN(test_screen_follows_state);
    RUN(test_freetake_keys);
    RUN(test_dial_keys);
    RUN(test_armed_track_frame);
    RUN(test_donut_blinks);
    RUN(test_pool_fits);
    RUN(test_full_draw_work);
    RUN(test_relook);
    RUN(test_lit_section);
    T_DONE();
}
