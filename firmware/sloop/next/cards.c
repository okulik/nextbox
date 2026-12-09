/* SPDX-License-Identifier: GPL-3.0-only */
/* cards: see cards.h; the cells are those of layout.h (LC_*). No apostrophes in this file (z88dk pragma pre-pass).
 *
 * What is on the screen is remembered here (the c_* copies), as in tracks.c, so a frame draws again only what
 * changed: a value, the white frame, two rows of the list, the footer playhead.
 *
 * Colours (spec 10.2 and 10.4, inventory W1, W3 big values, W4, W14): the card box in G3 (the selected card), its
 * title in white, the rules in G1 (C_LINE); each label at 2 x in its knob colour, the value at 4 x in G4, white in
 * the white frame, the unit at 2 x in G3, centred in the quarter (owner O2, layout.h). The PRESETS row in the
 * frame is black on white; the sound the track has is marked > and its name is white, the other names G4 and the
 * kind tags G3. The footer steps are in the colour of the selected track, the step playing white; the engine white,
 * the sound G4 (C_AMB of the default MONO screen palette), the button and card G3.
 *
 * SAVE pages (mock-up screen 6): the card with the frame has the G3 box and a white title, the others a G2 box and
 * a G4 title; each value a bar in its knob colour, its label in G3, the value in G4, white in the white frame. The
 * PRESETS list keeps its black on white row only while PRESETS has the frame. */
#include <stdint.h>
#include <string.h>
#include "scr.h"
#include "layout.h"
#include "cards.h"
#include "tracks.h"                /* TRACKS_HELP_FRAMES */
#include "names.h"
#include "shared.h"
#include "screens.h"
#include "kbd.h"
#include "files.h"
#include "../proto/sloop_cmd.h"
#define SL_IDS_NO_NAMES           /* the ids only: the names come through names.h */
#define SL_IDS_NO_LANES
#include "sloop_ids.h"

/* The screen bank (screens.h SB_CARDS): code and rodata; the data and BSS stay resident */
#ifdef __SDCC
#pragma codeseg BANK_25
#pragma constseg BANK_25
#endif

/* The tiles of this screen (TL_COUNT and up), defined by each full draw. uint8_t: zsdcc warns (158) when an int
 * constant above 127 goes to a uint8_t parameter. */
#define TC_BOX     ((uint8_t)163) /* + 0..7: the card box, TL_FRAME_TL .. TL_FRAME_R in ART_G3 */
#define TC_VRULE   ((uint8_t)171) /* a rule down the cell, ART_G1 */
#define TC_PLAY    ((uint8_t)172) /* 2: the transport */
#define TC_QUAD    ((uint8_t)174) /* + p, p = 0..15: the 4 x characters (owner O2), each cell 2 x 2 glyph pixels: */
                                  /* top left 8, top right 4, bottom left 2, bottom right 1; ink 1 on 0 */
#define TC_BIG2    ((uint8_t)190) /* + 4 i: the 2 x character BIG2[i], 2 x 2 tiles (scr_glyph_big), to 249 */
#define TC_BOX1    TC_QUAD        /* SAVE pages: + 0..7, the box of a card without the frame, ART_G2 (no 4 x there) */

#define NONE   0xFF
#define NOVAL  (-32767 - 1)        /* no value on the screen */
#define NOOCT  100
#define OCT0   48                 /* kbd_base at octave 0 */

uint8_t app_screen;

static const card_val_t GLOBAL_VALS[4] = {
    { "BPM", 1, SL_G_BPM, FMT_INT },
    { "SWING", 1, SL_G_SWING, FMT_PCT },
    { "CLICK", 1, SL_G_CLOCK, FMT_CLICK },
    { "TUNE", 1, SL_G_TUNE, FMT_CT },
};
static const card_t GLOBAL = { "GLOBAL", 4, GLOBAL_VALS };
static const char *const CLICK_NAME[3] = { "OFF", "REC", "ON" };
static const char BIG2[] = "BPMSWINGCLKTUE%";   /* the characters of the labels and the units, at 2 x */

/* ---- SAVE pages (spec 10.14): the ids of their values ---- */
#define CH_SLOT  0                /* FMT_CHOICE: the user slot 0..31 (SLOT 1-32) */
#define CH_SECT  1                /* the section 0..3 (SECT A-D) */
#define CH_AUTO  2                /* the autosave choice files_opts 0..4 */
#define TX_NAME  0                /* FMT_TEXT: files_title */
#define TX_LAST  1                /* files_age */
#define TX_CHG   2                /* the unsaved changes (SL_UNSAVED) */
#define SAVE_N   5                /* cards: PRESETS, USER, SECTION, TOOLS, FILE */
#define SV_N     16               /* values of cards 1..4: value i = 4 (card - 1) + q */

/* A GO: the command and its op; a1 is the SLOT (SLC_USER) or the SECT (SLC_SECTION), a2 1 for the SECTION SAVE
 * (SLS_SEC_STORE confirmed: this GO was the question, sloop_cmd.h) */
typedef struct { uint8_t op, a0; const char *again; } go_t;
static const go_t GO[9] = {
    { SLC_USER, SLU_LOAD, "AGAIN: LOAD" }, { SLC_USER, SLU_ERASE, "AGAIN: ERASE" },
    { SLC_USER, SLU_SAVE, "AGAIN: SAVE" }, { SLC_SECTION, SLS_SEC_ERASE, "AGAIN: ERASE" },
    { SLC_SECTION, SLS_SEC_LOAD, "AGAIN: LOAD" }, { SLC_SECTION, SLS_SEC_STORE, "AGAIN: SAVE" },
    { SLC_TOOL, SLT_CLRSQ, "AGAIN: CLRSQ" }, { SLC_TOOL, SLT_INIT, "AGAIN: INIT" }, { SLC_TOOL, SLT_NEW, "AGAIN: NEW" },
};
static const card_val_t USER_VALS[4] = {
    { "SLOT", 0, CH_SLOT, FMT_CHOICE }, { "LOAD", 0, 0, FMT_GO }, { "ERASE", 0, 1, FMT_GO }, { "SAVE", 0, 2, FMT_GO },
};
static const card_val_t SECT_VALS[4] = {
    { "SECT", 0, CH_SECT, FMT_CHOICE }, { "ERASE", 0, 3, FMT_GO }, { "LOAD", 0, 4, FMT_GO }, { "SAVE", 0, 5, FMT_GO },
};
static const card_val_t TOOL_VALS[4] = {          /* as SLOOP: the third place empty (mock-up screen 6) */
    { "CLRSQ", 0, 6, FMT_GO }, { "INIT", 0, 7, FMT_GO }, { 0, 0, 0, 0 }, { "NEW", 0, 8, FMT_GO },
};
static const card_val_t FILE_VALS[4] = {
    { "AUTOSAVE", 0, CH_AUTO, FMT_CHOICE }, { "NAME", 0, TX_NAME, FMT_TEXT }, { "LAST", 0, TX_LAST, FMT_TEXT },
    { "CHANGES", 0, TX_CHG, FMT_TEXT },
};
static const card_t SAVE_CARD[SAVE_N] = {
    { "PRESETS", 0, 0 }, { "USER", 4, USER_VALS }, { "SECTION", 4, SECT_VALS }, { "TOOLS", 4, TOOL_VALS },
    { "FILE", 4, FILE_VALS },
};
static const char *const AUTO_NAME[5] = { "OFF", "10 S", "30 S", "1 MIN", "5 MIN" };
static const char M_STOP[] = "STOP FIRST";

static const card_t *card = &GLOBAL;   /* the card open: GLOBAL, or PRESETS (SAVE_CARD[0], n 0) for SAVE */
uint8_t cards_btn;                /* its button, the letter (cards.h) */
static uint8_t frame;             /* the value in the white frame (GLOBAL), the row in the frame (PRESETS) */
static uint8_t scard;             /* SAVE: the card with the frame, 0 PRESETS .. 4 FILE */
static uint8_t vsel;              /* SAVE: the value in the frame on cards 1..4 */
static uint8_t slot, sect;        /* SAVE: the SLOT and SECT values; they stay from one opening to the next */
static uint8_t arm_t;             /* frames the GO in the frame stays asked (AGAIN), 0 none */
static uint8_t redo;              /* opened: the next cards_draw draws in full */
static const sl_view_t *cv;       /* the state of the last cards_draw */
static const char *help_msg, *status_msg;
static uint8_t help_t;

/* What is on the screen */
static uint8_t c_frame, c_sel, c_bsel, c_play, c_len, c_fpos, c_eng, c_n, c_cur, c_first;
static uint8_t c_scard, c_vsel;   /* SAVE: the card with the G3 box, the value framed (NONE: PRESETS) */
static uint8_t c_sv[SV_N];        /* SAVE: what each value shows (sv_key) */
static int8_t c_oct;
static int16_t c_bpm, c_val[4];
static uint16_t c_snd;
static uint8_t c_occ[8];

/* ---- the status bar ---- */

/* Pixel (x, y) of the two transport tiles in colour c */
static void px(uint8_t *d, uint8_t x, uint8_t y, uint8_t c)
{
    uint8_t *p = d + (x >> 3) * 32 + y * 4 + ((x & 7) >> 1);

    *p = (x & 1) ? (uint8_t)((*p & 0xF0) | c) : (uint8_t)((*p & 0x0F) | (c << 4));
}

/* A white triangle when playing, a G4 square when stopped (inventory W1), 16 x 8 pixels */
static void draw_transport(uint8_t playing)
{
    uint8_t *d = scr_tiledef(TC_PLAY), x, y, w;

    memset(d, 0, 2 * 32);
    for (y = 1; y < 8; y++) {
        if (playing)
            w = (uint8_t)(3 * (y < 4 ? y : 8 - y));   /* 3 .. 12 pixels, the tip in the middle */
        else
            w = (y >= 2 && y <= 6) ? 10 : 0;
        for (x = 2; x < 2 + w; x++)
            px(d, x, y, playing ? ART_WHITE : ART_G4);
    }
    scr_tile(LC_PLAY_X, LC_BAR_Y, TC_PLAY, PAL_WHITE);
    scr_tile(LC_PLAY_X + 1, LC_BAR_Y, (uint8_t)(TC_PLAY + 1), PAL_WHITE);
}

/* The parts of the bar that changed */
static void draw_bar(const sl_view_t *v)
{
    uint8_t play = v->flags & SLS_F_PLAYING, sel = v->sel & 3;
    int8_t oct = sel == SLC_DRUMS ? 0 : (int8_t)(((int16_t)kbd_base - OCT0) / 12);
    char b[7];

    if (play != c_play) {
        c_play = play;
        draw_transport(play);
    }
    if (v->bpm != c_bpm) {
        c_bpm = v->bpm;
        scr_fill(LC_BPM_X + 4, LC_BAR_Y, 4, 1, CH_SPACE, PAL_WHITE);
        scr_text(LC_BPM_X + 4, LC_BAR_Y, sh_int(b, v->bpm), PAL_G4);
    }
    if (oct != c_oct) {
        c_oct = oct;
        scr_fill(LC_OCT_X, LC_BAR_Y, 6, 1, CH_SPACE, PAL_WHITE);
        if (oct) {
            scr_text(LC_OCT_X, LC_BAR_Y, "OCT", PAL_G3);
            scr_put(LC_OCT_X + 4, LC_BAR_Y, oct < 0 ? 45 : 43, PAL_G4);   /* minus or plus */
            scr_put(LC_OCT_X + 5, LC_BAR_Y, (uint8_t)(48 + (oct < 0 ? -oct : oct)), PAL_G4);
        }
    }
    if (sel != c_bsel) {
        c_bsel = sel;
        scr_fill(LC_TTILE_X, LC_BAR_Y, LC_TTILE_W, 1, CH_SPACE, PAL_INV_T(sel));
        scr_put(LC_TTILE_X + 1, LC_BAR_Y, (uint8_t)(CH_1 + sel), PAL_INV_T(sel));
    }
}

/* The whole bar, or the message that replaces it; only while this screen shows */
static void bar(void)
{
    if (app_screen != SCREEN_CARDS || redo)
        return;
    scr_fill(0, LC_BAR_Y, SCR_W, 1, CH_SPACE, PAL_WHITE);
    c_bsel = c_play = NONE;
    c_oct = NOOCT;
    c_bpm = NOVAL;
    if (help_t || status_msg) {
        scr_text(1, LC_BAR_Y, help_t ? help_msg : status_msg, PAL_WHITE);
        return;
    }
    scr_text(LC_BPM_X, LC_BAR_Y, "BPM", PAL_G4);
    scr_text(LC_TRACK_X, LC_BAR_Y, "TRACK", PAL_G3);
    scr_text(LC_BUTTON_X, LC_BAR_Y, cards_btn == LET_P ? "SAVE" : "GLO", PAL_WHITE);
    if (cv)
        draw_bar(cv);
}

void cards_help(const char *msg)
{
    help_msg = msg;
    help_t = msg ? TRACKS_HELP_FRAMES : 0;
    bar();
}

void cards_status(const char *msg)
{
    status_msg = msg;
    bar();
}

/* ---- the footer ---- */

/* Footer step j of the selected track: blank beyond the length, white where it plays */
static void fstep(uint8_t j)
{
    uint8_t x = LC_FSTEP_X(j);

    if (j >= c_len)
        scr_put(x, LC_FSTEP_Y, CH_SPACE, PAL_WHITE);
    else if (j == c_fpos)
        scr_tile(x, LC_FSTEP_Y, TL_STEP_ON, PAL_WHITE);
    else
        scr_tile(x, LC_FSTEP_Y, ((c_occ[j >> 3] >> (j & 7)) & 1) ? TL_STEP_ON : TL_STEP_OFF, PAL_T(c_sel));
}

static void draw_foot(const sl_view_t *v, uint8_t chg)
{
    const sl_track_t *t = &v->trk[c_sel];
    uint8_t len = t->slen < 0 ? 0 : t->slen > 64 ? 64 : (uint8_t)t->slen, j;
    uint8_t pos = (t->pos < 0 || t->pos >= 64) ? NONE : (uint8_t)t->pos;
    const char *e;

    if (chg || len != c_len || memcmp(t->occ, c_occ, sizeof c_occ)) {
        c_len = len;
        c_fpos = pos;
        memcpy(c_occ, t->occ, sizeof c_occ);
        for (j = 0; j < 64; j++)
            fstep(j);
    } else if (pos != c_fpos) {
        j = c_fpos;
        c_fpos = pos;
        if (j != NONE)
            fstep(j);
        if (pos != NONE)
            fstep(pos);
    }
    if (chg || t->sound != c_snd || t->engine != c_eng) {
        c_snd = t->sound;
        c_eng = t->engine;
        e = c_sel == SLC_DRUMS ? "DRUM" : nm_engine(t->engine);   /* inventory W4: the drum track engine */
        if (!e)
            e = "";
        scr_fill(0, LC_FTEXT_Y, LC_FPAGE_X, 1, CH_SPACE, PAL_WHITE);
        scr_text(LC_FENGINE_X, LC_FTEXT_Y, e, PAL_WHITE);
        scr_text((uint8_t)(LC_FENGINE_X + 1 + strlen(e)), LC_FTEXT_Y, nm_sound(c_sel, t->sound), PAL_G4);
    }
}

/* ---- the GLOBAL card ---- */

/* A box of the 8 tiles from t0 (TL, TR, BL, BR, T, B, L, R), or blank (t0 0) */
static void box(uint8_t x0, uint8_t y0, uint8_t x1, uint8_t y1, uint8_t t0)
{
    uint8_t x, y;

    for (x = x0; x <= x1; x++) {
        scr_tile(x, y0, t0 ? (uint8_t)(t0 + (x == x0 ? 0 : x == x1 ? 1 : 4)) : 0, PAL_WHITE);
        scr_tile(x, y1, t0 ? (uint8_t)(t0 + (x == x0 ? 2 : x == x1 ? 3 : 5)) : 0, PAL_WHITE);
    }
    for (y = y0 + 1; y < y1; y++) {
        scr_tile(x0, y, t0 ? (uint8_t)(t0 + 6) : 0, PAL_WHITE);
        scr_tile(x1, y, t0 ? (uint8_t)(t0 + 7) : 0, PAL_WHITE);
    }
}

static void val_frame(uint8_t i, uint8_t t0)
{
    box(LC_VFRAME_X0(i), LC_VFRAME_Y0(i), LC_VFRAME_X1(i), LC_VFRAME_Y1(i), t0);
}

static int16_t gval(const sl_view_t *v, uint8_t id)
{
    switch (id) {
    case SL_G_BPM:   return v->bpm;
    case SL_G_SWING: return v->swing;
    case SL_G_CLOCK: return v->click;
    default:         return v->tune;
    }
}

/* s at 2 x from the BIG2 tiles, 2 x 2 cells a character (each character of a label or a unit is in BIG2) */
static void big2(uint8_t x, uint8_t y, const char *s, uint8_t pal)
{
    const char *c;
    uint8_t t, k;

    /* a pointer walk: BIG2[t] made zsdcc take the high byte of the banked address (BIG2 / 256), out of the byte
     * range of z80asm, which warns */
    for (; *s; s++, x += 2) {
        for (c = BIG2, t = 0; *c && *c != *s; c++)
            t++;
        t = (uint8_t)(TC_BIG2 + 4 * t);
        for (k = 0; k < 4; k++)
            scr_tile(x + (k & 1), y + (k >> 1), t + k, pal);
    }
}

/* The first n characters of s at 4 x, 4 x 4 cells each: a cell is 2 x 2 pixels of the glyph, so one of the 16
 * quadrant tiles, which take the colour of the text style like any glyph */
static void big4(uint8_t x, uint8_t y, const char *s, uint8_t n, uint8_t pal)
{
    const uint8_t *g;
    uint8_t r, c, a, b;

    for (; n; n--, s++, x += 4) {
        g = scr_font8((uint8_t)*s);
        for (r = 0; r < 4; r++) {
            a = *g++;
            b = *g++;
            for (c = 0; c < 4; c++) {
                scr_tile(x + c, y + r, (uint8_t)(TC_QUAD + ((a >> 4) & 0x0C) + (b >> 6)), pal);
                a <<= 2;
                b <<= 2;
            }
        }
    }
}

/* Value i at 4 x, white in the frame, then its unit at 2 x on the lower half, centred inside the frame. Only the
 * cells beside the value are blanked, not the whole line first, so a value that changes does not flicker. */
static void draw_val(uint8_t i, int16_t val)
{
    uint8_t x0 = LC_VFRAME_X0(i) + 1, y = LC_VALUE_Y(i), f = card->vals[i].fmt, n, u, x;
    const char *s, *us = f == FMT_PCT ? "%" : "CT";
    char b[7];

    if (f == FMT_CLICK)
        s = CLICK_NAME[val < 0 ? 0 : val > 2 ? 2 : val];
    else
        s = sh_int(b, val);
    n = (uint8_t)strlen(s);
    u = (f == FMT_PCT || f == FMT_CT) ? (uint8_t)(1 + 2 * strlen(us)) : 0;
    while (4 * n + u > LC_VAL_W)          /* never past the frame (no value of milestone 2 comes near) */
        n--;
    x = x0 + (LC_VAL_W - 4 * n - u) / 2;
    scr_fill(x0, y, x - x0, 4, CH_SPACE, PAL_WHITE);
    big4(x, y, s, n, i == c_frame ? PAL_WHITE : PAL_G4);
    x += 4 * n;
    scr_fill(x, y, x0 + LC_VAL_W - x, 4, CH_SPACE, PAL_WHITE);
    if (u)
        big2(x + 1, y + 2, us, PAL_G3);
}

/* ---- the PRESETS card ---- */

/* List row i (bank row or kit), if it is on the page shown */
static void row(uint8_t i)
{
    uint8_t s = (uint8_t)(i - c_first), x, y, on = i == c_frame && !scard, pal = on ? PAL_INV_WHITE : PAL_WHITE;

    if (i < c_first || s >= LC_LIST_N)
        return;
    x = LC_LIST_X;
    y = LC_LIST_Y + s;
    scr_fill(x, y, LC_COL_W, 1, CH_SPACE, pal);
    if (i >= c_n)
        return;
    if (i == c_cur)
        scr_put(x + LC_MARK_DX, y, CH_GT, pal);
    if (c_sel != SLC_DRUMS)
        scr_text(x + LC_KIND_DX, y, nm_kind(i), on ? pal : PAL_G3);
    scr_text(x + LC_NAME_DX, y, nm_sound(c_sel, i), on ? pal : i == c_cur ? PAL_WHITE : PAL_G4);
}

/* The frame follows the sound of the track when it changes (a load, the sound keys) and starts on it; a page is
 * LC_LIST_N rows, the one with the frame */
static void draw_list(const sl_view_t *v, uint8_t chg)
{
    uint16_t snd = v->trk[c_sel].sound;
    uint8_t cur, first, a, b;

    if (chg)
        c_n = nm_count(c_sel);
    cur = snd < c_n ? (uint8_t)snd : NONE;
    if (chg || cur != c_cur)
        frame = cur != NONE ? cur : chg ? 0 : frame;
    first = (uint8_t)(frame / LC_LIST_N * LC_LIST_N);
    if (chg || first != c_first) {
        c_first = first;
        c_cur = cur;
        c_frame = frame;
        for (a = 0; a < LC_LIST_N; a++)
            row((uint8_t)(first + a));
        return;
    }
    a = c_cur;
    b = c_frame;
    c_cur = cur;
    c_frame = frame;
    if (a != cur) {
        row(a);
        row(cur);
    }
    if (b != frame) {
        row(b);
        row(frame);
    }
}

/* ---- the tiles ---- */

/* The 8 box tiles from t0: the white frame tiles in colour art */
static void def_box(uint8_t t0, uint8_t art)
{
    const uint8_t *s = scr_tiledef(TL_FRAME_TL);
    uint8_t *d = scr_tiledef(t0), b, i, j;

    for (i = 0; i < 8; i++)
        for (j = 0; j < 32; j++, s++, d++) {
            b = *s;
            *d = (uint8_t)(((b & 0xF0) ? art << 4 : 0) | ((b & 0x0F) ? art : 0));
        }
}

/* GLO: the rule down the cell, the 16 quadrant tiles of the 4 x characters and the 2 x characters of BIG2 */
static void def_glo(void)
{
    uint8_t *d = scr_tiledef(TC_VRULE), b, i, j;

    memset(d, 0, 32);
    for (i = 0; i < 8; i++) {
        d[i * 4 + 1] = ART_G1;            /* pixels 3 and 4 */
        d[i * 4 + 2] = ART_G1 << 4;
    }
    d = scr_tiledef(TC_QUAD);
    for (i = 0; i < 16; i++)
        for (j = 0; j < 8; j++) {
            b = j < 4 ? i >> 2 : i;           /* bit 1: the left half, bit 0: the right half */
            *d++ = (b & 2) ? (uint8_t)(ART_INK << 4 | ART_INK) : 0;
            d[0] = d[-1];
            d++;
            *d++ = (b & 1) ? (uint8_t)(ART_INK << 4 | ART_INK) : 0;
            d[0] = d[-1];
            d++;
        }
    for (i = 0; BIG2[i]; i++)
        scr_glyph_big((uint8_t)(TC_BIG2 + 4 * i), (uint8_t)BIG2[i], ART_INK, ART_BG);
}

/* The tiles of this screen: the box from the white frame tiles, in G3; SAVE the box of the other cards, in G2; GLO
 * its own (def_glo) */
static void def_tiles(void)
{
    def_box(TC_BOX, ART_G3);
    if (cards_btn == LET_P)
        def_box(TC_BOX1, ART_G2);
    else
        def_glo();
}

/* ---- SAVE pages ---- */

static const card_val_t *sval(uint8_t i)
{
    return &SAVE_CARD[1 + (i >> 2)].vals[i & 3];
}

/* The button, the pages and the title of the card with the frame, on the footer */
static void foot_page(void)
{
    scr_fill(LC_FPAGE_X, LC_FTEXT_Y, SCR_W - LC_FPAGE_X, 1, CH_SPACE, PAL_WHITE);
    if (cards_btn != LET_P) {
        scr_text(LC_FPAGE_X, LC_FTEXT_Y, "GLO  1 PAGE  GLOBAL", PAL_G3);
        return;
    }
    scr_text(LC_FPAGE_X, LC_FTEXT_Y, "SAVE  5 PAGES", PAL_G3);
    scr_text(LC_FPAGE_X + 15, LC_FTEXT_Y, SAVE_CARD[scard].title, PAL_G3);
}

/* The box and title of card k, as the card with the frame (sel) or not */
static void scard_box(uint8_t k, uint8_t sel)
{
    uint8_t x0 = k ? LC_SCARD_X0(k) : 0, y0 = k ? LC_SCARD_Y0(k) : LC_CARD_Y0;

    box(x0, y0, k ? LC_SCARD_X1(k) : LC_PBOX_X1, k ? LC_SCARD_Y1(k) : LC_CARD_Y1, sel ? TC_BOX : TC_BOX1);
    scr_text(x0 + 2, y0 + 1, SAVE_CARD[k].title, sel ? PAL_WHITE : PAL_G4);
}

static void sv_frame(uint8_t i, uint8_t t0)
{
    box(LC_SV_X(i) - 1, LC_SV_Y(i) - 1, LC_SV_X(i) + LC_SV_W, LC_SV_Y(i) + 3, t0);
}

static uint8_t stopped(const sl_view_t *v)
{
    return !v || (!(v->flags & SLS_F_PLAYING) && !(v->rec & (SLS_R_ARMED | SLS_R_REC | SLS_R_COUNT | SLS_R_FREE)));
}

/* What value i shows, as a byte: a change draws it again (the name is drawn every frame) */
static uint8_t sv_key(const card_val_t *c, const sl_view_t *v)
{
    if (c->fmt == FMT_CHOICE)
        return c->id == CH_SLOT ? slot : c->id == CH_SECT ? sect : files_opts;
    if (c->fmt == FMT_TEXT)
        return c->id == TX_LAST ? files_age : c->id == TX_CHG ? (uint8_t)(v && SL_UNSAVED(v)) : 0;
    return 0;
}

/* s at the start of b, at most LC_SV_W characters; its length. (A literal goes straight here: a banked address
 * kept in a local makes z80asm warn on its high byte.) */
static uint8_t cpy(char *b, const char *s)
{
    uint8_t n = (uint8_t)strlen(s);

    if (n > LC_SV_W)
        n = LC_SV_W;
    memcpy(b, s, n);
    return n;
}

/* Value i on its LC_SV_W cells, blank after it (one write: no flicker); c_sv[i] holds its key */
static void sv_draw(uint8_t i)
{
    const card_val_t *c = sval(i);
    uint8_t x = LC_SV_X(i), y = LC_SV_Y(i) + 2, id = c->id, n;
    char b[LC_SV_W + 1], t[7];

    if (!c->label)
        return;
    memset(b, CH_SPACE, LC_SV_W);
    b[LC_SV_W] = 0;
    if (c->fmt == FMT_GO) {
        cpy(b, "GO");
    } else if (c->fmt == FMT_CHOICE) {
        if (id == CH_SLOT)
            cpy(b, sh_int(t, (int16_t)(slot + 1)));
        else if (id == CH_SECT)
            b[0] = (char)(CH_A + sect);
        else
            cpy(b, AUTO_NAME[files_opts > 4 ? 4 : files_opts]);
    } else if (id == TX_NAME) {
        cpy(b, files_title);
    } else if (id == TX_LAST) {
        if (files_age == FILES_AGE_NONE) {
            cpy(b, "NOT SAVED");
        } else if (files_age == FILES_AGE_FILE) {
            cpy(b, "--");
        } else {
            n = cpy(b, sh_int(t, files_age));
            memcpy(b + n + 1, "MIN AGO", 7);       /* 253 MIN AGO: 11 */
        }
    } else if (c_sv[i]) {
        cpy(b + 2, "UNSAVED");                     /* the dot in the first cell */
    } else {
        cpy(b, "NONE");
    }
    scr_text(x, y, b, i == c_vsel ? PAL_WHITE : PAL_G4);
    if (c->fmt == FMT_TEXT && id == TX_CHG && c_sv[i])
        scr_tile(x, y, TL_LIGHT_WHITE, PAL_WHITE);
}

/* The card and the value with the frame, when they moved */
static void save_frame(void)
{
    uint8_t f = scard ? vsel : NONE, o = c_scard;

    if (scard != o) {
        c_scard = scard;
        scard_box(o, 0);
        scard_box(scard, 1);
        if ((!o || !scard) && c_frame != NONE)
            row(c_frame);                         /* the PRESETS row in the frame, black on white or not */
        foot_page();
    }
    if (f != c_vsel) {
        o = c_vsel;
        c_vsel = f;
        if (o != NONE) {
            sv_frame(o, 0);
            sv_draw(o);
        }
        if (f != NONE) {
            sv_frame(f, TL_FRAME_TL);
            sv_draw(f);
        }
    }
}

static void save_vals(const sl_view_t *v, uint8_t all)
{
    const card_val_t *c;
    uint8_t i, k;

    for (i = 0; i < SV_N; i++) {
        c = sval(i);
        k = sv_key(c, v);
        if (all || k != c_sv[i] || (c->fmt == FMT_TEXT && c->id == TX_NAME)) {
            c_sv[i] = k;
            sv_draw(i);
        }
    }
}

/* The GO asked is no longer: its AGAIN goes */
static void disarm(void)
{
    if (!arm_t)
        return;
    arm_t = 0;
    app_again = 0;
    cards_help(0);
}

/* RIGHT (arg > 0) or LEFT on GO g: ask, or do it when asked */
static uint8_t go_key(const go_t *g, int8_t arg, cards_send_t send)
{
    uint8_t b[5];

    if (arg <= 0 || (g->op == SLC_SECTION && g->a0 == SLS_SEC_ERASE && !stopped(cv))) {
        disarm();
        if (arg > 0)
            cards_help(M_STOP);                   /* SECTION ERASE: stopped only, nothing asked */
        return 1;
    }
    if (!arm_t) {
        arm_t = CARDS_AGAIN_FRAMES;
        app_again = CARDS_AGAIN_FRAMES;           /* no autosave while it asks (files.h) */
        cards_help(g->again);
        return 1;
    }
    disarm();
    b[0] = g->a0;
    b[1] = g->op == SLC_USER ? slot : g->op == SLC_SECTION ? sect : 0;
    b[2] = g->op == SLC_SECTION && g->a0 == SLS_SEC_STORE;
    b[3] = b[4] = 0;
    send(g->op, b);
    return 1;
}

/* A key on cards 1..4 (the frame on a value); 0 for cards_key */
static uint8_t save_key(act_t a, cards_send_t send)
{
    const card_val_t *c = sval(vsel);
    uint8_t *p, m;
    int16_t n;

    switch (a.k) {
    case ACT_DIAL_PREV:
    case ACT_DIAL_NEXT:
        disarm();
        do
            vsel = (uint8_t)((vsel + (a.k == ACT_DIAL_NEXT ? 1 : SV_N - 1)) % SV_N);
        while (!sval(vsel)->label);
        scard = (uint8_t)(1 + (vsel >> 2));
        return 1;
    case ACT_DIAL_CHANGE:
        if (c->fmt == FMT_GO)
            return go_key(&GO[c->id], a.arg, send);
        if (c->fmt != FMT_CHOICE)
            return 1;
        p = c->id == CH_SLOT ? &slot : c->id == CH_SECT ? &sect : 0;
        m = c->id == CH_SLOT ? 31 : c->id == CH_SECT ? 3 : 4;
        n = (int16_t)(p ? *p : files_opts) + a.arg;
        n = n < 0 ? 0 : n > m ? m : n;
        if (p)
            *p = (uint8_t)n;
        else if (n != files_opts)
            app_file(FJ_CFG, FJ_CFG_OPTS(n));    /* files.c takes it into files_opts (nothing mapped before) */
        return 1;
    default:
        return 0;
    }
}

/* ---- the whole screen ---- */

static void draw_static(void)
{
    uint8_t i, x;

    def_tiles();
    scr_fill(0, 0, SCR_W, SCR_H, CH_SPACE, PAL_WHITE);
    for (x = 0; x < SCR_W; x++) {
        scr_tile(x, LC_RULE_Y, TL_RULE, PAL_WHITE);
        scr_tile(x, LC_FRULE_Y, TL_RULE, PAL_WHITE);
    }
    foot_page();
    if (cards_btn == LET_P) {
        for (i = 0; i < SAVE_N; i++)
            scard_box(i, i == scard);
        for (i = 0; i < SV_N; i++) {
            scr_tfill(LC_SV_X(i), LC_SV_Y(i), LC_SV_W, 1, TL_BAR_ON, PAL_T(i & 3));
            if (sval(i)->label)
                scr_text(LC_SV_X(i), LC_SV_Y(i) + 1, sval(i)->label, PAL_G3);
        }
        c_scard = scard;
        c_vsel = NONE;
    } else if (card->n) {
        box(0, LC_CARD_Y0, SCR_W - 1, LC_CARD_Y1, TC_BOX);
        scr_text(LC_TITLE_X, LC_TITLE_Y, card->title, PAL_WHITE);
        for (i = LC_VRULE_Y0; i <= LC_VRULE_Y1; i++)
            scr_tile(LC_VRULE_X, i, TC_VRULE, PAL_WHITE);
        for (x = LC_HRULE_X0; x <= LC_HRULE_X1; x++)
            scr_tile(x, LC_HRULE_Y, TL_RULE, PAL_WHITE);
        for (i = 0; i < card->n; i++) {
            x = (uint8_t)(LC_VFRAME_X0(i) + 1 + (LC_VAL_W - 2 * strlen(card->vals[i].label)) / 2);
            big2(x, LC_LABEL_Y(i), card->vals[i].label, PAL_T(i));
            c_val[i] = NOVAL;
        }
    }
    c_frame = c_sel = c_first = NONE;
    bar();
}

void cards_open(uint8_t button)
{
    if (button == LET_O)              /* C+O off TRACKS and DRUMS: SAVE pages, which C+P opens */
        button = LET_P;
    if (app_screen == SCREEN_CARDS && button == cards_btn) {
        if (button == LET_P) {        /* SAVE again: the next card, the frame on its first value */
            disarm();
            scard = (uint8_t)((scard + 1) % SAVE_N);
            vsel = (uint8_t)(4 * (scard - 1));
        }
        return;
    }
    cards_btn = button;
    card = button == LET_P ? &SAVE_CARD[0] : &GLOBAL;
    frame = 0;
    scard = vsel = arm_t = 0;
    help_t = 0;
    redo = 1;
    app_screen = SCREEN_CARDS;
}

void cards_draw(const sl_view_t *v, uint8_t full)
{
    uint8_t i, sel, chg, all = 0;
    int16_t val;

    cv = v;
    if (full || redo) {
        redo = 0;
        draw_static();
        all = 1;
    }
    if (help_t && !--help_t)
        bar();
    if (arm_t)
        arm_t--;                          /* the AGAIN on the bar goes with help_t, as long */
    if (card->n && frame != c_frame) {
        i = c_frame;
        c_frame = frame;
        if (i != NONE) {
            val_frame(i, 0);
            if (c_val[i] != NOVAL)
                draw_val(i, c_val[i]);
        }
        val_frame(frame, TL_FRAME_TL);
        if (c_val[frame] != NOVAL)
            draw_val(frame, c_val[frame]);
    }
    if (cards_btn == LET_P) {
        save_frame();
        save_vals(v, all);
    }
    if (!v)
        return;
    sel = v->sel & 3;
    chg = sel != c_sel;
    c_sel = sel;
    if (!help_t && !status_msg)
        draw_bar(v);
    draw_foot(v, chg);
    if (!card->n) {
        draw_list(v, chg);
        return;
    }
    for (i = 0; i < card->n; i++) {
        val = gval(v, card->vals[i].id);
        if (val != c_val[i]) {
            c_val[i] = val;
            draw_val(i, val);
        }
    }
}

uint8_t cards_frame(uint8_t i)
{
    if (i >= card->n)
        return 0;
    frame = i;
    return 1;
}

uint8_t cards_key(act_t a, cards_send_t send)
{
    uint8_t b[5], n = card->n ? card->n : c_n;

    if (cards_btn == LET_P && scard && a.k != ACT_HOME)
        return save_key(a, send);
    if (a.k == ACT_REC && !card->n)
        a.k = ACT_DIAL_CHANGE;            /* ENTER loads the framed sound, as LEFT and RIGHT do */
    switch (a.k) {
    case ACT_HOME:
        disarm();
        app_screen = SCREEN_TRACKS;
        return 1;
    case ACT_DIAL_PREV:
    case ACT_DIAL_NEXT:
        if (n)
            frame = (uint8_t)(((uint16_t)frame + (a.k == ACT_DIAL_NEXT ? 1 : n - 1)) % n);
        return 1;
    case ACT_DIAL_CHANGE:
        b[4] = 0;
        if (card->n) {                    /* the framed value: add the step */
            b[0] = card->vals[frame].id;
            b[1] = SLC_MODE_ADD;
            b[2] = (uint8_t)a.arg;
            b[3] = a.arg < 0 ? 0xFF : 0;
            send(SLC_GLOBAL, b);
        } else if (n) {                   /* the framed sound: load it on the selected track */
            b[0] = c_sel;
            b[1] = SLC_MODE_SET;
            b[2] = frame;
            b[3] = 0;
            send(SLC_SOUND, b);
        }
        return 1;
    default:
        return 0;
    }
}

/* ---- its row of screen_tab (screens.h) ---- */

void cards_tab_draw(const sl_view_t *v, sl_diff_t diff, uint8_t full)
{
    (void)diff;
    cards_draw(v, full);
}

uint8_t cards_tab_key(act_t a, uint8_t rep)
{
    if (rep && a.k == ACT_DIAL_CHANGE && cards_btn == LET_P && !(scard && sval(vsel)->fmt == FMT_CHOICE))
        return 1;                         /* no repeated sound load, no GO answering itself (cards.h) */
    return cards_key(a, app_link.send);
}
