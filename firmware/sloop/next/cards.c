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
 * the sound G4 (C_AMB of the default MONO screen palette), the button and card G3. */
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
static const card_t PRESETS = { "PRESETS", 0, 0 };
static const char *const CLICK_NAME[3] = { "OFF", "REC", "ON" };
static const char BIG2[] = "BPMSWINGCLKTUE%";   /* the characters of the labels and the units, at 2 x */

static const card_t *card = &GLOBAL;   /* the card open */
uint8_t cards_btn;                /* its button, the letter (cards.h) */
static uint8_t frame;             /* the value in the white frame (GLOBAL), the row in the frame (PRESETS) */
static uint8_t redo;              /* opened: the next cards_draw draws in full */
static const sl_view_t *cv;       /* the state of the last cards_draw */
static const char *help_msg, *status_msg;
static uint8_t help_t;

/* What is on the screen */
static uint8_t c_frame, c_sel, c_bsel, c_play, c_len, c_fpos, c_eng, c_n, c_cur, c_first;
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
    uint8_t s = (uint8_t)(i - c_first), x, y, on = i == c_frame, pal = on ? PAL_INV_WHITE : PAL_WHITE;

    if (i < c_first || s >= LC_LIST_N)
        return;
    x = LC_COL_X(s >= LC_LIST_ROWS);
    y = LC_LIST_Y + (s >= LC_LIST_ROWS ? s - LC_LIST_ROWS : s);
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

/* ---- the whole screen ---- */

/* The tiles of this screen: the box from the white frame tiles, in G3; the rule down the cell; the 16 quadrant
 * tiles of the 4 x characters and the 2 x characters of BIG2 */
static void def_tiles(void)
{
    const uint8_t *s = scr_tiledef(TL_FRAME_TL);
    uint8_t *d = scr_tiledef(TC_BOX), b, i, j;

    for (i = 0; i < 8; i++)
        for (j = 0; j < 32; j++, s++, d++) {
            b = *s;
            *d = (uint8_t)(((b & 0xF0) ? ART_G3 << 4 : 0) | ((b & 0x0F) ? ART_G3 : 0));
        }
    d = scr_tiledef(TC_VRULE);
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

static void draw_static(void)
{
    uint8_t i, x;

    def_tiles();
    scr_fill(0, 0, SCR_W, SCR_H, CH_SPACE, PAL_WHITE);
    for (x = 0; x < SCR_W; x++) {
        scr_tile(x, LC_RULE_Y, TL_RULE, PAL_WHITE);
        scr_tile(x, LC_FRULE_Y, TL_RULE, PAL_WHITE);
    }
    scr_text(LC_FPAGE_X, LC_FTEXT_Y, cards_btn == LET_P ? "SAVE  1 PAGE  PRESETS" : "GLO  1 PAGE  GLOBAL",
             PAL_G3);
    if (card->n) {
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
    if (button == LET_O)              /* C+O off TRACKS and DRUMS: SAVE pages, which C+P opens (plan 4 T15: five) */
        button = LET_P;
    if (app_screen == SCREEN_CARDS && button == cards_btn)
        return;
    cards_btn = button;
    card = button == LET_P ? &PRESETS : &GLOBAL;
    frame = 0;
    help_t = 0;
    redo = 1;
    app_screen = SCREEN_CARDS;
}

void cards_draw(const sl_view_t *v, uint8_t full)
{
    uint8_t i, sel, chg;
    int16_t val;

    cv = v;
    if (full || redo) {
        redo = 0;
        draw_static();
    }
    if (help_t && !--help_t)
        bar();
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

    if (a.k == ACT_REC && !card->n)
        a.k = ACT_DIAL_CHANGE;            /* ENTER loads the framed sound, as LEFT and RIGHT do */
    switch (a.k) {
    case ACT_HOME:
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
    if (rep && a.k == ACT_DIAL_CHANGE && cards_btn == LET_P)
        return 1;                         /* no repeated sound load (cards.h) */
    return cards_key(a, app_link.send);
}
