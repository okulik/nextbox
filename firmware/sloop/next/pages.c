/* SPDX-License-Identifier: GPL-3.0-only */
/* pages: see pages.h; the layouts are those of layout.h (PG_*), the image that of proto/sloop_page.h. No apostrophes
 * in this file (z88dk pragma pre-pass).
 *
 * The screen is made a row at a time: row() fills a row of 80 tiles and styles (spaces in PAL_WHITE unless drawn),
 * each part of the screen putting its cells for that row with emit(), then writes it through scr_tiles_diff, one
 * call per run of one style. So only the cells whose tile or style changed are written: a value, the cells of its
 * text; a graph, the columns whose height changed. Each new image makes rows 2..28 (the cards) again from the image;
 * the status bar and the footer are made each frame once the screen shows.
 *
 * zsdcc and the banked addresses (docs/next-memory.md): the tables of this bank are reached through pointers, and
 * the strings go straight to the calls. The variables are one struct in pages_ram.asm: zsdcc reaches its fields in
 * fewer bytes than locals or arguments, which keeps bank 33 under 8 KB. */
/* The screen bank SB_PAGES (screens.h): code and rodata, before the includes so the font table goes there too. */
#ifdef __SDCC
#pragma codeseg BANK_33
#pragma constseg BANK_33
#endif
#include <stdint.h>
#include <string.h>
#include "pages.h"
#include "scr.h"
#include "layout.h"
#include "names.h"
#include "shared.h"
#include "applink.h"
#include "kbd.h"
#include "../proto/sloop_cmd.h"
#include "../proto/sloop_page.h"
#include "sloop_font46.h"
#ifdef PAGES_CANNED
#include "sloop_canned.h"
#endif

#define OCT0  48                  /* kbd_base at octave 0 (cards.c) */
#define SC_S  0                   /* small: the app font, 1 x 1 cells a character */
#define SC_M  1                   /* medium: the 4 x 6 font on the quadrant tiles, 2 x 3 */
#define SC_B  2                   /* big: unscii at 4 x on the quadrant tiles, 4 x 4 */
#define MSG_FRAMES 75             /* 1.5 s: a message over the status bar (cards.c, TRACKS_HELP_FRAMES) */

uint8_t pages_btn;

/* The variables of the screen. On the Next they are pages_ram (pages_ram.asm), PAGES_RAM bytes in bank 33 after the
 * image (pages_img, SLG_MAX bytes): only the code of pages.c reads them, with the bank mapped (main maps it before
 * every call here). Zero when the app starts. */
typedef struct {
    uint8_t seq;                  /* pg_fetch: the seq of the image copied last */
    uint8_t ok;                   /* pages_img holds a whole image of pages_btn that has a layout */
    uint8_t shown;                /* it is drawn: the screen is this one */
    uint8_t redo;                 /* the next image draws in full: the tiles and the rules */
    uint8_t frame;                /* the value in the white frame, card x 4 + place (plan 5b task 5 moves it) */
    uint8_t play;                 /* the transport tiles defined for SLS_F_PLAYING (1) or not (0) */
    uint8_t help_t;               /* frames the message of pages_help stays */
    const char *help_msg, *status_msg;
    uint8_t *t, *p;               /* the row being made (row): its tiles and styles */
    uint8_t x, pal;               /* where emit puts the next cell, in which style */
    const uint8_t *lay, *card;    /* the card of qrect and grect: its PG_CARD bytes, its part of the image */
    uint8_t qx, qy, qw, qh;       /* a quarter (qrect) or a graph (grect) */
    uint8_t c;                    /* the index of that card */
#ifdef PAGES_CANNED
    uint8_t can, can_up;          /* the canned image to show, the one in pages_img + 1 */
#endif
} pg_t;
#ifdef __SDCC
#define PAGES_RAM 32              /* the bytes of pages_ram in pages_ram.asm: at least sizeof (pg_t), checked here */
typedef char pg_fits[sizeof(pg_t) <= PAGES_RAM ? 1 : -1];
extern pg_t pages_ram;
extern uint8_t pages_img[SLG_MAX];
#else
static pg_t pages_ram;
static uint8_t pages_img[SLG_MAX];
#endif
#define S pages_ram

static const uint8_t LAYOUTS[] = { PG_LAYOUTS };
static const char BTN_NAME[] = "ENV\0LFO\0FX\0SEL\0EDIT\0ARP\0GLO\0HOME";
/* The tiles drawn from bit rows (8 rows, MSB left): the box (corners TL TR BL BR, across, down; lines through the
 * middle of the cell), the keys of the scale (the cap with the stem on the right, on the left; the stems) and the
 * two tiles of the transport, stopped and playing */
static const uint8_t SHAPES[14][8] = {
    { 0, 0, 0, 0x1F, 0x18, 0x18, 0x18, 0x18 }, { 0, 0, 0, 0xF8, 0x18, 0x18, 0x18, 0x18 },
    { 0x18, 0x18, 0x18, 0x1F, 0, 0, 0, 0 }, { 0x18, 0x18, 0x18, 0xF8, 0, 0, 0, 0 },
    { 0, 0, 0, 0xFF, 0, 0, 0, 0 }, { 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18 },
    { 0xFF, 0xFF, 3, 3, 3, 3, 3, 3 }, { 0xFF, 0xFF, 0xC0, 0xC0, 0xC0, 0xC0, 0xC0, 0xC0 },
    { 3, 3, 3, 3, 3, 3, 3, 3 }, { 0xC0, 0xC0, 0xC0, 0xC0, 0xC0, 0xC0, 0xC0, 0xC0 },
    { 0, 0, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0 }, { 0, 0, 0xF0, 0xF0, 0xF0, 0xF0, 0xF0, 0 },
    { 0, 0x38, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x38 }, { 0, 0, 0, 0xE0, 0xFC, 0xE0, 0, 0 },
};

/* ---- making a row ---- */

static void pen(uint8_t x, uint8_t pal)
{
    S.x = x;
    S.pal = pal;
}

/* A cell at the pen, which moves on */
static void emit(uint8_t tile)
{
    if (S.x < SCR_W) {
        S.t[S.x] = tile;
        S.p[S.x] = S.pal;
    }
    S.x++;
}

/* The length of the text in a field of n bytes (NUL padded, no NUL when full) */
static uint8_t flen(const uint8_t *s, uint8_t n)
{
    uint8_t i = 0;

    while (i < n && s[i])
        i++;
    return i;
}

/* The cells across and down a character takes at scale sc */
static uint8_t cw(uint8_t sc)
{
    return sc == SC_B ? 4 : (uint8_t)(sc + 1);
}

static uint8_t ch(uint8_t sc)
{
    return sc == SC_B ? 4 : sc == SC_M ? 3 : 1;
}

/* The 4 x 6 font. A function: zsdcc takes the high byte of a banked address it adds to in line, which z80asm
 * refuses (docs/next-memory.md) */
static const uint8_t *font46(void)
{
    return &sl_font46[0][0];
}

/* Row r of the n characters of s at scale sc. Big and medium: each cell is 2 x 2 pixels of the glyph, one of the
 * quadrant tiles (cards.c big4), the empty one the space. */
static void text(const uint8_t *s, uint8_t n, uint8_t sc, uint8_t r)
{
    const uint8_t *g;
    uint8_t c, a, b, k, q;

    for (; n; n--) {
        c = *s++;
        if (c < 32 || c > 127)
            c = 32;
        if (sc == SC_S) {
            emit((uint8_t)(c - 32));
            continue;
        }
        k = 4;
        g = scr_font8(c);
        if (sc == SC_M) {
            k = 2;
            g = font46() + (uint16_t)(c - 32) * 6;
        }
        g += 2 * r;
        a = g[0];
        b = g[1];
        for (; k; k--) {
            q = (uint8_t)(((a >> 4) & 0x0C) | (b >> 6));
            emit(q ? (uint8_t)(PG_TQUAD + q) : 0);
            a = (uint8_t)(a << 2);
            b = (uint8_t)(b << 2);
        }
    }
}

/* s, a NUL ended string, at most n characters */
static void str(const char *s, uint8_t n)
{
    text((const uint8_t *)s, flen((const uint8_t *)s, n), SC_S, 0);
}

/* ---- the layout of the image ---- */

static const uint8_t *img_card(uint8_t c)
{
    return pages_img + SLG_CARD(c);
}

/* The cards of the layout of the image (PG_CARD_LEN bytes each), 0 when it has none */
static const uint8_t *img_layout(void)
{
    const uint8_t *p = LAYOUTS;

    while (*p != PG_END) {
        if (p[0] == pages_img[SLG_H_BTN] && p[1] == pages_img[SLG_H_NCARDS])
            return p + 2;
        p += 2 + PG_CARD_LEN * p[1];
    }
    return 0;
}

/* Card c at l (its PG_CARD bytes): S.c, S.lay and S.card */
static void card_at(uint8_t c, const uint8_t *l)
{
    S.c = c;
    S.lay = l;
    S.card = img_card(c);
}

/* The quarter of place i of the card (S.q*): the values are the inside of the box but the graph, 2 x 2 as the knobs
 * sit, the left and top quarters the larger; a card of one value has them all */
static void qrect(uint8_t i)
{
    const uint8_t *l = S.lay;
    uint8_t g = (uint8_t)(l[4] >> 4), w, h, k;

    S.qx = (uint8_t)(l[0] + 1);
    S.qy = (uint8_t)(l[1] + 1);
    w = (uint8_t)((g == PG_G_RIGHT ? l[5] : l[2]) - S.qx);
    h = (uint8_t)((g == PG_G_BELOW ? l[5] : l[3]) - S.qy);
    if (S.card[SLG_C_NVALS] != 1) {
        k = (uint8_t)((w + 1) >> 1);
        if (i & 1) {
            S.qx = (uint8_t)(S.qx + k);
            k = (uint8_t)(w - k);
        }
        w = k;
        k = (uint8_t)((h + 1) >> 1);
        if (i & 2) {
            S.qy = (uint8_t)(S.qy + k);
            k = (uint8_t)(h - k);
        }
        h = k;
    }
    S.qw = w;
    S.qh = h;
}

/* The graph of the card (S.q*): beside the values (PG_G_RIGHT) or under them */
static void grect(void)
{
    const uint8_t *l = S.lay;

    S.qx = (uint8_t)(l[0] + 1);
    S.qy = l[5];
    if ((l[4] >> 4) == PG_G_RIGHT) {
        S.qx = l[5];
        S.qy = (uint8_t)(l[1] + 1);
    }
    S.qw = (uint8_t)(l[2] - S.qx);
    S.qh = (uint8_t)(l[3] - S.qy);
}

uint8_t pages_rect(uint8_t idx, pg_rect_t *r)
{
    uint8_t c = (uint8_t)(idx >> 2);

    if (!S.ok || !S.shown || c >= pages_img[SLG_H_NCARDS])
        return 0;
    card_at(c, img_layout() + PG_CARD_LEN * c);
    if (S.card[SLG_C_NVALS] == 1 && (idx & 3))
        return 0;
    qrect((uint8_t)(idx & 3));
    r->x = S.qx;
    r->y = S.qy;
    r->w = S.qw;
    r->h = S.qh;
    return 1;
}

/* ---- the cards ---- */

/* Row r of quarter i (S.q*) of the card: its label in the colour of knob i, its value in G4 (white in the frame) and
 * its unit in G3, centred. The rows come from the scales of the card (PG_SC_*); a value too wide steps down (big to
 * medium, the unit small, the value small, no unit, cut) at the bottom of the same rows. */
static void quarter_row(uint8_t i, uint8_t r)
{
    const uint8_t *v = S.card + SLG_C_VAL(i);
    uint8_t sc = (uint8_t)(S.lay[4] & 0x0F), ln, tn, un, ls, vs, us, lh, lc, lw, vb, vh, vw, uh, uw, top, w;

    if (v[SLG_V_FLAGS] & SLG_VF_EMPTY)
        return;
    ln = flen(v + SLG_V_LABEL, SLG_LABEL_LEN);
    tn = flen(v + SLG_V_TEXT, SLG_TEXT_LEN);
    un = flen(v + SLG_V_UNIT, SLG_UNIT_LEN);
    us = ls = sc == PG_SC_MED ? SC_S : SC_M;
    lh = ch(ls);
    if ((uint8_t)(ln * cw(ls)) > S.qw)
        ls = SC_S;
    if (ln > S.qw)
        ln = S.qw;
    lw = cw(ls);
    lc = (uint8_t)(lh - ch(ls));              /* the rows of the label band above the label */
    vs = sc == PG_SC_BIG ? SC_B : SC_M;
    vb = ch(vs);
    for (;;) {
        vw = cw(vs);
        uw = cw(us);
        w = (uint8_t)(tn * vw);
        if (un)
            w = (uint8_t)(w + 1 + (uint8_t)(un * uw));
        if (w <= S.qw)
            break;
        if (vs == SC_B)
            vs = SC_M;
        else if (us == SC_M)
            us = SC_S;
        else if (vs == SC_M)
            vs = SC_S;
        else if (un)
            un = 0;
        else
            tn--;
    }
    vh = (uint8_t)(vb - ch(vs));              /* the rows of the value band above the value, the unit */
    uh = (uint8_t)(vb - ch(us));
    top = (uint8_t)(lh + vb);
    top = S.qh > top ? (uint8_t)(S.qh - top) : 0;
    sc = top >= 3;                            /* a row between label and value when there are 3 to spare */
    r = (uint8_t)(r - ((uint8_t)(top - sc) >> 1));     /* rows above the label wrap to past every test */
    if (r < lh) {
        if (r >= lc) {
            pen((uint8_t)(S.qx + ((uint8_t)(S.qw - (uint8_t)(ln * lw)) >> 1)), PAL_T(i));
            text(v + SLG_V_LABEL, ln, ls, (uint8_t)(r - lc));
        }
        return;
    }
    r = (uint8_t)(r - lh - sc);
    if (r >= vb)
        return;
    pen((uint8_t)(S.qx + ((uint8_t)(S.qw - w) >> 1)), (uint8_t)(4 * S.c + i) == S.frame ? PAL_WHITE : PAL_G4);
    if (r >= vh)
        text(v + SLG_V_TEXT, tn, vs, (uint8_t)(r - vh));
    else
        S.x = (uint8_t)(S.x + (uint8_t)(tn * vw));
    if (un && r >= uh) {
        S.x++;
        S.pal = PAL_G3;
        text(v + SLG_V_UNIT, un, us, (uint8_t)(r - uh));
    }
}

/* The tile of cell b (from the bottom) of a column px pixels high */
static uint8_t lvl(uint16_t px, uint8_t b)
{
    uint8_t f;

    if (px <= 8 * b)
        return 0;
    f = px - 8 * b >= 8 ? 8 : (uint8_t)(px - 8 * b);
    return (uint8_t)(PG_TLEVEL + f - 1);
}

/* A height 0..SLG_CURVE_TOP in pixels of h rows */
static uint16_t hpx(uint8_t t, uint8_t h)
{
    if (t > SLG_CURVE_TOP)
        t = SLG_CURVE_TOP;
    return (uint16_t)(((uint16_t)t * h * 8 + SLG_CURVE_TOP / 2) / SLG_CURVE_TOP);
}

/* The graph being drawn (graph_row): its data, columns, rows, the row from the bottom, the cell made (tile, style) */
#define G_D   (S.card + SLG_C_GDATA)

/* Cell r (from the top) of column cx of the iw columns and ih rows of a graph, its style in S.pal (the track colour
 * when it comes in) */
typedef uint8_t (*col_t)(uint8_t cx, uint8_t iw, uint8_t ih, uint8_t r);

/* The curve: each column the point nearest it of the 32 */
static uint8_t curve_col(uint8_t cx, uint8_t iw, uint8_t ih, uint8_t r)
{
    return lvl(hpx(G_D[iw > 1 ? (uint8_t)(((uint16_t)cx * 31 + (iw - 1) / 2) / (iw - 1)) : 0], ih),
               (uint8_t)(ih - 1 - r));
}

/* Bit k of the 16-bit mask at the start of the data (the slicer steps, the notes of the scale) */
static uint8_t gbit(uint8_t k)
{
    return (uint8_t)((G_D[k >> 3] >> (k & 7)) & 1);
}

/* Bars: [0] n (at most 8), [1..n] the heights, one column each, spread evenly */
static uint8_t bar_col(uint8_t cx, uint8_t iw, uint8_t ih, uint8_t r)
{
    const uint8_t *d = G_D;
    uint8_t b = (uint8_t)(ih - 1 - r);
    uint8_t n = d[0] > 8 ? 8 : d[0], k;

    for (k = 0; k < n; k++)
        if (cx == (uint8_t)(((uint16_t)(2 * k + 1) * iw) / (2 * n)))
            return lvl(hpx(d[1 + k], ih), b);
    return 0;
}

/* The slicer: 16 steps over all rows but the last, a closed step dim as high as DEPTH leaves open (STUT all of it,
 * OFF every step dim); in the last row the step playing. S.pal is the style of the cell. */
static uint8_t step_col(uint8_t cx, uint8_t iw, uint8_t ih, uint8_t r)
{
    const uint8_t *d = G_D;
    uint8_t b = (uint8_t)(ih - 1 - r);
    uint16_t px;
    uint8_t k, on;

    for (k = 0; k < 16; k++)
        if (cx == (uint8_t)(((uint16_t)k * iw) >> 4))
            break;
    if (k == 16)
        return 0;
    if (!b) {
        S.pal = PAL_WHITE;
        return d[3] && k == d[2] ? TL_PLAYHEAD : 0;
    }
    on = gbit(k);
    px = (uint16_t)(ih - 1) * 8;
    if (!on && d[3] != 2)
        px = px * (uint16_t)(127 - (d[4] & 127)) / 127;
    if (!on || !d[3])
        S.pal = PAL_G3;
    return lvl(px, (uint8_t)(b - 1));
}

/* The scale: 12 keys of two columns, a cap and a stem, the black keys higher; the root white, the scale in the track
 * colour, the rest dim. r is the row from the top. */
static uint8_t key_col(uint8_t cx, uint8_t iw, uint8_t ih, uint8_t r)
{
    const uint8_t *d = G_D;
    uint8_t k, x, cap;

    for (k = 0; k < 12; k++) {
        x = (uint8_t)(((uint16_t)k * iw) / 12);
        if (cx == x || cx == x + 1)
            break;
    }
    if (k == 12)
        return 0;
    if (!gbit(k))
        S.pal = PAL_G3;
    else if (k == d[2])
        S.pal = PAL_WHITE;
    cap = ((0x54A >> k) & 1) ? 0 : (uint8_t)(ih >> 1);   /* the row of its cap */
    if (r < cap || r > (cap ? ih - 1 : ih >> 1))
        return 0;
    return (uint8_t)(PG_TKEY + (cx != x) + (r == cap ? 0 : 2));
}

/* By SLG_GR_* (a table: zsdcc mis-handles a chain of tests of one value, warning 110, as keys.c says) */
static const col_t COLS[4] = { curve_col, bar_col, step_col, key_col };

/* Row r of the graph of the card (S.q*), in the colour of the selected track. Its columns: under the values all the
 * rows less a column each side, beside them all the columns but the last less a row at the top and the bottom. */
static void graph_row(uint8_t r)
{
    const col_t *f = COLS;
    uint8_t ty = S.card[SLG_C_GRAPH], below = (S.lay[4] >> 4) == PG_G_BELOW, pal = PAL_T(pages_img[SLG_H_TRACK] & 3);
    uint8_t iw = (uint8_t)(S.qw - 1 - below), ih = below ? S.qh : (uint8_t)(S.qh - 2), cx, t;

    r = (uint8_t)(r - !below);
    if (r >= ih || ty < SLG_GR_CURVE || ty > SLG_GR_SCALE)
        return;
    f += ty - 1;
    for (cx = 0; cx < iw; cx++) {
        S.pal = pal;
        t = (*f)(cx, iw, ih, r);
        S.x = (uint8_t)(S.qx + below + cx);
        if (!t)
            S.pal = PAL_WHITE;
        emit(t);
    }
}

/* Row y of card c at l (its PG_CARD bytes): the top border with the title (white on the card with the frame, which
 * has a G3 box; the others G4 and G2) and the GLOBAL tag of a song card (not on GLO, all of whose cards are of the
 * song), the bottom border, or the sides with the quarters and the graph between them */
static void card_row(uint8_t c, const uint8_t *l, uint8_t y)
{
    uint8_t x1 = l[2], t0 = (uint8_t)(S.frame >> 2) == c ? PG_TBOX3 : PG_TBOX2, n, i, tag;

    card_at(c, l);
    pen(l[0], PAL_WHITE);
    if (y == l[1] || y == l[3]) {
        tag = (S.card[SLG_C_FLAGS] & SLG_CF_GLOBAL) && pages_btn != SLG_B_GLO && y == l[1];
        emit(y == l[1] ? t0 : (uint8_t)(t0 + 2));
        if (y == l[1]) {
            emit(0);
            n = flen(S.card + SLG_C_TITLE, SLG_TITLE_LEN);
            i = (uint8_t)(x1 - l[0] - 3);
            if (tag)
                i = (uint8_t)(i - 9);
            S.pal = t0 == PG_TBOX3 ? PAL_WHITE : PAL_G4;
            text(S.card + SLG_C_TITLE, n > i ? i : n, SC_S, 0);
            S.pal = PAL_WHITE;
            emit(0);
        }
        while (S.x < x1)
            emit((uint8_t)(t0 + 4));
        emit(y == l[1] ? (uint8_t)(t0 + 1) : (uint8_t)(t0 + 3));
        if (tag) {
            pen((uint8_t)(x1 - 8), PAL_HELP);
            str(" GLOBAL ", 8);
        }
        return;
    }
    emit((uint8_t)(t0 + 5));
    pen(x1, PAL_WHITE);
    emit((uint8_t)(t0 + 5));
    for (i = 0; i < (S.card[SLG_C_NVALS] == 1 ? 1 : SLG_NVALS_MAX); i++) {
        qrect(i);
        if ((uint8_t)(y - S.qy) < S.qh)
            quarter_row(i, (uint8_t)(y - S.qy));
    }
    if (l[4] >> 4) {
        grect();
        if ((uint8_t)(y - S.qy) < S.qh)
            graph_row((uint8_t)(y - S.qy));
    }
}

/* ---- the status bar and the footer (cards.c) ---- */

static const char *btn_name(uint8_t btn)
{
    const char *s = BTN_NAME;

    while (btn-- && *s)
        s += strlen(s) + 1;
    return s;
}

/* Row 0: the transport, BPM, the octave, TRACK and its number on its colour, the button; or the message */
static void bar(const sl_view_t *v)
{
    uint8_t sel = v ? (uint8_t)(v->sel & 3) : 0;
    int8_t oct = !v || sel == SLC_DRUMS ? 0 : (int8_t)(((int16_t)kbd_base - OCT0) / 12);
    char n[7];

    if (S.help_t || S.status_msg) {
        pen(1, PAL_WHITE);
        str(S.help_t ? S.help_msg : S.status_msg, SCR_W - 1);
        return;
    }
    pen(LC_PLAY_X, PAL_WHITE);
    emit(PG_TPLAY);
    emit((uint8_t)(PG_TPLAY + 1));
    pen(LC_BPM_X, PAL_G4);
    str("BPM", 3);
    if (v) {
        pen(LC_BPM_X + 4, PAL_G4);
        str(sh_int(n, v->bpm), 4);
    }
    if (oct) {
        pen(LC_OCT_X, PAL_G3);
        str("OCT", 3);
        pen(LC_OCT_X + 4, PAL_G4);
        emit(oct < 0 ? 45 - 32 : 43 - 32);               /* minus or plus */
        emit((uint8_t)(16 + (oct < 0 ? -oct : oct)));
    }
    pen(LC_TRACK_X, PAL_G3);
    str("TRACK", 5);
    if (v) {
        pen(LC_TTILE_X, PAL_INV_T(sel));
        emit(0);
        emit((uint8_t)(CH_1 - 32 + sel));
        emit(0);
    }
    pen(LC_BUTTON_X, PAL_WHITE);
    str(btn_name(pages_btn), SCR_W - LC_BUTTON_X);
}

/* Row 30: the steps of the selected track, white where it plays */
static void steps(const sl_view_t *v)
{
    const sl_track_t *t = &v->trk[v->sel & 3];
    uint8_t len = t->slen < 0 ? 0 : t->slen > 64 ? 64 : (uint8_t)t->slen, j;

    for (j = 0; j < len; j++) {
        pen(LC_FSTEP_X(j), t->pos == (int8_t)j ? PAL_WHITE : PAL_T(v->sel & 3));
        emit(t->pos == (int8_t)j || ((t->occ[j >> 3] >> (j & 7)) & 1) ? TL_STEP_ON : TL_STEP_OFF);
    }
}

/* Row 31: the engine (white) and sound (G4) of the selected track, then the button, its pages and the title of the
 * card with the frame (G3) */
static void ftext(const sl_view_t *v)
{
    uint8_t sel = v ? (uint8_t)(v->sel & 3) : 0, n = pages_img[SLG_H_NCARDS];
    const char *e = v && sel != SLC_DRUMS ? nm_engine(v->trk[sel].engine) : 0;
    const uint8_t *tt = img_card((uint8_t)(S.frame >> 2)) + SLG_C_TITLE;
    char b[7];

    pen(LC_FENGINE_X, PAL_WHITE);
    if (v && sel == SLC_DRUMS)
        str("DRUM", 4);                                  /* the drum track (cards.c, inventory W4) */
    else if (e)
        str(e, 20);
    if (v) {
        S.x++;
        S.pal = PAL_G4;
        str(nm_sound(sel, v->trk[sel].sound), (uint8_t)(LC_FPAGE_X - 1 - S.x));
    }
    pen(LC_FPAGE_X, PAL_G3);
    str(btn_name(pages_btn), 4);
    S.x = (uint8_t)(S.x + 2);
    str(sh_int(b, n), 1);
    if (n == 1)
        str(" PAGE  ", 7);
    else
        str(" PAGES  ", 8);
    text(tt, flen(tt, SLG_TITLE_LEN), SC_S, 0);
}

/* Row y of the screen, made and written */
static void row(uint8_t y, const sl_view_t *v)
{
    uint8_t t[SCR_W], p[SCR_W], c, e;
    const uint8_t *l;

    S.t = t;
    S.p = p;
    memset(t, 0, SCR_W);
    memset(p, PAL_WHITE, SCR_W);
    if (y == LC_BAR_Y) {
        bar(v);
    } else if (y == LC_RULE_Y || y == LC_FRULE_Y) {
        memset(t, TL_RULE, SCR_W);
    } else if (y == LC_FSTEP_Y) {
        if (v)
            steps(v);
    } else if (y == LC_FTEXT_Y) {
        ftext(v);
    } else {
        for (c = 0, l = img_layout(); c < pages_img[SLG_H_NCARDS]; c++, l += PG_CARD_LEN)
            if (y >= l[1] && y <= l[3])
                card_row(c, l, y);
    }
    for (c = 0; c < SCR_W; c = e) {             /* a call a run of one style */
        for (e = (uint8_t)(c + 1); e < SCR_W && p[e] == p[c]; e++)
            ;
        scr_tiles_diff(c, y, t + c, (uint8_t)(e - c), p[c]);
    }
}

/* ---- the tiles ---- */

/* Tile t from 8 bit rows r (MSB left): colour index c on 0 */
static void def_bits(uint8_t t, const uint8_t *r, uint8_t c)
{
    uint8_t *d = scr_tiledef(t), i, k, b;

    for (i = 0; i < 8; i++)
        for (b = *r++, k = 0; k < 4; k++, b = (uint8_t)(b << 2))
            *d++ = (uint8_t)(((b & 0x80) ? c << 4 : 0) | ((b & 0x40) ? c : 0));
}

/* The transport: a white triangle when playing, a G4 square when stopped (cards.c), 16 x 8 pixels from x 2 (SHAPES) */
static void transport(uint8_t playing)
{
    const uint8_t *s = &SHAPES[10][0];

    S.play = playing;
    if (playing)
        s += 16;
    def_bits(PG_TPLAY, s, playing ? ART_WHITE : ART_G4);
    def_bits((uint8_t)(PG_TPLAY + 1), s + 8, playing ? ART_WHITE : ART_G4);
}

static void def_tiles(void)
{
    uint8_t r[8], q, i;
    const uint8_t *s = &SHAPES[0][0];

    for (i = 0; i < 6; i++, s += 8) {
        def_bits((uint8_t)(PG_TBOX3 + i), s, ART_G3);
        def_bits((uint8_t)(PG_TBOX2 + i), s, ART_G2);
    }
    for (i = 0; i < 4; i++, s += 8)
        def_bits((uint8_t)(PG_TKEY + i), s, ART_INK);
    for (q = 0; q < 16; q++) {
        memset(r, ((q & 8) ? 0xF0 : 0) | ((q & 4) ? 0x0F : 0), 4);
        memset(r + 4, ((q & 2) ? 0xF0 : 0) | ((q & 1) ? 0x0F : 0), 4);
        def_bits((uint8_t)(PG_TQUAD + q), r, ART_INK);
    }
    for (q = 0; q < 8; q++) {
        memset(r, 0, 8);
        memset(r + 7 - q, 0xFE, q + 1);                 /* a column of 7 pixels: a gap to the next */
        def_bits((uint8_t)(PG_TLEVEL + q), r, ART_INK);
    }
    transport(0);
}

/* ---- the screen ---- */

/* 1 when pages_img holds an image of pages_btn with a layout */
static uint8_t valid(void)
{
    return pages_img[SLG_H_VER] == SLG_VER && pages_img[SLG_H_BTN] == pages_btn && img_layout() != 0;
}

#ifdef PAGES_CANNED
/* The canned image k (sloop_canned.h: the images one after the other, a run of zeros as 0 and its length) */
static const uint8_t *canned_at(void)
{
    return PG_CANNED;             /* functions: zsdcc stores a banked address in a local a byte at a time, the high */
}                                 /* byte of which z80asm refuses (font46) */

static uint8_t *img_at(void)
{
    return pages_img;
}

static void canned(uint8_t k)
{
    const uint8_t *s = canned_at();
    uint8_t *d;
    uint16_t n, len;
    uint8_t z;

    for (k++; k; k--)
        for (d = img_at(), n = 0, len = SLG_HDR; n < len;) {
            if (*s) {
                *d++ = *s++;
                n++;
            } else {
                for (z = s[1], s += 2; z; z--, n++)
                    *d++ = 0;
            }
            if (n > SLG_H_NCARDS)
                len = (uint16_t)SLG_CARD(pages_img[SLG_H_NCARDS]);
        }
}

extern uint8_t app_full_ms;
#endif

void pages_open(uint8_t btn)
{
    pages_btn = btn;
    S.seq = S.ok = S.shown = S.frame = S.help_t = 0;
    S.redo = 1;
}

void pages_draw(const sl_view_t *v, uint8_t full)
{
    uint8_t y, got;
#ifdef PAGES_CANNED
    uint8_t t0 = (uint8_t)kbd_ticks;

    got = S.can_up != S.can + 1;
    if (got) {
        canned(S.can);
        S.can_up = (uint8_t)(S.can + 1);
        pages_btn = pages_img[SLG_H_BTN];
        S.redo = 1;
    }
#else
    y = pages_img[SLG_H_VER];
    pages_img[SLG_H_VER] = 0;     /* a copy writes it: so a copy that tore is told from none */
    got = pg_fetch(pages_img, SLG_MAX, &S.seq);
    if (!got && !pages_img[SLG_H_VER])
        pages_img[SLG_H_VER] = y;
    else if (!got)
        S.ok = 0;                 /* torn: pages_img is not whole */
#endif
    if (got)
        S.ok = valid();
    if (full)
        S.redo = 1;
    if (S.help_t && !--S.help_t)
        S.help_msg = 0;
    if (S.ok && (got || S.redo)) {
        if (S.redo || !S.shown) {
            def_tiles();
            row(LC_RULE_Y, v);
            row(LC_FRULE_Y, v);
        }
        for (y = LC_RULE_Y + 1; y < LC_FRULE_Y; y++)
            row(y, v);
        S.shown = 1;
        S.redo = 0;
    }
    if (!S.shown)
        return;                   /* the screen before stays until the first image */
    y = v && (v->flags & SLS_F_PLAYING);
    if (y != S.play)
        transport(y);
    row(LC_BAR_Y, v);
    row(LC_FSTEP_Y, v);
    if (S.ok)
        row(LC_FTEXT_Y, v);
#ifdef PAGES_CANNED
    if (got)
        app_full_ms = (uint8_t)((uint8_t)kbd_ticks - t0);
#endif
}

void pages_tab_draw(const sl_view_t *v, sl_diff_t diff, uint8_t full)
{
    (void)diff;
    pages_draw(v, full);
}

uint8_t pages_tab_key(act_t a, uint8_t rep)
{
    (void)rep;
#ifdef PAGES_CANNED
    if (a.k == ACT_PLAY) {        /* SPACE: the next canned image */
        S.can = (uint8_t)((S.can + 1) % PG_CANNED_N);
        return 1;
    }
#else
    (void)a;
#endif
    return 0;
}

void pages_help(const char *msg)
{
    S.help_msg = msg;
    S.help_t = msg ? MSG_FRAMES : 0;
}

void pages_status(const char *msg)
{
    S.status_msg = msg;
}

void pages_leave(void)
{
    S.shown = S.ok = 0;
}
