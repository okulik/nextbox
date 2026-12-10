/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of erase.c (the ERASE layer, spec 10.10) through the host screen (scr_host.c): the piano keys of a synth
 * track and the pads of the drum track at the cells of layout.h (LE_*), their letters, notes and names, the marks of
 * the pattern copy PAT(sel), the held keys, MUTE mode, the sub line, the dials; its keys (no erase command since plan
 * 5a T6: the ISR sends them as key events; SLC_EDIT, the octave, the lost ups, closing); that a small change writes
 * only the cells that changed (O1); and the work of a full draw. Built with vals.c, names.c and shared.c. */
#include <stdint.h>
#include <string.h>
#include "t.h"
#include "scr_host.h"
#include "kbd.h"
#include "../erase.h"
#include "../cards.h"
#include "../layout.h"
#include "../shared.h"
#include "../applink.h"
#include "../screens.h"
#include "../../proto/sloop_cmd.h"
#include "../../proto/sloop_pattern.h"

#define DRUMS 3                           /* the drum track */

/* What kbd.asm owns on the Next */
volatile uint8_t kbd_st[2 * KBD_ROWS];
uint8_t kbd_track, kbd_base = 48;
/* What main.c and cards.c own on the Next (screens.h): what the adapters of erase.c read */
sl_view_t app_view;
vals_t app_vals;
al_t app_link;
uint8_t app_screen;
uint8_t steps_from;                 /* steps.c: the origin of both layers */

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

/* ERASE applied on track trk, length 16, stopped, no undo, an empty pattern copy */
static sl_view_t erasev(uint8_t trk)
{
    sl_view_t v;
    uint8_t k;

    memset(&v, 0, sizeof v);
    v.bpm = 92;
    for (k = 0; k < SL_NTRACKS; k++) {
        v.trk[k].engine = k;
        v.trk[k].level = 100;
        v.trk[k].slen = 16;
        v.trk[k].pos = -1;
    }
    v.trk[DRUMS].engine = SLS_ENGINE_DRUMS;
    v.sel = trk;
    v.view = SLV_ERASE;
    v.held_step = 0xFF;
    v.vals[0] = 16;
    memset(PAT(trk), 0, SLP_IMAGE_MAX);
    PAT(trk)[SLP_TRACK] = trk;
    PAT(trk)[SLP_LEN] = 16;
    if (trk == DRUMS)
        PAT(trk)[SLP_FLAGS] = SLP_F_DRUMS;
    for (k = 0; k < SLP_NLOCK; k++)
        PAT(trk)[SLP_LOCKS + 4 * k] = SLP_LOCK_FREE;
    return v;
}

/* A note n at step j of the synth track trk (its first note of one) */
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

static vals_t vl;

static void show(const sl_view_t *v)
{
    scr_init();
    memset(&vl, 0, sizeof vl);
    memset((void *)kbd_st, 0, sizeof kbd_st);
    kbd_track = v->sel;
    kbd_base = 48;
    app_screen = SCREEN_TRACKS;
    erase_open();
    n_ops = 0;
    erase_draw(v, &vl, SLD_ALL, 1, 0x0F);
}

static void again(const sl_view_t *v, sl_diff_t diff)
{
    erase_draw(v, &vl, diff, 0, 0x0F);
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

static uint8_t key(const sl_view_t *v, act_kind_t k, int a)
{
    return erase_key(act(k, a), v, &vl, v->sel, fake_send);
}

/* The UI code of key k on the matrix held (kbd_held), or let go */
static void hold(uint8_t code, uint8_t on)
{
    if (on)
        kbd_st[2 * (code >> 3) + 1] |= (uint8_t)(1 << (code & 7));
    else
        kbd_st[2 * (code >> 3) + 1] &= (uint8_t)~(1 << (code & 7));
}

/* The cells of the white key w of row r, the black key before white key w, pad i: x and top row */
#define WX(w) LE_WKEY_X(w)
#define BX(w) LE_BKEY_X(w)
#define PX(i) LE_PAD_X(i)
#define PY(i) LE_PAD_Y(i)

/* Every cell of the w x h box from (x, y) in style pal */
static int box_pal(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint8_t pal)
{
    uint8_t i, j;

    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            if (host_pal[y + j][x + i] != pal)
                return 0;
    return 1;
}

/* ---- the piano ---- */

static void test_piano_tiles_letters_notes(void)
{
    sl_view_t v = erasev(0);

    show(&v);
    /* octave 0: Z plays C3, the lowest key; its letter in the first cell, the note centred */
    CHECK(has(LE_WROW_Y(0) + LE_NOTE_DY, WX(0) + 1, "C3 ") && has(LE_WROW_Y(0) + LE_LET_DY, WX(0), "Z "));
    CHECK(host_pal[LE_WROW_Y(0) + LE_NOTE_DY][WX(0) + 1] == PE_OFF);
    CHECK(host_pal[LE_WROW_Y(0) + LE_LET_DY][WX(0)] == PE_KEY);
    /* the lower row from Z: X D3, M B3 (white key 6); S C#3 on the black key before white key 1 */
    CHECK(has(LE_WROW_Y(0) + LE_NOTE_DY, WX(1) + 1, "D3") && has(LE_WROW_Y(0) + LE_LET_DY, WX(1), "X"));
    CHECK(has(LE_WROW_Y(0) + LE_NOTE_DY, WX(6) + 1, "B3") && has(LE_WROW_Y(0) + LE_LET_DY, WX(6), "M"));
    CHECK(has(LE_BROW_Y(0) + LE_NOTE_DY, BX(1) + 1, "C#3") && has(LE_BROW_Y(0) + LE_LET_DY, BX(1) + 1, "S"));
    CHECK(host_pal[LE_BROW_Y(0) + LE_NOTE_DY][BX(1) + 1] == PAL_G3);
    CHECK(host_pal[LE_BROW_Y(0) + LE_LET_DY][BX(1) + 1] == PE_BKEY);
    CHECK(host_ch[LE_BROW_Y(0)][BX(1)] == ET_BTL(0) && host_ch[LE_BROW_Y(0) + 1][BX(1) + LE_BKEY_W - 1] == ET_BR);
    /* the black keys: C# D# F# G# A#, none between E and F or after B */
    CHECK(has(LE_BROW_Y(0) + LE_NOTE_DY, BX(2) + 1, "D#3") && has(LE_BROW_Y(0) + LE_LET_DY, BX(2) + 1, "D"));
    CHECK(has(LE_BROW_Y(0) + LE_NOTE_DY, BX(4) + 1, "F#3") && has(LE_BROW_Y(0) + LE_LET_DY, BX(4) + 1, "G"));
    CHECK(has(LE_BROW_Y(0) + LE_NOTE_DY, BX(6) + 1, "A#3") && has(LE_BROW_Y(0) + LE_LET_DY, BX(6) + 1, "J"));
    CHECK(host_ch[LE_BROW_Y(0)][BX(3) + 2] == 0);
    /* the upper row: Q C4 .. U B4, 2 C#4, 7 A#4 */
    CHECK(has(LE_WROW_Y(1) + LE_NOTE_DY, WX(0) + 1, "C4") && has(LE_WROW_Y(1) + LE_LET_DY, WX(0), "Q"));
    CHECK(has(LE_WROW_Y(1) + LE_NOTE_DY, WX(6) + 1, "B4") && has(LE_WROW_Y(1) + LE_LET_DY, WX(6), "U"));
    CHECK(has(LE_BROW_Y(1) + LE_NOTE_DY, BX(1) + 1, "C#4") && has(LE_BROW_Y(1) + LE_LET_DY, BX(1) + 1, "2"));
    CHECK(has(LE_BROW_Y(1) + LE_NOTE_DY, BX(6) + 1, "A#4") && has(LE_BROW_Y(1) + LE_LET_DY, BX(6) + 1, "7"));
    /* the edges and the bottom row of a white key */
    CHECK(host_ch[LE_WROW_Y(0)][WX(0) + LE_WKEY_W - 1] == ET_EDGE(0));
    CHECK(host_ch[LE_WROW_Y(0) + 3][WX(0)] == ET_BOT && host_ch[LE_WROW_Y(0) + 3][WX(0) + 5] == ET_BOT_EDGE);
    CHECK(has(LE_BROW_Y(1), LE_ROWLBL_X, "UPPER ROW  OCT 0") && has(LE_BROW_Y(0), LE_ROWLBL_X, "LOWER ROW"));
    /* an octave up: the notes move, and only the key area and the octave are written */
    kbd_base = 60;
    again(&v, 0);
    CHECK(has(LE_WROW_Y(0) + LE_NOTE_DY, WX(0) + 1, "C4") && has(LE_WROW_Y(1) + LE_NOTE_DY, WX(6) + 1, "B5"));
    CHECK(has(LE_BROW_Y(1), LE_ROWLBL_X, "UPPER ROW  OCT +1"));
}

static void test_pattern_note_marked(void)
{
    sl_view_t v = erasev(0);
    uint8_t y = LE_WROW_Y(0);

    note(0, 0, 48);                       /* C3: key Z */
    note(0, 5, 61);                       /* C#4: key 2 */
    note(0, 40, 50);                      /* D3 past the length: not in the pattern */
    show(&v);
    CHECK(host_ch[y][WX(0)] == ET_BAND && host_ch[y][WX(0) + 4] == ET_BAND && host_ch[y][WX(0) + 5] == ET_EDGE(1));
    CHECK(box_pal(WX(0), y, LE_WKEY_W, 1, PE_ON) && host_pal[y + LE_LET_DY][WX(0)] == PE_KEY);
    CHECK(host_pal[y + LE_NOTE_DY][WX(0) + 1] == PE_ON);
    CHECK(host_ch[y][WX(1)] == 0 && host_pal[y + LE_NOTE_DY][WX(1) + 1] == PE_OFF);
    /* a black key: the band inside its outline, white text */
    CHECK(host_ch[LE_BROW_Y(1)][BX(1)] == ET_BTL(1) && host_ch[LE_BROW_Y(1)][BX(1) + 2] == ET_BT(1));
    CHECK(host_pal[LE_BROW_Y(1) + LE_NOTE_DY][BX(1) + 1] == PAL_WHITE);
    /* no copy yet (pat_ok 0): nothing marked */
    erase_draw(&v, &vl, 0, 0, 0x0E);
    CHECK(host_ch[y][WX(0)] == 0 && host_ch[LE_BROW_Y(1)][BX(1)] == ET_BTL(0));
    /* a note out of reach of the keys marks nothing; the copy again with D3 inside the length marks X */
    note(0, 3, 50);
    erase_draw(&v, &vl, SLD_PAT(0), 0, 0x0F);
    CHECK(host_ch[y][WX(1)] == ET_BAND && host_ch[y][WX(0)] == ET_BAND);
}

static void test_held_red(void)
{
    sl_view_t v = erasev(0);
    uint8_t y = LE_WROW_Y(0);

    note(0, 0, 50);                       /* D3 (X) in the pattern */
    show(&v);
    hold(KC_X, 1);
    CHECK(key(&v, ACT_PIANO, 50) == 1);
    host_cells = 0;
    again(&v, 0);
    /* the whole tile red, the text black, no band */
    CHECK(box_pal(WX(1), y, LE_WKEY_W, LE_KEY_H, PE_HELD));
    CHECK(host_ch[y][WX(1)] == 0 && has(y + LE_NOTE_DY, WX(1) + 1, "D3"));
    CHECK(host_cells <= LE_WKEY_W * LE_KEY_H);     /* only that tile */
    CHECK(host_pal[y + LE_NOTE_DY][WX(0) + 1] == PE_OFF);
    /* a black key held: red inside its outline */
    hold(KC_S, 1);
    CHECK(key(&v, ACT_PIANO, 49) == 1);
    again(&v, 0);
    CHECK(box_pal(BX(1), LE_BROW_Y(0), LE_BKEY_W, LE_KEY_H, PE_HELD));
    /* let go: back as it was, the band again */
    hold(KC_X, 0);
    CHECK(key(&v, ACT_PIANO, 50 | 0x80) == 1);
    again(&v, 0);
    CHECK(host_ch[y][WX(1)] == ET_BAND && host_pal[y + LE_NOTE_DY][WX(1) + 1] == PE_ON);
    CHECK(box_pal(BX(1), LE_BROW_Y(0), LE_BKEY_W, LE_KEY_H, PE_HELD));
}

/* ---- the pads ---- */

static void test_drum_pads_named(void)
{
    sl_view_t v = erasev(DRUMS);
    static const char *const NAME[16] = {
        "KICK", "KICK2", "SNARE", "CLAP", "HAT", "OPEN", "PEDAL", "RIM",
        "SNR 2", "TOM L", "TOM H", "CRASH", "RIDE", "SHAKE", "CONGA", "BELL",
    };
    static const char LET[] = "1234QWERASDFZXCV";
    uint8_t i, n;
    char c[2] = { 0, 0 };

    hit(3, 4);                            /* HAT in the pattern */
    show(&v);
    for (i = 0; i < 16; i++) {
        n = (uint8_t)strlen(NAME[i]);
        CHECK(has(PY(i) + LE_LET_DY, PX(i) + (11 - n) / 2, NAME[i]));
        c[0] = LET[i];
        CHECK(has(PY(i) + LE_NOTE_DY, PX(i), c) && host_pal[PY(i) + LE_NOTE_DY][PX(i)] == PE_KEY);
        CHECK(host_pal[PY(i) + LE_LET_DY][PX(i) + 5] == (i == 4 ? PE_ON : PE_OFF));
        CHECK(host_ch[PY(i)][PX(i)] == (i == 4 ? ET_BAND : 0));
    }
    CHECK(host_ch[LE_PANEL_Y(0)][LE_PRULE_X] == ET_VRULE);
    CHECK(has(LE_PANEL_Y(0), LE_PANEL_X, "ERASE MODE") && has(LE_PANEL_Y(7), LE_PANEL_X, "5-8 T-I G-K B-M"));
}

static void test_drum_mute_off(void)
{
    sl_view_t v = erasev(DRUMS);

    hit(0, 4);                            /* HAT in the pattern: no band in MUTE mode */
    v.er = SLS_ER_MUTE;
    v.dmute = 1 << 2;                     /* SNARE, lane 2: the key 3 */
    show(&v);
    CHECK(box_pal(PX(2), PY(2), LE_PAD_W, 1, PE_HELD) && box_pal(PX(2), PY(2) + 3, LE_PAD_W, 1, PE_HELD));
    CHECK(has(PY(2) + LE_NOTE_DY, PX(2) + 4, "OFF") && host_pal[PY(2) + LE_NOTE_DY][PX(2) + 4] == PAL_REC);
    CHECK(has(PY(2) + LE_LET_DY, PX(2) + 3, "SNARE") && host_pal[PY(2) + LE_LET_DY][PX(2) + 3] == PE_HELD);
    CHECK(host_pal[PY(2) + LE_NOTE_DY][PX(2)] == PE_HELD);       /* its key letter on red */
    CHECK(host_pal[PY(3) + LE_LET_DY][PX(3) + 5] == PE_OFF && !has(PY(3) + LE_NOTE_DY, PX(3) + 4, "OFF"));
    CHECK(host_ch[PY(4)][PX(4)] == 0 && host_pal[PY(4) + LE_LET_DY][PX(4) + 5] == PE_ON);
    CHECK(has(LE_PANEL_Y(0), LE_PANEL_X, "MUTE MODE") && host_pal[LE_PANEL_Y(0)][LE_PANEL_X] == PAL_RED);
    CHECK(has(LS_SUB_Y, LS_SUB_X, "MUTE: KEY = SOUND"));
    /* another mute: only its pad is written */
    v.dmute = (1 << 2) | (1 << 5);
    host_cells = 0;
    again(&v, SLD_VALS);
    CHECK(has(PY(5) + LE_NOTE_DY, PX(5) + 4, "OFF") && host_cells <= LE_PAD_W * LE_KEY_H);
    /* MUTE mode off: the marks again, no OFF */
    v.er = 0;
    again(&v, SLD_VALS);
    CHECK(!has(PY(2) + LE_NOTE_DY, PX(2) + 4, "OFF") && host_ch[PY(4)][PX(4)] == ET_BAND);
    CHECK(has(LE_PANEL_Y(0), LE_PANEL_X, "ERASE MODE "));
}

/* ---- the keys ---- */

/* The keys of the layer send nothing (plan 5a T6: the ISR sends them, keys.h lmap): they only mark the keys held */
static void test_erase_sends_no_command(void)
{
    sl_view_t v = erasev(0), d = erasev(DRUMS);

    show(&v);
    hold(KC_Z, 1);
    CHECK(key(&v, ACT_PIANO, 48) == 1 && n_ops == 0);
    again(&v, 0);
    CHECK(box_pal(WX(0), LE_WROW_Y(0), LE_WKEY_W, LE_KEY_H, PE_HELD));
    CHECK(key(&v, ACT_PIANO, 48) == 1 && n_ops == 0);   /* down again (a repeat code) */
    hold(KC_Z, 0);
    CHECK(key(&v, ACT_PIANO, 48 | 0x80) == 1 && n_ops == 0);
    again(&v, 0);
    CHECK(!box_pal(WX(0), LE_WROW_Y(0), LE_WKEY_W, LE_KEY_H, PE_HELD));
    CHECK(key(&v, ACT_PIANO, 48 | 0x80) == 1 && n_ops == 0);   /* an up with no down */
    /* the drum track: the pads, MUTE mode, the doubles */
    show(&d);
    hold(KC_3, 1);
    CHECK(key(&d, ACT_TILE, 2) == 1 && n_ops == 0);
    again(&d, 0);
    CHECK(box_pal(PX(2), PY(2), LE_PAD_W, LE_KEY_H, PE_HELD));
    d.er = SLS_ER_MUTE;                   /* MUTE mode: a pad down marks nothing (the Pi mutes it) */
    hold(KC_Q, 1);
    CHECK(key(&d, ACT_TILE, 4) == 1 && n_ops == 0);
    hold(KC_Q, 0);
    CHECK(key(&d, ACT_TILE, 4 | 0x80) == 1 && n_ops == 0);
    hold(KC_3, 0);
    CHECK(key(&d, ACT_TILE, 2 | 0x80) == 1 && n_ops == 0);
    CHECK(key(&d, ACT_DOUBLE, 6) == 1 && key(&d, ACT_DOUBLE, 6 | 0x80) == 1 && n_ops == 0);
    d.er = 0;
    CHECK(key(&d, ACT_DOUBLE, 12) == 1 && n_ops == 0);
    again(&d, SLD_VALS);
    CHECK(!box_pal(PX(2), PY(2), LE_PAD_W, LE_KEY_H, PE_HELD));
    /* space, enter, EDIT, S+S, S+1: main */
    CHECK(key(&d, ACT_PLAY, 0) == 0 && key(&d, ACT_UNDO, 0) == 0 && key(&d, ACT_LAYER, LET_S) == 0);
    CHECK(key(&d, ACT_TRACK, 1) == 0 && key(&d, ACT_REC, 0) == 0);
}

/* The dials: one SLC_EDIT of -1 or 1 a key, by its sign; LENGTH does not repeat */
static void test_dials_send(void)
{
    sl_view_t v = erasev(0);

    show(&v);
    CHECK(key(&v, ACT_DIAL_CHANGE, 1) == 1 && n_ops == 1 && ops[0] == SLC_EDIT);
    CHECK(args[0][0] == SLE_E_SHIFT && args[0][1] == SLC_MODE_ADD && args[0][2] == 1 && args[0][3] == 0);
    CHECK(key(&v, ACT_DIAL_NEXT, 0) == 1 && vl.sel == 1);
    CHECK(key(&v, ACT_DIAL_CHANGE, -10) == 1 && n_ops == 2);
    CHECK(args[1][0] == SLE_E_LENGTH && args[1][2] == 0xFF && args[1][3] == 0xFF);
    CHECK(key(&v, ACT_DIAL_NEXT, 0) == 1 && key(&v, ACT_DIAL_CHANGE, 10) == 1 && args[2][0] == SLE_E_TRANSP);
    CHECK(vl.pend == 0);
    /* through the row: a repeat on LENGTH does nothing, on SHIFT it steps */
    memcpy(&app_view, &v, sizeof v);
    app_link.send = fake_send;
    memcpy(&app_vals, &vl, sizeof vl);
    app_vals.sel = 1;
    kbd_track = 0;
    n_ops = 0;
    CHECK(erase_tab_key(act(ACT_DIAL_CHANGE, 1), 1) == 1 && n_ops == 0);
    CHECK(erase_tab_key(act(ACT_DIAL_CHANGE, 1), 0) == 1 && n_ops == 1);
    app_vals.sel = 0;
    CHECK(erase_tab_key(act(ACT_DIAL_CHANGE, -1), 1) == 1 && n_ops == 2 && args[1][0] == SLE_E_SHIFT);
}

static void test_transp_blank_on_drums(void)
{
    sl_view_t v = erasev(0), d = erasev(DRUMS);

    show(&v);
    CHECK(has(LS_DLABEL_Y, LS_DIAL_CX(2) - 3, "TRANSP") && has(LS_DVALUE_Y, LS_DIAL_CX(2) - 2, "-  +"));
    CHECK(has(LS_DLABEL_Y, LS_DIAL_CX(0) - 2, "SHIFT") && has(LS_DVALUE_Y, LS_DIAL_CX(0) - 2, "<  >"));
    CHECK(has(LS_DLABEL_Y, LS_DIAL_CX(1) - 3, "LENGTH") && has(LS_DVALUE_Y, LS_DIAL_CX(1) - 1, "16"));
    CHECK(host_ch[LS_DFRAME_Y0][LS_DIAL_CX(0) - 7] == TL_FRAME_TL);
    show(&d);
    CHECK(!has(LS_DLABEL_Y, LS_DIAL_CX(2) - 3, "TRANSP") && !has(LS_DVALUE_Y, LS_DIAL_CX(2) - 2, "-"));
    CHECK(has(LS_DLABEL_Y, LS_DIAL_CX(1) - 3, "LENGTH"));
    /* the frame walks SHIFT and LENGTH only */
    CHECK(key(&d, ACT_DIAL_NEXT, 0) == 1 && vl.sel == 1);
    CHECK(key(&d, ACT_DIAL_NEXT, 0) == 1 && vl.sel == 0);
    /* the track changes from synth to drums: TRANSP goes, the frame stays where it fits */
    show(&v);
    key(&v, ACT_DIAL_NEXT, 0);
    key(&v, ACT_DIAL_NEXT, 0);
    CHECK(vl.sel == 2);
    erase_draw(&d, &vl, SLD_ALL, 0, 0x0F);
    CHECK(vl.sel < 2 && !has(LS_DLABEL_Y, LS_DIAL_CX(2) - 3, "TRANSP"));
    CHECK(host_ch[LS_DFRAME_Y0][LS_DIAL_CX(2) - 7] == 0);
}

static void test_undo_sub_line(void)
{
    sl_view_t v = erasev(0);

    show(&v);
    CHECK(has(LS_SUB_Y, LS_SUB_X, "EVERY STEP ") && host_pal[LS_SUB_Y][LS_SUB_X] == PAL_G4);
    v.undo = 1;
    again(&v, SLD_VALS);
    CHECK(has(LS_SUB_Y, LS_SUB_X, "EDIT: UNDO  C+EDIT: REDO"));
    v.undo = 2;                           /* undone: only a redo */
    again(&v, SLD_VALS);
    CHECK(has(LS_SUB_Y, LS_SUB_X, "EVERY STEP "));
    v.undo = 0;
    v.flags = SLS_F_PLAYING;
    v.trk[0].pos = 3;
    again(&v, SLD_HEAD | SLD_POS);
    CHECK(has(LS_SUB_Y, LS_SUB_X, "AS IT PLAYS "));
    CHECK(has(0, LS_BARBEAT_X, "1.1") && has(0, LS_BPM_X, "92 BPM"));
    CHECK(has(LS_TRACK_Y, LS_TRACK_X, "TRACK") && has(LS_TRACK_Y, LS_TTILE_X + 1, "1"));
    CHECK(host_pal[LS_TRACK_Y][LS_TTILE_X] == PAL_INV_T(0) && host_pal[0][LS_TITLE_X] == PAL_RED);
}

/* 1 and 0 go to main (it changes the octave); a held key keeps its mark, and its up at the new octave lets it go */
static void test_octave_keeps_marks(void)
{
    sl_view_t v = erasev(0);

    show(&v);
    hold(KC_X, 1);
    key(&v, ACT_PIANO, 50);
    CHECK(key(&v, ACT_OCT_UP, 1) == 0 && key(&v, ACT_OCT_DN, -1) == 0 && n_ops == 0);
    kbd_base = 60;
    again(&v, 0);
    CHECK(box_pal(WX(1), LE_WROW_Y(0), LE_WKEY_W, LE_KEY_H, PE_HELD));
    hold(KC_X, 0);
    CHECK(key(&v, ACT_PIANO, 62 | 0x80) == 1 && n_ops == 0);
    again(&v, 0);
    CHECK(!box_pal(WX(1), LE_WROW_Y(0), LE_WKEY_W, LE_KEY_H, PE_HELD));
}

/* A key whose up code was lost: its mark goes at the next key, or the next frame of the row; nothing is sent */
static void test_lost_up_healed(void)
{
    sl_view_t v = erasev(0), d = erasev(DRUMS);

    show(&v);
    hold(KC_X, 1);
    key(&v, ACT_PIANO, 50);
    hold(KC_X, 0);                        /* let go, its up code lost */
    CHECK(key(&v, ACT_DIAL_NEXT, 0) == 1 && n_ops == 0);
    again(&v, 0);
    CHECK(!box_pal(WX(1), LE_WROW_Y(0), LE_WKEY_W, LE_KEY_H, PE_HELD));
    /* the frame of the row heals it too */
    hold(KC_7, 1);
    key(&v, ACT_PIANO, 70);
    memcpy(&app_view, &v, sizeof v);
    memcpy(&app_vals, &vl, sizeof vl);
    app_link.send = fake_send;
    app_link.pat_ok = 0x0F;
    kbd_track = 0;
    erase_tab_draw(&app_view, 0, 0);
    CHECK(box_pal(BX(6), LE_BROW_Y(1), LE_BKEY_W, LE_KEY_H, PE_HELD));   /* 7 still held */
    hold(KC_7, 0);
    erase_tab_draw(&app_view, 0, 0);
    CHECK(!box_pal(BX(6), LE_BROW_Y(1), LE_BKEY_W, LE_KEY_H, PE_HELD) && n_ops == 0);
    /* a pad */
    show(&d);
    hold(KC_V, 1);
    key(&d, ACT_TILE, 15);
    hold(KC_V, 0);
    hold(KC_A, 1);
    key(&d, ACT_TILE, 8);
    again(&d, 0);
    CHECK(!box_pal(PX(15), PY(15), LE_PAD_W, LE_KEY_H, PE_HELD) && box_pal(PX(8), PY(8), LE_PAD_W, LE_KEY_H, PE_HELD));
    CHECK(n_ops == 0);
}

/* S+E opens it over the screen before and closes it again (BREAK too); over STEPS it takes the origin of STEPS
 * (the layers replace each other); another track forgets the held keys */
static void test_open_close(void)
{
    sl_view_t v = erasev(0);

    show(&v);
    app_screen = SCREEN_NOTES;
    erase_open();
    CHECK(app_screen == SCREEN_ERASE && steps_from == SCREEN_NOTES);
    hold(KC_Z, 1);
    key(&v, ACT_PIANO, 48);
    CHECK(key(&v, ACT_LAYER, LET_E) == 1 && app_screen == SCREEN_NOTES);
    erase_open();
    CHECK(key(&v, ACT_HOME, 0) == 1 && app_screen == SCREEN_NOTES);
    steps_from = SCREEN_DRUMS;            /* STEPS, opened over DRUMS */
    app_screen = SCREEN_STEPS;
    erase_open();
    CHECK(key(&v, ACT_HOME, 0) == 1 && app_screen == SCREEN_DRUMS);
    /* opened again: no key marked; an up of a key held before does nothing */
    erase_open();
    n_ops = 0;
    hold(KC_Z, 0);
    CHECK(key(&v, ACT_PIANO, 48 | 0x80) == 1 && n_ops == 0);
    /* another track: the held keys forgotten */
    hold(KC_X, 1);
    key(&v, ACT_PIANO, 50);
    CHECK(erase_key(act(ACT_DIAL_NEXT, 0), &v, &vl, 1, fake_send) == 1 && n_ops == 0);
    again(&v, 0);
    CHECK(!box_pal(WX(1), LE_WROW_Y(0), LE_WKEY_W, LE_KEY_H, PE_HELD));
    hold(KC_X, 0);
}

/* A track change between synth and drums: the key area cleared once and drawn for the new kind */
static void test_track_kind_follows(void)
{
    sl_view_t v = erasev(0), d = erasev(DRUMS);

    show(&v);
    memset(&erase_work, 0, sizeof erase_work);
    d.trk[0] = v.trk[0];
    erase_draw(&d, &vl, SLD_HEAD | SLD_VALS, 0, 0x0F);
    CHECK(erase_work.areas == 1 && erase_work.tiles == 16);
    CHECK(has(PY(0) + LE_LET_DY, PX(0) + 3, "KICK") && !has(LE_BROW_Y(1), LE_ROWLBL_X, "UPPER"));
    CHECK(has(LS_TRACK_Y, LS_TTILE_X + 1, "4") && host_pal[LS_TRACK_Y][LS_TTILE_X] == PAL_INV_T(3));
    /* and back: the piano, no pad left */
    memset(&erase_work, 0, sizeof erase_work);
    erase_draw(&v, &vl, SLD_HEAD | SLD_VALS, 0, 0x0F);
    CHECK(erase_work.areas == 1 && erase_work.tiles == ERASE_NKEYS);
    CHECK(!has(PY(0) + LE_LET_DY, PX(0) + 3, "KICK") && has(LE_WROW_Y(0) + LE_NOTE_DY, WX(0) + 1, "C3"));
    CHECK(host_ch[LE_PANEL_Y(5)][LE_PRULE_X] == 0 && !has(LE_PANEL_Y(7), LE_PANEL_X, "5-8"));
    /* another synth track: no clear, the tiles drawn again (each writes only what changed) */
    v.sel = 1;
    memset(&erase_work, 0, sizeof erase_work);
    erase_draw(&v, &vl, SLD_HEAD | SLD_VALS, 0, 0x0F);
    CHECK(erase_work.areas == 0 && erase_work.tiles == ERASE_NKEYS);
}

/* O1: a playhead step writes bar.beat only; nothing new writes nothing */
static void test_partial_redraws(void)
{
    sl_view_t v = erasev(0);

    show(&v);
    v.flags = SLS_F_PLAYING;
    v.trk[0].pos = 0;
    again(&v, SLD_HEAD | SLD_POS);
    v.trk[0].pos = 1;
    host_cells = 0;
    memset(&erase_work, 0, sizeof erase_work);
    again(&v, SLD_POS);
    CHECK(host_cells <= 4 && erase_work.tiles == 0);
    host_cells = 0;
    again(&v, 0);
    CHECK(host_cells == 0);
    /* the frame walks: the two frames and the two values */
    vl.sel = 1;
    host_cells = 0;
    again(&v, 0);
    CHECK(host_cells > 0 && host_cells <= 2 * (2 * 14 + 2 * 4) + 24);
}

static void test_switch_and_leave(void)
{
    sl_view_t v = erasev(0);
    uint8_t x, y, n = 0;

    scr_init();
    for (y = 0; y < SCR_H; y++)
        memset(host_ch[y], 0x21, SCR_W);       /* the screen before */
    host_cells = 0;
    memset(&vl, 0, sizeof vl);
    app_screen = SCREEN_TRACKS;
    erase_open();
    erase_draw(&v, &vl, SLD_ALL, 1, 0x0F);
    CHECK(host_styles != scr_styles_m2 && host_styles_cells == SCR_W * SCR_H);
    CHECK(host_styles[PE_HELD].bg == C_RED && host_styles[PE_HELD].ink == C_BLACK);
    CHECK(host_styles[PE_OFF].bg == C_G1 && host_styles[PE_ON].ink == C_WHITE && host_styles[PE_KEY].ink == C_G3 && host_styles[PE_BKEY].ink == C_G3);
    erase_status("NO PI");
    CHECK(has(LE_HELP_Y, 1, "NO PI"));
    erase_status(0);
    CHECK(has(LE_HELP_Y, 1, "HOLD A KEY: ERASE ITS NOTE"));
    erase_help("ERASED");
    CHECK(has(LE_HELP_Y, 1, "ERASED") && host_pal[LE_HELP_Y][1] == PAL_MSG);
    erase_leave();
    CHECK(host_styles == scr_styles_m2);
    for (y = 0; y < SCR_H; y++)
        for (x = 0; x < SCR_W; x++)
            n += host_ch[y][x] != 0;
    CHECK(n == 0);
    /* gone: a message does not draw over the next screen */
    erase_help("ERASED");
    CHECK(!has(LE_HELP_Y, 1, "ERASED"));
    erase_help(0);
}

/* No state yet: the keys of kbd_track unmarked, the labels and help */
static void test_no_state(void)
{
    scr_init();
    memset(&vl, 0, sizeof vl);
    kbd_track = DRUMS;
    erase_open();
    erase_draw(0, &vl, 0, 1, 0);
    CHECK(has(PY(0) + LE_LET_DY, PX(0) + 3, "KICK") && has(LE_HELP_Y, 1, "HOLD A PAD: ERASE ITS SOUND"));
    CHECK(has(LS_DLABEL_Y, LS_DIAL_CX(0) - 2, "SHIFT") && host_ch[LS_DFRAME_Y0][LS_DIAL_CX(0) - 7] == TL_FRAME_TL);
    CHECK(has(0, LS_BARBEAT_X, "LOOP"));
    erase_leave();
    kbd_track = 0;
}

/* The work of a full draw, busy and playing (the KS3 time is estimated from it in task-16-report.md) */
static void test_full_draw_work(void)
{
    sl_view_t v = erasev(0);
    uint8_t j;

    v.trk[0].slen = 64;
    for (j = 0; j < 64; j++)
        note(0, j, (uint8_t)(48 + (j % 24)));
    v.flags = SLS_F_PLAYING;
    v.trk[0].pos = 9;
    v.undo = 1;
    scr_init();
    memset(&vl, 0, sizeof vl);
    kbd_track = 0;
    erase_open();
    memset(&erase_work, 0, sizeof erase_work);
    host_calls = host_cells = 0;
    erase_draw(&v, &vl, SLD_ALL, 1, 0x0F);
    CHECK(erase_work.fulls == 1 && erase_work.tiles == ERASE_NKEYS && erase_work.areas == 0);
    CHECK(host_calls <= 170);             /* measured 146 and 3,587 (the clear 2,560 of them), + 15 % */
    CHECK(host_cells <= 4100);
    CHECK(ET_END <= 256);
    CHECK(!erase_work.over);
    erase_leave();
}

int main(void)
{
    RUN(test_piano_tiles_letters_notes);
    RUN(test_pattern_note_marked);
    RUN(test_held_red);
    RUN(test_drum_pads_named);
    RUN(test_drum_mute_off);
    RUN(test_erase_sends_no_command);
    RUN(test_dials_send);
    RUN(test_transp_blank_on_drums);
    RUN(test_undo_sub_line);
    RUN(test_octave_keeps_marks);
    RUN(test_lost_up_healed);
    RUN(test_open_close);
    RUN(test_track_kind_follows);
    RUN(test_partial_redraws);
    RUN(test_switch_and_leave);
    RUN(test_no_state);
    RUN(test_full_draw_work);
    T_DONE();
}
