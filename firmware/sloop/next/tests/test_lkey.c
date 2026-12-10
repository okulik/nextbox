/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of lkey.c (the KEY layer, spec 10.19 rows 143, 149; mockup m5-performance.html screen 3) through the host
 * screen (scr_host.c): the piano rows on every track at the cells of ERASE (LE_*, keybed.c), each key from its code
 * (SLV_KEY, SLS_KEYC: the root green with black text, in the scale white, out of it G3, silent -, the chord labels
 * with M and 5); the sub line; the dials CHORD SCALE KEYS TRANSP (the drum track SCALE only) and what they send;
 * closing. Built with keybed.c, lpunch.c (the helpers of the layers), savel.c and song.c (the tile helpers of the
 * bank), vals.c, names.c and shared.c. */
#include <stdint.h>
#include <string.h>
#include "t.h"
#include "scr_host.h"
#include "kbd.h"
#include "../lkey.h"
#include "../keybed.h"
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

/* The code of key i in v */
static void code(sl_view_t *v, uint8_t i, uint8_t c)
{
    v->txt[i / SLS_TXT_LEN][i % SLS_TXT_LEN] = (char)c;
}

/* KEY applied on track trk: D minor (ROOT 2, SCALE 2), CHORD TRIAD, KEYS OFF, TRANSP 0; every key plays its note,
 * in the scale or not, D the root (octave 0: Z plays C3) */
static sl_view_t state(uint8_t trk)
{
    static const uint8_t IN[12] = { 1, 0, 1, 0, 1, 1, 0, 1, 0, 1, 1, 0 };   /* D minor: D E F G A A# C */
    sl_view_t v;
    uint8_t k, n;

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
    v.view = SLV_KEY;
    v.vals[0] = 1;
    v.vals[1] = 2;
    v.vals[2] = 0;
    v.vals[3] = 0;
    v.vals[4] = 2;
    for (k = 0; k < SLS_KEYC_N; k++) {
        n = k % 12;
        code(&v, k, (uint8_t)(n | (IN[n] ? SLS_KC_SCALE : 0) | (n == 2 ? SLS_KC_ROOT : 0)));
    }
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
    return lkey_tab_key(act(k, a), 0);
}

static void show(const sl_view_t *v)
{
    scr_init();
    memset(&app_vals, 0, sizeof app_vals);
    app_view = *v;
    app_link.send = fake_send;
    app_screen = SCREEN_TRACKS;
    kbd_track = v->sel;
    lkey_open();
    lkey_tab_draw(v, SLD_ALL, 1);
    n_ops = 0;
}

static void again(const sl_view_t *v, sl_diff_t d)
{
    app_view = *v;
    lkey_tab_draw(v, d, 0);
}

#define WX(w) LE_WKEY_X(w)
#define BX(w) LE_BKEY_X(w)

/* The text style of the label of white key w and black key b of row r */
static uint8_t wpal(uint8_t r, uint8_t w)
{
    return host_pal[LE_WROW_Y(r) + LE_NOTE_DY][WX(w) + 1];
}

static uint8_t bpal(uint8_t r, uint8_t b)
{
    return host_pal[LE_BROW_Y(r) + LE_NOTE_DY][BX(b) + 1];
}

/* The codes: the root a green tile with black text (D: X), in the scale white (E: C), out of it G3 (C#: S, a black
 * key; the white key Z made out of the scale), silent - (F#: G), the key letters; KEY at 2 x in green */
static void test_codes_drawn(void)
{
    sl_view_t v = state(0);
    uint8_t y = LE_WROW_Y(0);

    code(&v, 0, 0);                       /* C, out of the scale */
    code(&v, 6, SLS_KC_SILENT);           /* F#: silent */
    show(&v);
    CHECK(app_screen == SCREEN_KEY && steps_from == SCREEN_TRACKS);
    CHECK(has(y + LE_NOTE_DY, WX(1) + 2, "D ") && wpal(0, 1) == PAL_INV_T(1));
    CHECK(host_pal[y][WX(1)] == PAL_INV_T(1) && host_pal[y + 3][WX(1)] == PAL_INV_T(1));
    CHECK(has(y + LE_LET_DY, WX(1), "X") && host_pal[y + LE_LET_DY][WX(1)] == PAL_INV_T(1));
    CHECK(has(y + LE_NOTE_DY, WX(2) + 2, "E ") && wpal(0, 2) == PAL_MSG);
    CHECK(has(y + LE_LET_DY, WX(2), "C") && host_pal[y + LE_LET_DY][WX(2)] == PAL_HELP);
    CHECK(has(y + LE_NOTE_DY, WX(0) + 2, "C ") && wpal(0, 0) == PAL_HELP);
    CHECK(has(LE_BROW_Y(0) + LE_NOTE_DY, BX(1) + 1, "C# ") && bpal(0, 1) == PAL_G3);
    CHECK(has(LE_BROW_Y(0) + LE_LET_DY, BX(1) + 1, "S") && host_pal[LE_BROW_Y(0) + LE_LET_DY][BX(1) + 1] == PAL_G3);
    CHECK(has(LE_BROW_Y(0) + LE_NOTE_DY, BX(4) + 1, "-  ") && bpal(0, 4) == PAL_G3);
    CHECK(has(LE_BROW_Y(0) + LE_NOTE_DY, BX(6) + 1, "A# ") && bpal(0, 6) == PAL_WHITE);   /* A#: in D minor */
    CHECK(has(LE_WROW_Y(1) + LE_NOTE_DY, WX(1) + 2, "D") && wpal(1, 1) == PAL_INV_T(1));  /* W: D again */
    CHECK(host_ch[y][WX(1)] == 0 && host_ch[y][WX(1) + LE_WKEY_W - 1] == KBT_EDGE);      /* no band in KEY */
    CHECK(has(0, 0, "~~~~~~") && host_pal[0][0] == PAL_INV_T(1) && host_glyph[LPT_TITLE] == 75);   /* K, green */
    CHECK(has(LP_HELP_Y, 1, "PRESS A KEY: SET THE KEY  1 0 OCTAVE  ARROWS DIAL  S+K CLOSE"));
    /* the codes change (the Pi moved them): the tiles follow; no state of KEY: no labels */
    code(&v, 1, 1 | SLS_KC_SCALE);
    again(&v, SLD_VALS);
    CHECK(bpal(0, 1) == PAL_WHITE);
    v.view = SLV_TRACKS;
    again(&v, SLD_VALS);
    CHECK(has(y + LE_NOTE_DY, WX(1), "     ") && wpal(0, 1) == PAL_HELP);
    CHECK(has(y + LE_LET_DY, WX(1), "X"));
    lkey_leave();
    CHECK(host_styles == scr_styles_m2);
}

/* Chord mode: each key the chord it plays, its first note and M for a minor third, 5 for a power chord */
static void test_chord_labels(void)
{
    sl_view_t v = state(0);

    code(&v, 0, 2 | SLS_KC_M | SLS_KC_SCALE | SLS_KC_ROOT);    /* Z: D minor, the root */
    code(&v, 2, 4 | SLS_KC_M | SLS_KC_SCALE);                  /* X: E minor (diminished) */
    code(&v, 4, 5 | SLS_KC_SCALE);                             /* C: F major */
    code(&v, 1, 1 | SLS_KC_M | SLS_KC_SCALE);                  /* S: C# minor, a black key */
    code(&v, 5, 7 | SLS_KC_5 | SLS_KC_SCALE);                  /* V: G5 */
    show(&v);
    CHECK(has(LE_WROW_Y(0) + LE_NOTE_DY, WX(0), " DM ") && wpal(0, 0) == PAL_INV_T(1));
    CHECK(has(LE_WROW_Y(0) + LE_NOTE_DY, WX(1), " EM ") && wpal(0, 1) == PAL_MSG);
    CHECK(has(LE_WROW_Y(0) + LE_NOTE_DY, WX(2) + 2, "F ") && wpal(0, 2) == PAL_MSG);
    CHECK(has(LE_WROW_Y(0) + LE_NOTE_DY, WX(3), " G5 "));
    CHECK(has(LE_BROW_Y(0) + LE_NOTE_DY, BX(1) + 1, "C#M") && bpal(0, 1) == PAL_WHITE);
    lkey_leave();
}

/* The sub line: KEY: the root and the scale of the song, and the chord on a synth track in chord mode */
static void test_sub_line(void)
{
    sl_view_t v = state(1);

    show(&v);
    CHECK(has(LP_SUB_Y, LP_SUB_X, "KEY: D MIN  TRIAD ") && host_pal[LP_SUB_Y][LP_SUB_X] == PAL_G4);
    v.vals[0] = 0;
    v.vals[4] = 6;
    v.vals[1] = 12;
    again(&v, SLD_VALS);
    CHECK(has(LP_SUB_Y, LP_SUB_X, "KEY: F# BLUES   "));
    v.vals[0] = 5;
    again(&v, SLD_VALS);
    CHECK(has(LP_SUB_Y, LP_SUB_X, "KEY: F# BLUES  POWER"));
    v = state(DRUMS);
    kbd_track = DRUMS;
    again(&v, SLD_HEAD | SLD_VALS);
    CHECK(has(LP_SUB_Y, LP_SUB_X, "KEY: D MIN   "));
    v.view = SLV_TRACKS;
    again(&v, SLD_VALS);
    CHECK(has(LP_SUB_Y, LP_SUB_X, "KEY:   "));
    lkey_leave();
}

/* The dials CHORD SCALE KEYS TRANSP, the frame walking round them and their ids (SLC_PARAM of the selected track);
 * the drum track: SCALE alone, framed, the others blank, and it sends for track 4 (the Pi sets every synth track) */
static void test_drum_track_blanks_dials(void)
{
    sl_view_t v = state(1);

    v.vals[2] = 1;
    v.vals[3] = -5;
    show(&v);
    CHECK(has(LS_DLABEL_Y, LP_DIAL_CX(0) - 2, "CHORD") && has(LS_DVALUE_Y, LP_DIAL_CX(0) - 2, "TRIAD"));
    CHECK(has(LS_DLABEL_Y, LP_DIAL_CX(1) - 2, "SCALE") && has(LS_DVALUE_Y, LP_DIAL_CX(1) - 1, "MIN"));
    CHECK(has(LS_DLABEL_Y, LP_DIAL_CX(2) - 2, "KEYS") && has(LS_DVALUE_Y, LP_DIAL_CX(2) - 2, "SNAP"));
    CHECK(has(LS_DLABEL_Y, LP_DIAL_CX(3) - 3, "TRANSP") && has(LS_DVALUE_Y, LP_DIAL_CX(3) - 1, "-5"));
    CHECK(host_ch[LS_DFRAME_Y0][LP_DIAL_CX(0) - 7] == TL_FRAME_TL && host_ch[LS_DFRAME_Y0][LP_DIAL_CX(1) - 7] == 0);
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1);
    CHECK(vals_flush(&app_vals, kbd_track, fake_send) == 1 && ops[0] == SLC_PARAM && args[0][0] == 1);
    CHECK(args[0][1] == SL_P_CHORD && args[0][2] == SLC_MODE_ADD && args[0][3] == 1);
    key(ACT_DIAL_NEXT, 0);
    key(ACT_DIAL_CHANGE, -1);
    vals_flush(&app_vals, kbd_track, fake_send);
    CHECK(ops[1] == SLC_PARAM && args[1][1] == SL_P_SCALE && args[1][3] == 0xFF);
    key(ACT_DIAL_NEXT, 0);
    key(ACT_DIAL_CHANGE, 1);
    vals_flush(&app_vals, kbd_track, fake_send);
    CHECK(args[2][1] == SL_P_QUANT);
    key(ACT_DIAL_NEXT, 0);
    key(ACT_DIAL_CHANGE, 1);
    vals_flush(&app_vals, kbd_track, fake_send);
    CHECK(args[3][1] == SL_P_TRANS && n_ops == 4);
    again(&v, SLD_VALS);
    CHECK(host_ch[LS_DFRAME_Y0][LP_DIAL_CX(3) - 7] == TL_FRAME_TL && host_ch[LS_DFRAME_Y0][LP_DIAL_CX(0) - 7] == 0);
    /* the drum track */
    v = state(DRUMS);
    kbd_track = DRUMS;
    again(&v, SLD_HEAD | SLD_VALS);
    CHECK(has(LS_DLABEL_Y, LP_DIAL_CX(0) - 6, "            ") && has(LS_DVALUE_Y, LP_DIAL_CX(0) - 6, "            "));
    CHECK(has(LS_DLABEL_Y, LP_DIAL_CX(2) - 6, "            ") && has(LS_DVALUE_Y, LP_DIAL_CX(3) - 6, "            "));
    CHECK(has(LS_DLABEL_Y, LP_DIAL_CX(1) - 2, "SCALE") && has(LS_DVALUE_Y, LP_DIAL_CX(1) - 1, "MIN"));
    CHECK(host_ch[LS_DFRAME_Y0][LP_DIAL_CX(1) - 7] == TL_FRAME_TL && host_ch[LS_DFRAME_Y0][LP_DIAL_CX(3) - 7] == 0);
    CHECK(host_pal[LS_DVALUE_Y][LP_DIAL_CX(1)] == PAL_WHITE);
    n_ops = 0;
    CHECK(key(ACT_DIAL_NEXT, 0) == 1 && key(ACT_DIAL_PREV, 0) == 1);
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1);
    CHECK(vals_flush(&app_vals, kbd_track, fake_send) == 1 && n_ops == 1 && ops[0] == SLC_PARAM);
    CHECK(args[0][0] == DRUMS && args[0][1] == SL_P_SCALE && args[0][3] == 1);
    /* back to a synth track: the four again, the frame on the first */
    v = state(2);
    kbd_track = 2;
    again(&v, SLD_HEAD | SLD_VALS);
    CHECK(has(LS_DLABEL_Y, LP_DIAL_CX(0) - 2, "CHORD") && host_ch[LS_DFRAME_Y0][LP_DIAL_CX(0) - 7] == TL_FRAME_TL);
    CHECK(host_ch[LS_DFRAME_Y0][LP_DIAL_CX(1) - 7] == 0);
    lkey_leave();
}

/* The drum track: the piano rows too (row 149: the song key is set on the piano wherever), no pads */
static void test_piano_on_drum_track(void)
{
    sl_view_t v = state(DRUMS);

    show(&v);
    CHECK(has(LE_WROW_Y(0) + LE_LET_DY, WX(0), "Z ") && has(LE_WROW_Y(1) + LE_LET_DY, WX(6), "U "));
    CHECK(has(LE_BROW_Y(1) + LE_LET_DY, BX(6) + 1, "7") && has(LE_WROW_Y(0) + LE_NOTE_DY, WX(1) + 2, "D"));
    CHECK(wpal(0, 1) == PAL_INV_T(1) && host_ch[LE_BROW_Y(0)][BX(1)] == LPT_BTL);
    CHECK(has(LS_TRACK_Y, LS_TTILE_X + 1, "4"));
    lkey_leave();
}

/* S+K or BREAK go back where the layers were opened from; another layer key, the octave keys and the rest: main */
static void test_close(void)
{
    sl_view_t v = state(0);

    show(&v);
    CHECK(key(ACT_LAYER, LET_A) == 0 && app_screen == SCREEN_KEY);
    CHECK(key(ACT_OCT_DN, 0) == 0 && key(ACT_PLAY, 0) == 0);
    CHECK(key(ACT_LAYER, LET_K) == 1 && app_screen == SCREEN_TRACKS);
    show(&v);
    CHECK(key(ACT_HOME, 0) == 1 && app_screen == SCREEN_TRACKS);
    lkey_leave();
}

/* The work of a full draw, bounded for the 100 ms of the KS3 (O1), as ERASE (test_erase.c test_full_draw_work: 146
 * calls, 3,587 cells) and PUNCH: the piano rows, the dials, the header and the help line */
static void test_full_draw_work(void)
{
    sl_view_t v = state(0);

    scr_init();
    memset(&app_vals, 0, sizeof app_vals);
    app_view = v;
    app_screen = SCREEN_TRACKS;
    kbd_track = v.sel;
    lkey_open();
    kb_tiles = 0;
    host_calls = host_cells = 0;
    lkey_tab_draw(&v, SLD_ALL, 1);
    CHECK(kb_tiles == KB_NKEYS);
    CHECK(host_calls <= 180);             /* measured 156 and 3,533 (the clear 2,560 of them), + 15 % */
    CHECK(host_cells <= 4060);
    lkey_leave();
}

int main(void)
{
    RUN(test_codes_drawn);
    RUN(test_chord_labels);
    RUN(test_sub_line);
    RUN(test_drum_track_blanks_dials);
    RUN(test_piano_on_drum_track);
    RUN(test_close);
    RUN(test_full_draw_work);
    T_DONE();
}
