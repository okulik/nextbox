/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of notes.c (SEQ NOTES and PATTERN, spec 10.8) through the host screen (scr_host.c): the roll, the
 * values, the sheet and PATTERN from the state and the pattern copy PAT(sel), at the cells of layout.h (LN_*); its
 * keys; its tiles within the budget; that a small change writes only the cells that changed (O1); and the work of
 * a full draw. Built with vals.c, names.c and shared.c. */
#include <stdint.h>
#include <string.h>
#include "t.h"
#include "scr_host.h"
#include "kbd.h"
#include "../notes.h"
#include "../cards.h"
#include "../layout.h"
#include "../shared.h"
#include "../applink.h"
#include "../screens.h"
#include "../../proto/sloop_cmd.h"
#include "../../proto/sloop_pattern.h"
#include "sloop_ids.h"

/* What kbd.asm owns on the Next */
volatile uint8_t kbd_st[2 * KBD_ROWS];
uint8_t kbd_track, kbd_base = 48;
/* What main.c owns on the Next (screens.h): what the adapters of notes.c read */
sl_view_t app_view;
vals_t app_vals;
al_t app_link;
uint8_t app_screen;                   /* cards.c in the app */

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

/* SEQ NOTES applied on synth track trk of length len, stopped, the cursor on step 0 (empty), an empty copy */
static sl_view_t notesv(uint8_t trk, int16_t len)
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
    v.trk[3].engine = SLS_ENGINE_DRUMS;
    v.trk[trk].slen = len;
    v.sel = trk;
    v.view = SLV_NOTES;
    v.held_step = 0xFF;
    v.vals[9] = len;                  /* PATTERN: LEN, DIV 1/16, SWG 50, GATE 64 (50 %) */
    v.vals[10] = 2;
    v.vals[11] = 50;
    v.vals[12] = 64;
    strcpy(v.txt[0], "--");
    strcpy(v.txt[1], "1/16");
    memset(PAT(trk), 0, SLP_IMAGE_MAX);
    PAT(trk)[SLP_TRACK] = trk;
    PAT(trk)[SLP_LEN] = (uint8_t)len;
    PAT(trk)[SLP_LASTNOTE] = 60;
    for (k = 0; k < SLP_NLOCK; k++)
        PAT(trk)[SLP_LOCKS + 4 * k] = SLP_LOCK_FREE;
    return v;
}

static uint8_t *step(uint8_t trk, uint8_t j)
{
    return PAT(trk) + SLP_STEPS + SLP_STEP_LEN * j;
}

/* Note n at step j (a chord: the next free slot) at level lv, then len - 1 TIE steps */
static void note(uint8_t trk, uint8_t j, uint8_t n, uint8_t lv, uint8_t len)
{
    uint8_t *s = step(trk, j), k = s[SLP_S_N];

    s[SLP_S_NOTE + k] = n;
    s[SLP_S_N] = (uint8_t)(k + 1);
    s[SLP_S_TIME] = SLP_ST_NOTE;
    s[SLP_S_VEL] = 100;
    s[SLP_S_LVL] |= (uint8_t)(lv << (2 * k));
    for (k = 1; k < len; k++)
        step(trk, (uint8_t)(j + k))[SLP_S_TIME] = SLP_ST_TIE;
}

/* The note under edit: step cur, pitch p (its name nm), len steps, force f; p 0: an empty step */
static void cursor(sl_view_t *v, uint8_t cur, uint8_t p, const char *nm, uint8_t len, uint8_t f)
{
    v->vals[0] = cur;
    v->vals[1] = 0;
    v->vals[2] = p ? 1 : 0;
    v->vals[3] = p;
    v->vals[4] = p ? len : 0;
    v->vals[5] = p ? f : 0;
    strcpy(v->txt[0], p ? nm : "--");
}

static vals_t vl;

/* A full draw of NOTES, on the screen as it is */
static void draw_all(const sl_view_t *v)
{
    memset(&vl, 0, sizeof vl);
    app_screen = SCREEN_TRACKS;
    notes_open();
    n_ops = 0;
    notes_draw(v, &vl, SLD_ALL, 1, 0x0F);
}

static void show(const sl_view_t *v)
{
    scr_init();
    draw_all(v);
}

static void again(const sl_view_t *v, sl_diff_t diff)
{
    notes_draw(v, &vl, diff, 0, 0x0F);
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
    return notes_key(act(k, a), &vl, 1, fake_send);
}

/* The roll cell of pitch p at view column c, and which half (0 upper, 1 lower) holds p */
static uint8_t prow(uint8_t p)
{
    return (uint8_t)(LN_ROLL_Y + ((notes_lo + 29 - p) >> 1));
}

static uint8_t phalf(uint8_t p)
{
    return (uint8_t)((notes_lo + 29 - p) & 1);
}

static uint8_t rtile(uint8_t p, uint8_t c)
{
    return host_ch[prow(p)][LN_ROLL_X + c];
}

static uint8_t rpal(uint8_t p, uint8_t c)
{
    return host_pal[prow(p)][LN_ROLL_X + c];
}

/* The tile of shape s for pitch p (in its half, the other empty) */
static uint8_t shape(uint8_t p, uint8_t s)
{
    return phalf(p) ? NT_BOT(s) : NT_TOP(s);
}

/* Pixel (x, y) of tile t as defined by the screen */
static uint8_t pix(uint8_t t, uint8_t x, uint8_t y)
{
    uint8_t b = host_tdef[t][y * 4 + (x >> 1)];

    return (x & 1) ? (b & 0x0F) : (uint8_t)(b >> 4);
}

/* ---- the roll ---- */

/* All 64 steps across: a note on step 0 in the first column, one on step 63 in the last (spec 10.8, row 58) */
static void test_roll_64_steps(void)
{
    sl_view_t v = notesv(1, 64);
    uint8_t c, n = 0;

    note(1, 0, 60, SLP_LV_NORM, 1);
    note(1, 63, 62, SLP_LV_NORM, 1);
    cursor(&v, 0, 60, "C4", 1, 2);
    show(&v);
    CHECK(notes_lo <= 60 && notes_lo + 29 >= 62 && (notes_lo & 1) == 0);
    CHECK(rtile(62, 63) == shape(62, NH_FS));
    CHECK(rtile(62, 62) != shape(62, NH_FS) && rtile(62, 62) != shape(62, NH_FB));
    for (c = 0; c < 63; c++)
        n += rtile(62, c) >= NT_TOP(1) && rtile(62, c) < NT_DUAL(0, 0);
    CHECK(n == 0);                            /* only the note on step 63 in that half */
    CHECK(has(LN_RANGE_Y, LN_ROLL_X, "1-64"));
    CHECK(has(LN_RANGE_Y, LN_ROLL_X + 64 - 7, "ZOOM 64"));
    CHECK(!notes_work.over);
}

/* The C rows: the C named in the gutter (G3), the C rule under it (the style NS_R1, ART_MID G2) */
static void test_c_rows_named(void)
{
    sl_view_t v = notesv(1, 64);
    uint8_t y, n = 0;

    cursor(&v, 0, 60, "C4", 1, 2);
    note(1, 0, 60, SLP_LV_NORM, 1);
    show(&v);
    CHECK(phalf(60) == 1);                    /* a roll starts on an even pitch: C is a lower half */
    CHECK(has(prow(60), LN_GUTTER_X, "C4"));
    CHECK(host_pal[prow(60)][LN_GUTTER_X] == PAL_G3);
    CHECK(rpal(60, 5) == NS_R1 && host_styles[NS_R1].mid == C_G2);
    CHECK(has(prow(48), LN_GUTTER_X, "C3") || notes_lo > 48);
    for (y = LN_ROLL_Y; y < LN_ROLL_Y + LN_ROLL_H; y++)
        n += host_row(y)[LN_GUTTER_X] == 'C';
    CHECK(n == 2 || n == 3);                  /* 30 semitones: two or three Cs */
    /* the empty cells of the roll: rows 0..3 index 0, 4..6 index 1, row 7 ART_MID */
    CHECK(rtile(60, 5) == NT_E(0));
    CHECK(pix(NT_E(0), 3, 2) == ART_BG && pix(NT_E(0), 3, 5) == ART_INK && pix(NT_E(0), 3, 7) == ART_MID);
}

/* The black-key rows are shaded (G1), the white ones black */
static void test_black_rows_shaded(void)
{
    sl_view_t v = notesv(1, 64);

    cursor(&v, 0, 60, "C4", 1, 2);
    show(&v);
    /* C# over C: the upper half G1; F over E: both black; G over F#: the lower half G1 */
    CHECK(rpal(61, 9) == NS_R1 && host_styles[NS_R1].bg == C_G1 && host_styles[NS_R1].ink == C_BLACK);
    CHECK(rpal(63, 9) == NS_R2 && host_styles[NS_R2].bg == C_G1 && host_styles[NS_R2].mid == C_BLACK);
    CHECK(rpal(65, 9) == NS_R3 && host_styles[NS_R3].bg == C_BLACK && host_styles[NS_R3].ink == C_BLACK);
    CHECK(rpal(67, 9) == NS_R4 && host_styles[NS_R4].bg == C_BLACK && host_styles[NS_R4].ink == C_G1);
    CHECK(rpal(69, 9) == NS_R4 && rpal(71, 9) == NS_R4);
    /* the note colours: the track colour and its dim shade */
    CHECK(host_styles[NS_R3].full == C_T2 && host_styles[NS_R3].dim == C_T2_DIM);
    /* beat lines every 4 steps, brighter every 16 */
    CHECK(rtile(65, 0) == NT_E(2) && rtile(65, 4) == NT_E(1) && rtile(65, 16) == NT_E(2) && rtile(65, 5) == NT_E(0));
    CHECK(pix(NT_E(1), 0, 2) == ART_G2 && pix(NT_E(2), 0, 6) == ART_G3 && pix(NT_E(1), 1, 2) == ART_BG);
}

/* The note under edit: outlined in white (the W shapes, from its first cell to its last), its name above it */
static void test_cursor_outline_and_name(void)
{
    sl_view_t v = notesv(1, 64);

    note(1, 9, 58, SLP_LV_NORM, 4);
    note(1, 21, 58, SLP_LV_NORM, 1);
    cursor(&v, 9, 58, "A#3", 4, 2);
    show(&v);
    CHECK(rtile(58, 9) == shape(58, NH_WS) && rtile(58, 10) == shape(58, NH_WB));
    CHECK(rtile(58, 11) == shape(58, NH_WB) && rtile(58, 12) == shape(58, NH_WE));
    CHECK(rtile(58, 21) == shape(58, NH_FS));   /* another note on that pitch: solid */
    CHECK(has(prow(58) - 1, LN_ROLL_X + 9, "A#3"));
    CHECK(host_pal[prow(58) - 1][LN_ROLL_X + 9] == PAL_WHITE);
    /* the W outline is white, hollow: the top and bottom rows of the bar, the left edge in its first cell */
    CHECK(pix(NT_TOP(NH_WS), 1, 0) == ART_WHITE && pix(NT_TOP(NH_WS), 4, 1) == ART_BG);
    CHECK(pix(NT_TOP(NH_WS), 1, 1) == ART_WHITE && pix(NT_TOP(NH_WE), 7, 1) == ART_WHITE);
    CHECK(pix(NT_BOT(NH_WB), 3, 4) == ART_WHITE && pix(NT_BOT(NH_WB), 3, 6) == ART_WHITE);
    /* moved to the other note: the first one solid again, the name with it */
    cursor(&v, 21, 58, "A#3", 1, 2);
    again(&v, SLD_VALS);
    CHECK(rtile(58, 9) == shape(58, NH_FS) && rtile(58, 10) == shape(58, NH_FB) && rtile(58, 21) == shape(58, NH_W1));
    CHECK(!has(prow(58) - 1, LN_ROLL_X + 9, "A#3") && has(prow(58) - 1, LN_ROLL_X + 21, "A#3"));
    /* an empty step: the outline where the note played last would go, no name */
    cursor(&v, 30, 0, 0, 0, 0);
    again(&v, SLD_VALS);
    CHECK(rtile(60, 30) == shape(60, NH_W1));
    CHECK(!has(prow(58) - 1, LN_ROLL_X + 21, "A#3"));
}

/* The view follows the pitch under edit: 20 semitones above it, it moves (by whole rows) to take it in */
static void test_scroll_follows_pitch(void)
{
    sl_view_t v = notesv(1, 64);
    uint8_t lo;

    note(1, 0, 60, SLP_LV_NORM, 1);
    note(1, 5, 95, SLP_LV_NORM, 1);
    cursor(&v, 0, 60, "C4", 1, 2);
    show(&v);
    lo = notes_lo;
    CHECK(lo <= 60 && 60 <= lo + 29 && lo + 29 < 95);
    memset(&notes_work, 0, sizeof notes_work);
    CHECK(lo + 29 + 20 == 95);
    cursor(&v, 5, 95, "B6", 1, 2);
    again(&v, SLD_VALS | SLD_PAT(1));
    CHECK(notes_lo > lo && (notes_lo & 1) == 0 && notes_lo + 29 >= 95);
    CHECK(rtile(95, 5) == shape(95, NH_W1));
    CHECK(notes_work.fulls == 0 && notes_work.rolls == 1);   /* the roll, not the screen */
    /* the gutter moved with it */
    CHECK(has(prow(84), LN_GUTTER_X, "C6") || notes_lo > 84);
    /* the top of the range: never past 127 */
    cursor(&v, 5, 127, "G9", 1, 2);
    again(&v, SLD_VALS);
    CHECK(notes_lo == 98);
}

/* Comma and full stop zoom 64, 32, 16, 8 steps across; the view holds the step under edit */
static void test_zoom_16(void)
{
    sl_view_t v = notesv(1, 64);

    note(1, 37, 60, SLP_LV_NORM, 1);
    cursor(&v, 37, 60, "C4", 1, 2);
    show(&v);
    CHECK(notes_zoom == 0 && rtile(60, 37) == shape(60, NH_W1));
    CHECK(key(ACT_SOUND, 1) == 1 && n_ops == 0);   /* full stop: no sound change */
    again(&v, 0);
    CHECK(notes_zoom == 1);                         /* 32: steps 33..64, 2 cells each */
    CHECK(rtile(60, 10) == shape(60, NH_WS) && rtile(60, 11) == shape(60, NH_WE));
    key(ACT_SOUND, 1);
    again(&v, 0);
    CHECK(notes_zoom == 2);                         /* 16: steps 33..48, 4 cells each */
    CHECK(has(LN_RANGE_Y, LN_ROLL_X, "33-48") && has(LN_RANGE_Y, LN_ROLL_X + 64 - 7, "ZOOM 16"));
    CHECK(rtile(60, 20) == shape(60, NH_WS) && rtile(60, 21) == shape(60, NH_WB));
    CHECK(rtile(60, 22) == shape(60, NH_WB) && rtile(60, 23) == shape(60, NH_WE));
    CHECK(rtile(62, 0) == NT_E(2) && rtile(62, 1) == NT_E(0) && rtile(62, 4) == NT_E(0) && rtile(62, 16) == NT_E(1));
    key(ACT_SOUND, 1);
    key(ACT_SOUND, 1);
    again(&v, 0);
    CHECK(notes_zoom == 3 && has(LN_RANGE_Y, LN_ROLL_X, "33-40"));   /* 8 at most */
    key(ACT_SOUND, -1);
    again(&v, 0);
    CHECK(notes_zoom == 2);
    /* a 16-step pattern fills the roll at zoom 64 (graph_roll: no more steps across than the length) */
    v = notesv(1, 16);
    note(1, 15, 60, SLP_LV_NORM, 1);
    cursor(&v, 0, 60, "C4", 1, 2);
    show(&v);
    CHECK(rtile(60, 60) == shape(60, NH_FS) && has(LN_RANGE_Y, LN_ROLL_X + 64 - 7, "ZOOM 16"));
}

/* The force as the fill: GHOST dim, SOFT hollow, NORM and HARD solid, ACC a white cap, SLIDE a stub */
static void test_force_fills(void)
{
    sl_view_t v = notesv(1, 64);

    note(1, 0, 60, SLP_LV_GHOST, 2);
    note(1, 4, 60, SLP_LV_SOFT, 2);
    note(1, 8, 60, SLP_LV_HARD, 1);
    note(1, 12, 60, SLP_LV_NORM, 2);
    step(1, 12)[SLP_S_FLAGS] = SLP_SF_ACCENT | SLP_SF_SLIDE;
    cursor(&v, 30, 0, 0, 0, 0);
    show(&v);
    CHECK(rtile(60, 0) == NT_BEAT(1, 2, 1) && rtile(60, 1) == shape(60, NH_GB));
    CHECK(pix(shape(60, NH_GB), 3, 5) == ART_DIM && pix(shape(60, NH_GS), 0, 5) == ART_INK);
    CHECK(rtile(60, 4) == NT_BEAT(1, 1, 2) && rtile(60, 5) == shape(60, NH_SE));   /* SOFT on a beat */
    CHECK(pix(shape(60, NH_SE), 3, 4) == ART_FULL && pix(shape(60, NH_SE), 3, 5) == ART_INK);
    CHECK(rtile(60, 8) == NT_BEAT(1, 1, 0) && pix(NT_BEAT(1, 1, 0), 0, 5) == ART_G2);   /* HARD solid */
    CHECK(pix(NT_BEAT(1, 1, 0), 3, 5) == ART_FULL);
    CHECK(rtile(60, 12) == NT_BEAT(1, 1, 4) && rtile(60, 13) == shape(60, NH_FB));       /* ACC */
    CHECK(pix(shape(60, NH_AS), 1, 5) == ART_WHITE && pix(shape(60, NH_AS), 5, 5) == ART_FULL);
    CHECK(rtile(60, 14) == shape(60, NH_ST) && pix(shape(60, NH_ST), 2, 5) == ART_FULL);  /* the SLIDE stub */
    /* a second note a semitone over in the same steps: both halves solid */
    note(1, 0, 61, SLP_LV_NORM, 2);
    again(&v, SLD_PAT(1));
    CHECK(rtile(60, 0) == NT_DUAL(0, 0) && rtile(60, 1) == NT_DUAL(1, 1));
}

/* ---- the values and the sheet ---- */

static void test_values_and_sheet(void)
{
    sl_view_t v = notesv(1, 64);

    note(1, 8, 58, SLP_LV_NORM, 4);
    note(1, 8, 62, SLP_LV_NORM, 4);
    cursor(&v, 8, 58, "A#3", 4, 2);
    v.vals[2] = 2;
    v.vals[7] = 3;
    v.vals[8] = 2;
    show(&v);
    CHECK(has(LN_LABEL_Y, LN_TITLE_X, "NOTES"));
    CHECK(has(LN_LABEL_Y, LN_VAL_X(0) + 1, "NOTE") && host_pal[LN_LABEL_Y][LN_VAL_X(0) + 1] == PAL_T1);
    CHECK(has(LN_VALUE_Y, LN_VAL_X(0) + 1, "9/64"));
    CHECK(has(LN_LABEL_Y, LN_VAL_X(1) + 1, "PITCH") && host_pal[LN_LABEL_Y][LN_VAL_X(1) + 1] == PAL_T2);
    CHECK(has(LN_VALUE_Y, LN_VAL_X(1) + 1, "A#3 1/2"));
    CHECK(has(LN_VALUE_Y, LN_VAL_X(2) + 1, "4 STEP") && has(LN_VALUE_Y, LN_VAL_X(3) + 1, "NORM"));
    /* the frame on NOTE, white, on the box edge */
    CHECK(host_ch[LN_BOX_Y0][LN_VAL_X(0)] == TL_FRAME_TL && host_ch[LN_VFRAME_Y1][LN_VAL_X(0)] == TL_FRAME_BL);
    CHECK(host_pal[LN_VALUE_Y][LN_VAL_X(0) + 1] == PAL_WHITE && host_pal[LN_VALUE_Y][LN_VAL_X(1) + 1] == PAL_G4);
    CHECK(host_ch[LN_BOX_Y0][LN_VAL_X(1) + 2] == (uint8_t)(NT_BOX + 4));
    /* the sheet */
    CHECK(has(LN_SFRAME_Y(0) + 1, LN_SHEET_X + 1, "SLIDE") && has(LN_SFRAME_Y(0) + 2, LN_SHEET_X + 1, "OFF"));
    CHECK(has(LN_SFRAME_Y(1) + 2, LN_SHEET_X + 1, "+3") && has(LN_SFRAME_Y(2) + 2, LN_SHEET_X + 1, "NO FILL"));
    CHECK(has(LN_SFRAME_Y(3) + 1, LN_SHEET_X + 1, "MOVE") && has(LN_SFRAME_Y(5) + 1, LN_SHEET_X + 1, "DELETE"));
    /* PATTERN */
    CHECK(has(LN_PLABEL_Y, LN_PVAL_X(0) + 1, "LEN") && has(LN_PVALUE_Y, LN_PVAL_X(0) + 1, "64"));
    CHECK(has(LN_PVALUE_Y, LN_PVAL_X(1) + 1, "1/16") && has(LN_PVALUE_Y, LN_PVAL_X(2) + 1, "50%"));
    CHECK(has(LN_PVALUE_Y, LN_PVAL_X(3) + 1, "50%"));
    /* the frame walks NOTES, the sheet, then PATTERN; on the sheet and back */
    key(ACT_DIAL_NEXT, 0);
    key(ACT_DIAL_NEXT, 0);
    key(ACT_DIAL_NEXT, 0);
    key(ACT_DIAL_NEXT, 0);
    again(&v, 0);
    CHECK(vl.sel == NV_SLIDE && host_ch[LN_SFRAME_Y(0)][LN_SHEET_X] == TL_FRAME_TL);
    CHECK(host_ch[LN_BOX_Y0][LN_VAL_X(0)] == (uint8_t)(NT_BOX + 4) && host_pal[LN_BOX_Y0][LN_VAL_X(0)] == PAL_G3);
    CHECK(host_pal[LN_SFRAME_Y(0) + 2][LN_SHEET_X + 1] == PAL_WHITE);
    /* the empty step: PITCH, LEN and FORCE -- */
    cursor(&v, 9, 0, 0, 0, 0);
    again(&v, SLD_VALS);
    CHECK(has(LN_VALUE_Y, LN_VAL_X(1) + 1, "--  ") && has(LN_VALUE_Y, LN_VAL_X(3) + 1, "--  "));
    CHECK(!notes_work.over);
}

/* The keys: the values send through vals (one command a frame), MOVE one each key by the sign */
static void test_value_keys(void)
{
    sl_view_t v = notesv(1, 64);

    cursor(&v, 0, 60, "C4", 1, 2);
    show(&v);
    key(ACT_DIAL_NEXT, 0);                    /* PITCH */
    key(ACT_DIAL_CHANGE, 1);
    key(ACT_DIAL_CHANGE, 1);
    CHECK(n_ops == 0 && vl.pend == 2 && vl.pid == SLE_N_PITCH && vl.pkind == VK_EDIT);
    vals_flush(&vl, 1, fake_send);
    CHECK(n_ops == 1 && ops[0] == SLC_EDIT && args[0][0] == SLE_N_PITCH && args[0][2] == 2);
    vl.sel = NV_MOVE;
    n_ops = 0;
    key(ACT_DIAL_CHANGE, -10);
    CHECK(n_ops == 1 && ops[0] == SLC_EDIT && args[0][0] == SLE_N_MOVE && (int8_t)args[0][2] == -1);
    vl.sel = NV_PLEN;
    n_ops = 0;
    key(ACT_DIAL_CHANGE, 1);
    vals_flush(&vl, 1, fake_send);
    CHECK(n_ops == 1 && ops[0] == SLC_PARAM && args[0][0] == 1 && args[0][1] == SL_P_SLEN);
    /* BREAK: TRACKS */
    CHECK(key(ACT_HOME, 0) == 1 && app_screen == SCREEN_TRACKS);
    app_screen = SCREEN_NOTES;
    /* 1, 0, Space, Enter, EDIT: main */
    CHECK(key(ACT_OCT_UP, 0) == 0 && key(ACT_PLAY, 0) == 0 && key(ACT_UNDO, 0) == 0);
}

/* COPY (and DELETE) need RIGHT again: the first shows AGAIN: COPY and sends nothing, the second sends SLE_N_COPY;
 * any other key between disarms */
static void test_copy_needs_again(void)
{
    sl_view_t v = notesv(1, 64);

    cursor(&v, 0, 60, "C4", 1, 2);
    show(&v);
    vl.sel = NV_COPY;
    key(ACT_DIAL_CHANGE, 1);
    again(&v, 0);
    CHECK(n_ops == 0 && notes_arm == NV_COPY && has(0, 1, "AGAIN: COPY"));
    key(ACT_DIAL_CHANGE, 1);
    CHECK(n_ops == 1 && ops[0] == SLC_EDIT && args[0][0] == SLE_N_COPY && notes_arm == 0);
    /* another key disarms */
    n_ops = 0;
    key(ACT_DIAL_CHANGE, 1);
    key(ACT_DIAL_PREV, 0);
    key(ACT_DIAL_NEXT, 0);
    key(ACT_DIAL_CHANGE, 1);
    CHECK(n_ops == 0 && notes_arm == NV_COPY);
    /* DELETE the same */
    vl.sel = NV_DELETE;
    key(ACT_DIAL_CHANGE, 1);
    again(&v, 0);
    CHECK(n_ops == 0 && has(0, 1, "AGAIN: DELETE"));
    key(ACT_DIAL_CHANGE, 1);
    CHECK(n_ops == 1 && args[0][0] == SLE_N_DELETE);
    /* the auto-repeat of RIGHT neither arms nor acts (the adapter of the row) */
    vl.sel = NV_COPY;
    notes_arm = 0;
    n_ops = 0;
    memcpy(&app_vals, &vl, sizeof vl);
    app_link.send = fake_send;
    CHECK(notes_tab_key(act(ACT_DIAL_CHANGE, 1), 1) == 1 && notes_arm == 0 && n_ops == 0);
}

/* C+S on a synth track opens NOTES (SCREEN_NOTES is SLV_NOTES, which main sends); C+S again moves the frame to
 * PATTERN, then shows NOT YET (SONG) */
static void test_cs_cycle(void)
{
    sl_view_t v = notesv(1, 64);

    scr_init();
    memset(&vl, 0, sizeof vl);
    app_screen = SCREEN_TRACKS;
    notes_zoom = 2;
    notes_open();                         /* main, on C+S (ACT_PAGES LET_S) */
    CHECK(app_screen == SCREEN_NOTES && SCREEN_NOTES == SLV_NOTES && notes_zoom == 0);
    notes_draw(&v, &vl, SLD_ALL, 1, 0x0F);
    CHECK(vl.sel == NV_NOTE);
    CHECK(key(ACT_PAGES, LET_S) == 1);
    again(&v, 0);
    CHECK(vl.sel == NV_PLEN && host_ch[LN_PBOX_Y0][LN_PVAL_X(0)] == TL_FRAME_TL);
    CHECK(has(SCR_H - 1, LC_FPAGE_X, "SEQ  2 PAGES  PATTERN"));
    CHECK(key(ACT_PAGES, LET_S) == 1);
    again(&v, 0);
    CHECK(vl.sel == NV_PLEN && has(0, 1, "NOT YET") && app_screen == SCREEN_NOTES);
    /* C+G on NOTES: not taken, so main opens GLO (pages_go, in SB_PAGES) */
    CHECK(key(ACT_PAGES, LET_G) == 0 && app_screen == SCREEN_NOTES);
}

/* ---- the screen ---- */

/* The status bar, the footer, PATTERN's bars and the playhead */
static void test_bar_foot_playhead(void)
{
    sl_view_t v = notesv(1, 64);

    note(1, 22, 60, SLP_LV_NORM, 1);
    v.trk[1].occ[2] = 0x40;                   /* step 22 on */
    cursor(&v, 0, 60, "C4", 1, 2);
    show(&v);
    CHECK(has(0, LC_BPM_X, "BPM") && has(0, LC_BPM_X + 4, "92") && has(0, LC_TRACK_X, "TRACK"));
    CHECK(has(0, LC_OCT_X, "OCT 0") && has(0, LC_BUTTON_X, "SEQ"));
    CHECK(host_pal[0][LC_TTILE_X + 1] == NS_INV && host_styles[NS_INV].bg == C_T2);
    CHECK(has(SCR_H - 1, LC_FPAGE_X, "SEQ  2 PAGES  NOTES"));
    CHECK(host_ch[LC_FSTEP_Y][LC_FSTEP_X(22)] == TL_STEP_ON && host_pal[LC_FSTEP_Y][LC_FSTEP_X(22)] == PAL_T2);
    CHECK(host_ch[LN_PLABEL_Y][LN_BARS_X + 11] == NT_BAR_UP + 0);       /* step 22: the left bar of cell 11 */
    CHECK(host_ch[LN_PVALUE_Y][LN_BARS_X + 11] == NT_BAR_LO + 3 * 2 + 1 - 1);
    /* playing on step 22: the line (the empty cells, in the colours of their row), the note it crosses white
     * (NS_RP), the cap */
    v.flags = SLS_F_PLAYING;
    v.trk[1].pos = 22;
    again(&v, SLD_HEAD | SLD_POS);
    CHECK(host_ch[LN_CAP_Y][LN_ROLL_X + 22] == NT_CAP);
    CHECK(rtile(70, 22) == NT_E(3) && rpal(70, 22) == rpal(70, 21));
    CHECK(rtile(60, 22) == shape(60, NH_FS) && rpal(60, 22) == NS_RP && host_styles[NS_RP].full == C_WHITE);
    CHECK(host_ch[LN_PFRAME_Y1][LN_BARS_X + 11] == NT_BAR_PH);
    CHECK(host_ch[LC_FSTEP_Y][LC_FSTEP_X(22)] == TL_STEP_ON && host_pal[LC_FSTEP_Y][LC_FSTEP_X(22)] == PAL_WHITE);
    /* the octave follows kbd_base (1 and 0) */
    kbd_base = 60;
    again(&v, 0);
    CHECK(has(0, LC_OCT_X, "OCT 1"));
    kbd_base = 48;
}

/* Entering: the screen before cleared in its own colours, then the styles of the screen before any cell. Leaving:
 * the clear while they are loaded, then scr_styles_m2 */
static void test_switch_order(void)
{
    sl_view_t v = notesv(2, 64);
    uint8_t x, y;
    int n = 0;

    notes_leave();
    scr_init();
    for (y = 0; y < SCR_H; y++)
        scr_put(5, y, CH_A, PAL_INV_T(0));
    memset(&vl, 0, sizeof vl);
    app_screen = SCREEN_TRACKS;
    notes_open();
    notes_help("NOT YET");
    notes_status("NO PI");
    for (y = 0; y < SCR_H; y++)
        n += host_ch[y][5] != CH_A - 32;
    CHECK(n == 0);
    notes_help(0);
    host_cells = 0;
    host_styles_cells = 99999;
    notes_draw(&v, &vl, SLD_ALL, 1, 0x0F);
    CHECK(host_styles_cells == SCR_W * SCR_H);
    CHECK(host_styles[NS_INV].bg == C_T3 && host_styles[NS_R1].full == C_T3);
    CHECK(has(0, 1, "NO PI"));
    notes_status(0);
    CHECK(has(0, LC_BPM_X, "BPM"));
    /* no state yet: no slot white on red */
    scr_init();
    host_cells = 0;
    notes_draw(0, &vl, 0, 1, 0x0F);
    CHECK(host_styles_cells == SCR_W * SCR_H);
    for (n = 0, x = 0; x < 16; x++)
        n += host_styles[x].bg == C_RED;
    CHECK(n == 0);
    host_cells = 0;
    notes_leave();
    CHECK(host_styles == scr_styles_m2 && host_styles_cells == SCR_W * SCR_H);
    for (n = 0, y = 0; y < SCR_H; y++)
        for (x = 0; x < SCR_W; x++)
            n += host_ch[y][x] != 0 || host_pal[y][x] != PAL_WHITE;
    CHECK(n == 0);
}

/* What each cell shows */
typedef uint8_t snap_t[SCR_H][SCR_W][2];

static void snap(snap_t s)
{
    uint8_t x, y;

    for (y = 0; y < SCR_H; y++)
        for (x = 0; x < SCR_W; x++) {
            s[y][x][0] = host_ch[y][x];
            s[y][x][1] = host_pal[y][x];
        }
}

/* The rows that differ between a and b, as a bit mask, and the cells */
static uint32_t rows_diff(snap_t a, snap_t b, int *cells)
{
    uint32_t m = 0;
    uint8_t x, y;

    *cells = 0;
    for (y = 0; y < SCR_H; y++)
        for (x = 0; x < SCR_W; x++)
            if (a[y][x][0] != b[y][x][0] || a[y][x][1] != b[y][x][1]) {
                m |= 1UL << y;
                (*cells)++;
            }
    return m;
}

/* O1: a cursor move draws the roll columns of the two notes (and their names), a value its field, the playhead two
 * columns; none a full draw or a roll pass, and no cell written that shows what it showed */
static void test_partial_redraws(void)
{
    static snap_t a, b;
    sl_view_t v = notesv(1, 64);
    uint32_t m;
    int n;

    note(1, 0, 60, SLP_LV_NORM, 2);
    note(1, 8, 64, SLP_LV_NORM, 2);
    cursor(&v, 0, 60, "C4", 2, 2);
    show(&v);
    memset(&notes_work, 0, sizeof notes_work);
    /* the cursor to the next note: its rows, the name rows, the values NOTE PITCH */
    snap(a);
    host_cells = 0;
    cursor(&v, 8, 64, "E4", 2, 2);
    again(&v, SLD_VALS);
    snap(b);
    m = rows_diff(a, b, &n);
    CHECK(notes_work.fulls == 0 && notes_work.rolls == 0 && notes_work.cols <= 4);
    CHECK((m & ~((1UL << LN_VALUE_Y) | (1UL << prow(60)) | (1UL << (prow(60) - 1)) | (1UL << prow(64)) |
                 (1UL << (prow(64) - 1)))) == 0);
    CHECK(host_cells == (uint32_t)n);
    /* the playhead: two columns of the roll and the cap, the bars mark, the footer step */
    v.flags = SLS_F_PLAYING;
    v.trk[1].pos = 4;
    again(&v, SLD_HEAD | SLD_POS);
    snap(a);
    host_cells = 0;
    memset(&notes_work, 0, sizeof notes_work);
    v.trk[1].pos = 5;
    again(&v, SLD_POS);
    snap(b);
    rows_diff(a, b, &n);
    CHECK(notes_work.fulls == 0 && notes_work.rolls == 0 && notes_work.cols == 2 && notes_work.cells == 2 * LN_ROLL_H);
    CHECK(host_cells == (uint32_t)n && n <= 2 * LN_ROLL_H + 2 + 2 + 2);
    /* a sheet value: its field */
    memset(&notes_work, 0, sizeof notes_work);
    snap(a);
    host_cells = 0;
    v.vals[7] = -4;
    again(&v, SLD_VALS);
    snap(b);
    m = rows_diff(a, b, &n);
    CHECK(notes_work.cols == 0 && m == (1UL << (LN_SFRAME_Y(1) + 2)) && host_cells == (uint32_t)n);
    /* the same state again: nothing */
    host_cells = 0;
    again(&v, SLD_VALS);
    CHECK(host_cells == 0);
}

/* The tiles of the screen stay in TL_COUNT..255: no tile under TL_COUNT is defined again, and the roll of a busy
 * pattern (every force, chords, a slide, the cursor, the playhead) shows only the tiles of NT_* */
static void test_tiles_fit(void)
{
    sl_view_t v = notesv(1, 64);
    uint8_t j, x, y, t;
    int bad = 0, def = 0, n;

    CHECK(NT_END <= 256 && NT_E(0) == TL_COUNT);
    for (j = 0; j < 64; j += 2)
        note(1, j, (uint8_t)(50 + (j % 23)), (uint8_t)(j & 3), (uint8_t)(1 + (j & 1)));
    for (j = 0; j < 64; j += 6)
        note(1, j, (uint8_t)(51 + (j % 23)), SLP_LV_SOFT, 1);
    for (j = 0; j < 64; j += 8)
        step(1, j)[SLP_S_FLAGS] = (uint8_t)(j & 8 ? SLP_SF_ACCENT : SLP_SF_SLIDE);
    cursor(&v, 10, 60, "C4", 1, 2);
    v.flags = SLS_F_PLAYING;
    v.trk[1].pos = 13;
    scr_init();                                     /* the art of scr_init, then a mark on every tile */
    memset(host_tdef, 0xEE, sizeof host_tdef);
    draw_all(&v);
    for (t = 0; t < TL_COUNT; t++)
        bad += host_tdef[t][0] != 0xEE || host_tdef[t][31] != 0xEE;
    CHECK(bad == 0);
    for (n = TL_COUNT; n < 256; n++)
        def += host_tdef[n][0] != 0xEE || host_tdef[n][17] != 0xEE || host_tdef[n][31] != 0xEE;
    CHECK(def > 0 && def <= NT_END - TL_COUNT);
    for (y = LN_ROLL_Y; y < LN_ROLL_Y + LN_ROLL_H; y++)
        for (x = LN_ROLL_X; x < LN_ROLL_X + LN_ROLL_W; x++) {
            t = host_ch[y][x];
            bad += !(t >= NT_E(0) && t < NT_CAP) && !(t < 96 && host_pal[y][x] == PAL_WHITE);
        }
    CHECK(bad == 0);
}

/* The work of a full draw, bounded for the 100 ms of the KS3 (O1): see the bounds below and task-14-report.md */
static void test_full_draw_work(void)
{
    sl_view_t v = notesv(1, 64);
    uint8_t j;

    for (j = 0; j < 64; j++) {
        note(1, j, (uint8_t)(48 + (j % 29)), (uint8_t)(j & 3), 1);
        note(1, j, (uint8_t)(52 + (j % 23)), SLP_LV_NORM, 1);
        note(1, j, (uint8_t)(55 + (j % 19)), SLP_LV_SOFT, 1);
    }
    for (j = 0; j < 8; j++)
        v.trk[1].occ[j] = 0xFF;
    cursor(&v, 10, 58, "A#3", 1, 2);
    v.vals[2] = 3;
    v.flags = SLS_F_PLAYING;
    v.trk[1].pos = 9;
    scr_init();
    memset(&vl, 0, sizeof vl);
    app_screen = SCREEN_TRACKS;
    notes_open();
    memset(&notes_work, 0, sizeof notes_work);
    host_calls = host_cells = 0;
    notes_draw(&v, &vl, SLD_ALL, 1, 0x0F);
    CHECK(notes_work.fulls == 1 && notes_work.rolls == 1 && notes_work.cols == LN_ROLL_W);
    CHECK(notes_work.cells == LN_ROLL_W * LN_ROLL_H);
    CHECK(host_calls <= 700);
    CHECK(host_cells <= 5000);
}

/* Review I1: on the switch the state is still of the old view (SLC_VIEW goes out that frame): the roll is drawn
 * rounded on the last note, not at a stale pitch (0 after boot), so the NOTES view applying does not draw it again */
static void test_switch_from_old_view(void)
{
    sl_view_t v = notesv(1, 64);
    uint8_t lo;

    PAT(1)[SLP_LASTNOTE] = 72;
    v.view = SLV_TRACKS;
    v.vals[0] = 5;                        /* TRACKS values: not a cursor */
    v.vals[2] = 1;
    v.vals[3] = 30;
    notes_lo = 0;                         /* as after boot */
    show(&v);
    lo = notes_lo;
    CHECK(lo == (72 - 14) && notes_work.rolls >= 1);
    /* the NOTES view applies, the cursor on an empty step: the last note frame, no second roll pass */
    v.view = SLV_NOTES;
    cursor(&v, 1, 0, "--", 1, 0);
    memset(&notes_work, 0, sizeof notes_work);
    again(&v, SLD_HEAD | SLD_VALS);
    CHECK(notes_lo == lo && notes_work.rolls == 0 && notes_work.cols <= 2);
    CHECK(rtile(72, 1) == shape(72, NH_W1));
    /* again with the cursor on a note at the last note: the same */
    note(1, 1, 72, SLP_LV_NORM, 1);
    v.view = SLV_TRACKS;
    show(&v);
    v.view = SLV_NOTES;
    cursor(&v, 1, 72, "C5", 1, 2);
    memset(&notes_work, 0, sizeof notes_work);
    again(&v, SLD_HEAD | SLD_VALS);
    CHECK(notes_lo == lo && notes_work.rolls == 0);
}

/* Review I2: a chord with a semitone pair in one roll row (E4 below F4), the cursor on F4: E4 stays drawn under
 * the whole length of the cursor (solid in both halves; the name above marks the note under edit) */
static void test_chord_with_cursor(void)
{
    sl_view_t v = notesv(1, 64);
    uint8_t t;

    note(1, 4, 64, SLP_LV_NORM, 3);
    note(1, 4, 65, SLP_LV_NORM, 3);
    cursor(&v, 4, 65, "F4", 3, 2);
    show(&v);
    CHECK(prow(64) == prow(65) && phalf(65) == 0 && phalf(64) == 1);
    CHECK(rtile(64, 4) == NT_DUAL(0, 0) && rtile(64, 5) == NT_DUAL(1, 1) && rtile(64, 6) == NT_DUAL(1, 1));
    t = rtile(64, 5);
    CHECK(pix(t, 3, 1) == ART_FULL && pix(t, 3, 5) == ART_FULL);   /* both notes */
    CHECK(has(prow(65) - 1, LN_ROLL_X + 4, "F4"));
    /* the cursor on E4: the same cells, the name with it */
    cursor(&v, 4, 64, "E4", 3, 2);
    again(&v, SLD_VALS);
    CHECK(rtile(65, 4) == NT_DUAL(0, 0) && rtile(65, 6) == NT_DUAL(1, 1));
    CHECK(has(prow(64) - 1, LN_ROLL_X + 4, "E4"));
}

int main(void)
{
    RUN(test_roll_64_steps);
    RUN(test_c_rows_named);
    RUN(test_black_rows_shaded);
    RUN(test_cursor_outline_and_name);
    RUN(test_scroll_follows_pitch);
    RUN(test_zoom_16);
    RUN(test_force_fills);
    RUN(test_values_and_sheet);
    RUN(test_value_keys);
    RUN(test_copy_needs_again);
    RUN(test_cs_cycle);
    RUN(test_bar_foot_playhead);
    RUN(test_switch_order);
    RUN(test_partial_redraws);
    RUN(test_tiles_fit);
    RUN(test_full_draw_work);
    RUN(test_switch_from_old_view);
    RUN(test_chord_with_cursor);
    T_DONE();
}
