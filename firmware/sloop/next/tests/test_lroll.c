/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of lroll.c (the ROLL layer, spec 10.19 row 143; mockup m5-performance.html screen 2) through the host
 * screen (scr_host.c): the pads on the drum track and the piano rows on a synth track at the cells of ERASE (LE_*,
 * keybed.c), with their letters, names and notes; the keys held white (kbd_held); a sound or note in the pattern
 * copy with the top band in the track colour; RATE at the right and as the one dial, and what it sends; closing.
 * Built with keybed.c, lpunch.c (the helpers of the layers), savel.c and song.c (the tile helpers of the bank),
 * vals.c, names.c and shared.c. */
#include <stdint.h>
#include <string.h>
#include "t.h"
#include "scr_host.h"
#include "kbd.h"
#include "../lroll.h"
#include "../keybed.h"
#include "../lpunch.h"
#include "../steps.h"
#include "../cards.h"
#include "../layout.h"
#include "../shared.h"
#include "../screens.h"
#include "../files.h"
#include "../../proto/sloop_cmd.h"
#include "../../proto/sloop_pattern.h"
#define SL_IDS_NO_NAMES
#define SL_IDS_NO_LANES
#define SL_IDS_LANE_SHORT
#include "sloop_ids.h"

#define DRUMS 3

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

/* ROLL applied on track trk, stopped at 92 BPM, RATE 1/32, an empty pattern copy of length 16 */
static sl_view_t state(uint8_t trk)
{
    sl_view_t v;
    uint8_t k;

    memset(&v, 0, sizeof v);
    v.bpm = 92;
    v.sel = trk;
    for (k = 0; k < SL_NTRACKS; k++) {
        v.trk[k].engine = k;
        v.trk[k].slen = 16;
        v.trk[k].pos = -1;
    }
    v.trk[DRUMS].engine = SLS_ENGINE_DRUMS;
    v.held_step = 0xFF;
    v.view = SLV_ROLL;
    v.vals[0] = 2;
    memset(PAT(trk), 0, SLP_IMAGE_MAX);
    PAT(trk)[SLP_TRACK] = trk;
    PAT(trk)[SLP_LEN] = 16;
    if (trk == DRUMS)
        PAT(trk)[SLP_FLAGS] = SLP_F_DRUMS;
    for (k = 0; k < SLP_NLOCK; k++)
        PAT(trk)[SLP_LOCKS + 4 * k] = SLP_LOCK_FREE;
    return v;
}

/* A note n at step j of the synth track trk */
static void note(uint8_t trk, uint8_t j, uint8_t n)
{
    uint8_t *s = PAT(trk) + SLP_STEPS + SLP_STEP_LEN * j;

    s[SLP_S_NOTE] = n;
    s[SLP_S_N] = 1;
    s[SLP_S_TIME] = SLP_ST_NOTE;
}

/* Lane l on at step j of the drum track */
static void hit(uint8_t j, uint8_t l)
{
    PAT(DRUMS)[SLP_STEPS + SLP_STEP_LEN * j + SLP_D_ON + (l >> 3)] |= (uint8_t)(1 << (l & 7));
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
    return lroll_tab_key(act(k, a), 0);
}

/* The UI code of a matrix key held (kbd_held), or let go */
static void hold(uint8_t code, uint8_t on)
{
    if (on)
        kbd_st[2 * (code >> 3) + 1] |= (uint8_t)(1 << (code & 7));
    else
        kbd_st[2 * (code >> 3) + 1] &= (uint8_t)~(1 << (code & 7));
}

/* The layer opened from TRACKS and drawn in full from v */
static void show(const sl_view_t *v)
{
    scr_init();
    memset(&app_vals, 0, sizeof app_vals);
    memset((void *)kbd_st, 0, sizeof kbd_st);
    app_view = *v;
    app_link.send = fake_send;
    app_link.pat_ok = 0x0F;
    app_screen = SCREEN_TRACKS;
    kbd_track = v->sel;
    kbd_base = 48;
    lroll_open();
    lroll_tab_draw(v, SLD_ALL, 1);
    n_ops = 0;
}

static void again(const sl_view_t *v, sl_diff_t d)
{
    app_view = *v;
    lroll_tab_draw(v, d, 0);
}

#define WX(w) LE_WKEY_X(w)
#define BX(w) LE_BKEY_X(w)
#define PX(i) LE_PAD_X(i)
#define PY(i) LE_PAD_Y(i)

/* The text style of the label of pad i, of white key w and black key b of row r */
static uint8_t ppal(uint8_t i)
{
    return host_pal[PY(i) + LE_LET_DY][PX(i) + 1];
}

static uint8_t wpal(uint8_t r, uint8_t w)
{
    return host_pal[LE_WROW_Y(r) + LE_NOTE_DY][WX(w) + 1];
}

static uint8_t bpal(uint8_t r, uint8_t b)
{
    return host_pal[LE_BROW_Y(r) + LE_NOTE_DY][BX(b) + 1];
}

/* The drum track: the 16 pads with their letters and the lane short names, the rule and RATE at the right, the
 * header (ROLL at 2 x in orange) and the help line */
static void test_pads_on_drum_track(void)
{
    static const char DL[] = "1234QWERASDFZXCV";
    sl_view_t v = state(DRUMS);
    uint8_t i, x, y, n;
    char k[2] = { 0, 0 };

    show(&v);
    CHECK(app_screen == SCREEN_ROLL && steps_from == SCREEN_TRACKS);
    for (i = 0; i < 16; i++) {
        x = PX(i);
        y = PY(i);
        k[0] = DL[i];
        CHECK(has(y + LE_NOTE_DY, x, k) && host_pal[y + LE_NOTE_DY][x] == PAL_HELP);
        n = (uint8_t)strlen(sl_lane_short[i]);
        CHECK(has(y + LE_LET_DY, (uint8_t)(x + ((LE_PAD_W - 1 - n) >> 1)), sl_lane_short[i]));
        CHECK(ppal(i) == PAL_HELP);                                     /* nothing held, nothing in the pattern */
        CHECK(host_ch[y][x + LE_PAD_W - 1] == KBT_EDGE && host_ch[y + 3][x] == KBT_BOT);
    }
    CHECK(host_ch[LK_RULE_Y0 + 2][LK_PRULE_X] == LPT_VRULE);
    CHECK(has(LK_RATE_Y, LK_PANEL_X, "RATE 1/32") && host_pal[LK_RATE_Y][LK_PANEL_X] == PAL_WHITE);
    CHECK(has(LK_NOTE_Y(0), LK_PANEL_X, "HELD PADS REPEAT") && has(LK_NOTE_Y(1), LK_PANEL_X, "WHILE PLAYING"));
    CHECK(has(0, 0, "~~~~~~~~") && host_pal[0][0] == PAL_T4 && host_glyph[LPT_TITLE] == 82);   /* R */
    CHECK(has(LP_SUB_Y, LP_SUB_X, "HOLD + KEY"));
    CHECK(has(LS_TRACK_Y, LS_TRACK_X, "TRACK") && has(LS_TRACK_Y, LS_TTILE_X + 1, "4"));
    CHECK(has(LP_HELP_Y, 1, "HOLD A PAD: ROLL  TV GHOST  IV HARD  ARROWS RATE  S+A CLOSE"));
    CHECK(!has(LE_WROW_Y(0) + LE_LET_DY, WX(0), "Z "));                 /* no piano */
    CHECK(LPT_END <= 256 && KBT_BAND > LPT_VRULE && KBT_BTR_B < LPT_TITLE);
    lroll_leave();
    CHECK(host_styles == scr_styles_m2);
}

/* A synth track: the piano rows as ERASE has them, the note at the octave on each key, the letters; an octave up
 * moves the notes; the kind changed to the drum track and back draws the other keys */
static void test_piano_on_synth(void)
{
    sl_view_t v = state(1);

    show(&v);
    CHECK(has(LE_WROW_Y(0) + LE_NOTE_DY, WX(0) + 1, "C3 ") && has(LE_WROW_Y(0) + LE_LET_DY, WX(0), "Z "));
    CHECK(has(LE_WROW_Y(0) + LE_NOTE_DY, WX(6) + 1, "B3") && has(LE_WROW_Y(0) + LE_LET_DY, WX(6), "M"));
    CHECK(has(LE_BROW_Y(0) + LE_NOTE_DY, BX(1) + 1, "C#3") && has(LE_BROW_Y(0) + LE_LET_DY, BX(1) + 1, "S"));
    CHECK(has(LE_BROW_Y(0) + LE_NOTE_DY, BX(6) + 1, "A#3") && has(LE_BROW_Y(0) + LE_LET_DY, BX(6) + 1, "J"));
    CHECK(host_ch[LE_BROW_Y(0)][BX(3) + 2] == 0);                       /* none between E and F */
    CHECK(has(LE_WROW_Y(1) + LE_NOTE_DY, WX(0) + 1, "C4") && has(LE_WROW_Y(1) + LE_LET_DY, WX(0), "Q"));
    CHECK(has(LE_BROW_Y(1) + LE_NOTE_DY, BX(6) + 1, "A#4") && has(LE_BROW_Y(1) + LE_LET_DY, BX(6) + 1, "7"));
    CHECK(wpal(0, 0) == PAL_HELP && bpal(0, 1) == PAL_G3);
    CHECK(host_pal[LE_WROW_Y(0) + LE_LET_DY][WX(0)] == PAL_HELP);
    CHECK(host_pal[LE_BROW_Y(0) + LE_LET_DY][BX(1) + 1] == PAL_G3);
    CHECK(host_ch[LE_BROW_Y(0)][BX(1)] == LPT_BTL && host_ch[LE_BROW_Y(0) + 1][BX(1) + LE_BKEY_W - 1] == LPT_BR);
    CHECK(host_ch[LE_WROW_Y(0)][WX(0) + LE_WKEY_W - 1] == KBT_EDGE);
    CHECK(host_ch[LE_WROW_Y(0) + 3][WX(0)] == KBT_BOT && host_ch[LE_WROW_Y(0) + 3][WX(0) + 5] == KBT_BOT_E);
    CHECK(has(LK_NOTE_Y(0), LK_PANEL_X, "HELD KEYS REPEAT"));
    CHECK(has(LP_HELP_Y, 1, "HOLD A KEY: ROLL  1 0 OCTAVE  ARROWS RATE  S+A CLOSE"));
    kbd_base = 60;
    again(&v, 0);
    CHECK(has(LE_WROW_Y(0) + LE_NOTE_DY, WX(0) + 1, "C4") && has(LE_WROW_Y(1) + LE_NOTE_DY, WX(6) + 1, "B5"));
    /* the drum track selected: the pads, then the piano again */
    v = state(DRUMS);
    kbd_track = DRUMS;
    again(&v, SLD_HEAD | SLD_VALS);
    CHECK(has(PY(0) + LE_LET_DY, PX(0) + 3, sl_lane_short[0]) && !has(LE_WROW_Y(0) + LE_LET_DY, WX(0), "Z "));
    CHECK(has(LP_HELP_Y, 1, "HOLD A PAD"));
    v = state(1);
    kbd_track = 1;
    again(&v, SLD_HEAD | SLD_VALS);
    CHECK(has(LE_WROW_Y(0) + LE_LET_DY, WX(0), "Z ") && has(LP_HELP_Y, 1, "HOLD A KEY"));
    lroll_leave();
}

/* A held key (kbd_held) is a white tile with black text, until let go: a piano key, a pad, and a pad by its double
 * (5 6 7 8 / T Y U I / G H J K / B N M play the lanes of the block) */
static void test_held_white(void)
{
    sl_view_t v = state(1);
    uint8_t y = LE_WROW_Y(0);

    show(&v);
    hold(KC_X, 1);                        /* D3, white key 1 */
    hold(KC_2, 1);                        /* C#4, the black key before white key 1 of the upper row */
    again(&v, 0);
    CHECK(wpal(0, 1) == PAL_INV_WHITE && host_pal[y + LE_LET_DY][WX(1)] == PAL_INV_WHITE);
    CHECK(host_pal[y][WX(1)] == PAL_INV_WHITE && host_pal[y + 3][WX(1)] == PAL_INV_WHITE);
    CHECK(bpal(1, 1) == PAL_INV_WHITE && host_ch[LE_BROW_Y(1)][BX(1)] == LPT_BTL);
    CHECK(wpal(0, 0) == PAL_HELP && wpal(0, 2) == PAL_HELP);
    hold(KC_X, 0);
    hold(KC_2, 0);
    again(&v, 0);
    CHECK(wpal(0, 1) == PAL_HELP && bpal(1, 1) == PAL_G3);
    /* the drum track: W (lane 5), then Y, its double */
    v = state(DRUMS);
    show(&v);
    hold(KC_W, 1);
    again(&v, 0);
    CHECK(ppal(5) == PAL_INV_WHITE && host_pal[PY(5) + LE_NOTE_DY][PX(5)] == PAL_INV_WHITE && ppal(4) == PAL_HELP);
    hold(KC_W, 0);
    hold(KC_Y, 1);
    again(&v, 0);
    CHECK(ppal(5) == PAL_INV_WHITE);
    hold(KC_Y, 0);
    hold(KC_M, 1);                        /* the double of lane 14 */
    again(&v, 0);
    CHECK(ppal(5) == PAL_HELP && ppal(14) == PAL_INV_WHITE);
    /* a frame with nothing new writes nothing */
    host_cells = 0;
    again(&v, 0);
    CHECK(host_cells == 0);
    lroll_leave();
}

/* A note or sound in the pattern copy: white text and the top band in the track colour; held, white and no band;
 * nothing while the copy is not whole (pat_ok) */
static void test_present_band(void)
{
    sl_view_t v = state(1);
    uint8_t y = LE_WROW_Y(0), yb = LE_BROW_Y(0);

    show(&v);
    note(1, 0, 50);                       /* D3: X */
    note(1, 3, 49);                       /* C#3: S */
    note(1, 5, 90);                       /* beyond the keys: nothing */
    again(&v, SLD_PAT(1));
    CHECK(host_ch[y][WX(1)] == KBT_BAND && host_ch[y][WX(1) + LE_WKEY_W - 1] == KBT_BAND_E);
    CHECK(host_pal[y][WX(1)] == PAL_INV_T(1) && wpal(0, 1) == PAL_MSG);
    CHECK(host_ch[yb][BX(1)] == KBT_BTL_B && host_ch[yb][BX(1) + 2] == KBT_BT_B);
    CHECK(host_ch[yb][BX(1) + LE_BKEY_W - 1] == KBT_BTR_B && host_pal[yb][BX(1)] == PAL_INV_T(1));
    CHECK(bpal(0, 1) == PAL_WHITE);
    CHECK(host_ch[y][WX(0)] == 0 && wpal(0, 0) == PAL_HELP);
    hold(KC_X, 1);
    again(&v, 0);
    CHECK(host_ch[y][WX(1)] == 0 && wpal(0, 1) == PAL_INV_WHITE);
    hold(KC_X, 0);
    again(&v, 0);
    CHECK(host_ch[y][WX(1)] == KBT_BAND);
    app_link.pat_ok = 0x0D;               /* the copy of track 1 torn */
    again(&v, SLD_PAT(1));
    CHECK(host_ch[y][WX(1)] == 0 && wpal(0, 1) == PAL_HELP);
    app_link.pat_ok = 0x0F;
    again(&v, SLD_PAT(1));
    CHECK(host_ch[y][WX(1)] == KBT_BAND);
    v.trk[1].slen = 2;                    /* a length of 2 steps: the note at step 3 is past it */
    again(&v, SLD_TRK(1));
    CHECK(host_ch[yb][BX(1)] == LPT_BTL && host_ch[y][WX(1)] == KBT_BAND);
    /* the drum track: a hit of lane 2, the band in the colour of track 4 */
    v = state(DRUMS);
    hit(4, 2);
    show(&v);
    CHECK(host_ch[PY(2)][PX(2)] == KBT_BAND && host_pal[PY(2)][PX(2)] == PAL_INV_T(3) && ppal(2) == PAL_MSG);
    CHECK(host_ch[PY(2)][PX(2) + LE_PAD_W - 1] == KBT_BAND_E && host_ch[PY(3)][PX(3)] == 0);
    lroll_leave();
}

/* RATE (value 0) as the one dial and at the right; LEFT / RIGHT send SLC_GLOBAL SL_G_ROLL through vals.h; UP / DOWN
 * stay on it; no state yet: blank */
static void test_rate_dial(void)
{
    static const char *const R[5] = { "1/8", "1/16", "1/32", "32T", "1/64" };
    sl_view_t v = state(DRUMS);
    uint8_t r;

    show(&v);
    CHECK(has(LS_DLABEL_Y, LP_DIAL_CX(0) - 2, "RATE") && has(LS_DVALUE_Y, LP_DIAL_CX(0) - 2, "1/32"));
    CHECK(host_ch[LS_DFRAME_Y0][LP_DIAL_CX(0) - 7] == TL_FRAME_TL && host_pal[LS_DVALUE_Y][LP_DIAL_CX(0)] == PAL_WHITE);
    CHECK(has(LS_DLABEL_Y, LP_DIAL_CX(1) - 6, "            "));      /* one dial */
    for (r = 0; r < 5; r++) {
        v.vals[0] = r;
        again(&v, SLD_VALS);
        CHECK(has(LS_DVALUE_Y, (uint8_t)(LP_DIAL_CX(0) - (strlen(R[r]) >> 1)), R[r]));
        CHECK(has(LK_RATE_Y, LK_PANEL_X + 5, R[r]));
    }
    CHECK(key(ACT_DIAL_NEXT, 0) == 1 && app_vals.sel == 0 && key(ACT_DIAL_PREV, 0) == 1 && app_vals.sel == 0);
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && key(ACT_DIAL_CHANGE, 1) == 1 && n_ops == 0);
    CHECK(vals_flush(&app_vals, kbd_track, fake_send) == 1 && n_ops == 1 && ops[0] == SLC_GLOBAL);
    CHECK(args[0][0] == SL_G_ROLL && args[0][1] == SLC_MODE_ADD && args[0][2] == 2 && args[0][3] == 0);
    /* another view: the values blank */
    v.view = SLV_TRACKS;
    again(&v, SLD_VALS);
    CHECK(has(LS_DVALUE_Y, LP_DIAL_CX(0) - 6, "            ") && has(LK_RATE_Y, LK_PANEL_X, "RATE   "));
    lroll_leave();
}

/* S+A or BREAK go back where the layers were opened from; another layer key, the octave keys and the rest: main */
static void test_close(void)
{
    sl_view_t v = state(1);

    show(&v);
    CHECK(key(ACT_LAYER, LET_K) == 0 && app_screen == SCREEN_ROLL);
    CHECK(key(ACT_OCT_UP, 0) == 0 && key(ACT_PLAY, 0) == 0);
    CHECK(key(ACT_LAYER, LET_A) == 1 && app_screen == SCREEN_TRACKS);
    show(&v);
    CHECK(key(ACT_HOME, 0) == 1 && app_screen == SCREEN_TRACKS);
    lroll_leave();
}

/* The work of a full draw, bounded for the 100 ms of the KS3 (O1), as ERASE (test_erase.c test_full_draw_work: 146
 * calls, 3,587 cells) and PUNCH: the piano rows, the dials, the header and the help line */
static void test_full_draw_work(void)
{
    sl_view_t v = state(1);

    scr_init();
    memset(&app_vals, 0, sizeof app_vals);
    app_view = v;
    app_screen = SCREEN_TRACKS;
    kbd_track = v.sel;
    lroll_open();
    kb_tiles = 0;
    host_calls = host_cells = 0;
    lroll_tab_draw(&v, SLD_ALL, 1);
    CHECK(kb_tiles == KB_NKEYS);
    CHECK(host_calls <= 143);             /* measured 124 and 3,494 (the clear 2,560 of them), + 15 % */
    CHECK(host_cells <= 4020);
    lroll_leave();
}

int main(void)
{
    RUN(test_pads_on_drum_track);
    RUN(test_piano_on_synth);
    RUN(test_held_white);
    RUN(test_present_band);
    RUN(test_rate_dial);
    RUN(test_close);
    RUN(test_full_draw_work);
    T_DONE();
}
