/* SPDX-License-Identifier: GPL-3.0-only */
/* pages: see pages.h; the layouts are those of layout.h (PG_*), the image that of proto/sloop_page.h. No apostrophes
 * in this file (z88dk pragma pre-pass).
 *
 * Each part of the screen is drawn whole on its own: a quarter (a value), a graph, the borders of a card, the status
 * bar, a row of the footer. A part is made a row at a time in the line buffer (pages_line: tiles and styles, spaces
 * in PAL_WHITE unless drawn) and written through scr_tiles_diff, a call a run of one style, so only the cells whose
 * tile or style changed are written. The parts of a card cover it, and the cards rows 2..28, so no clear is needed.
 * A full draw makes every card; an image that differs from the one drawn (pages_old) only in values or graph data
 * makes only those quarters and graphs (update); a new title, count or graph kind makes its card. Each part works
 * out its layout once (a graph its columns once), then makes its rows: the full draw of plan 5b task 4 made every
 * row from scratch and took 160 to 230 ms on the KS3. When the white frame moves, the quarters it left and took are
 * made again, and the borders of their cards when the card changed (reframe).
 *
 * zsdcc: the tables of this bank are reached through pointers and the strings go straight to the calls (a banked
 * address split into bytes is refused by z80asm, docs/next-memory.md); byte arithmetic is cast to uint8_t (an int
 * product or compare costs a shift loop and a signed test); the graph kinds go through a table of functions (a chain
 * of tests of one value hits warning 110). */
/* The screen bank SB_PAGES (screens.h): code and rodata, before the includes so the tables go there too. */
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
#include "screens.h"              /* app_link, app_screen (cards.h) */
#include "mouse.h"                /* HIT_NONE */
#include "../proto/sloop_cmd.h"
#include "../proto/sloop_page.h"
#ifdef PAGES_CANNED
#include "sloop_canned.h"
#endif

#define OCT0  48                  /* kbd_base at octave 0 (cards.c) */
#define SC_S  0                   /* small: the app font, 1 x 1 cells a character */
#define SC_M  1                   /* medium: the app font twice as tall, 1 x 2 (the tall glyph cache) */
#define SC_B  2                   /* big: unscii at 4 x on the quadrant tiles, 4 x 4 */
#define MSG_FRAMES 75             /* 1.5 s: a message over the status bar (cards.c, TRACKS_HELP_FRAMES) */
#define G_STEP 0x80               /* a graph column (pages_gcol): a slicer step, */
#define G_PLAY 0x40               /* the step playing, */
#define G_KEY  0x20               /* a key of the scale (+ 1: its right column) */
#define NCHARS 96                 /* ASCII 32..127 */
#define NIDX   (4 * SLG_NCARDS_MAX)   /* the value indexes, card x 4 + place */
#define NONE   0xFF
/* The buttons that have nothing for the drum track (row 175): ENV, LFO, SEL and ARP */
#define NO_DRUM(b) ((uint8_t)((1 << SLG_B_ENV | 1 << SLG_B_LFO | 1 << SLG_B_SEL | 1 << SLG_B_ARP) >> (b)) & 1)

uint8_t pages_btn, pages_from;

/* The variables of the screen: pages_ram, in bank 33 (pages_ram.asm), zero when the app starts. Only the code of
 * pages.c reads them, with the bank mapped (main maps it before every call here). */
typedef struct {
    uint8_t ok;                   /* pages_img holds a whole image of pages_btn that has a layout */
    uint8_t shown;                /* an image is drawn (pages_old): the screen is this one */
    uint8_t redo;                 /* the next image draws in full: the tiles, the rules, every card */
    uint8_t frame;                /* the value in the white frame, card x 4 + place */
    uint8_t fdrawn;               /* the value the frame is drawn on */
    uint8_t pidx;                 /* the value the steps not sent yet were made on, */
    int8_t pend;                  /* and their sum (-127..127; on pages_btn) */
    uint8_t play;                 /* the transport tiles defined for SLS_F_PLAYING (1) or not (0) */
    uint8_t help_t;               /* frames the message of pages_help stays */
    const char *help_msg, *status_msg;
    uint8_t x, pal;               /* where emit puts the next cell of the line, in which style */
    const uint8_t *lay, *card;    /* the card drawn: its PG_CARD bytes, its part of the image */
    uint8_t c;                    /* and its index */
    uint8_t qx, qy, qw, qh;       /* a quarter (qrect) or a graph (grect); lay .. qh kept by sweep_now (QKEEP) */
    uint8_t gf;                   /* the G_* of the graph column being worked out */
    uint8_t tall_ok;              /* pages_tall and pages_pair hold the cache (they start as whatever page 67 held) */
    uint8_t swept;                /* sweep ran for the image being drawn */
    uint8_t ln, tn, un, vs, us, w;   /* the layout of a quarter (qlayout) */
#ifdef PAGES_CANNED
    uint8_t can, can_up;          /* the canned image to show, the one in pages_img + 1 */
    uint8_t tick, tick_f;         /* the held arrow it plays after each: changes left, frames to the next */
#endif
} pg_t;
/* The image (pages_img, where pg_fetch copies), the image drawn (pages_old), the line being made (pages_line: 80
 * cells of tile and style), the columns of the graph being drawn (pages_gcol: 80 heights, 80 styles, 80 G_*), the
 * tall glyph cache (pages_tall: per character its pair + 1, 0 none, bit 7 the mark of need; pages_pair: per pair its
 * character - 32, 0 free) and the seq of pg_fetch (pages_seq, outside slot 6 as pg_fetch wants): on the Next in the
 * second page of bank 33, slot 7 (pages_ram.asm). */
#ifdef __SDCC
#define PAGES_RAM 48              /* the bytes of pages_ram in pages_ram.asm: at least sizeof (pg_t), checked here */
typedef char pg_fits[sizeof(pg_t) <= PAGES_RAM ? 1 : -1];
extern pg_t pages_ram;
extern uint8_t pages_img[SLG_MAX], pages_old[SLG_MAX], pages_line[2 * SCR_W], pages_gcol[3 * SCR_W];
extern uint8_t pages_tall[NCHARS], pages_pair[PG_NTALL], pages_seq;
#else
static pg_t pages_ram;
static uint8_t pages_img[SLG_MAX], pages_old[SLG_MAX], pages_line[2 * SCR_W], pages_gcol[3 * SCR_W];
static uint8_t pages_tall[NCHARS], pages_pair[PG_NTALL], pages_seq;
#endif
#define S  pages_ram
#define QKEEP (2 * sizeof(const uint8_t *) + 5)
#define L  pages_line              /* the line: each cell its tile, then its style (row_diff) */
#define GH pages_gcol
#define GP (pages_gcol + SCR_W)
#define GF (pages_gcol + 2 * SCR_W)

static const uint8_t LAYOUTS[] = { PG_LAYOUTS };
static const char BTN_NAME[] = "ENV\0LFO\0FX\0SEL\0EDIT\0ARP\0GLO\0HOME";
static const uint8_t BTN_LET[SLG_B_HOME] = { LET_N, LET_L, LET_F, LET_K, LET_E, LET_A, LET_G };   /* the page keys */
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

/* ---- the line ---- */

static void pen(uint8_t x, uint8_t pal)
{
    S.x = x;
    S.pal = pal;
}

/* A cell at the pen, which moves on */
static void emit(uint8_t tile)
{
    uint8_t *d;

    if (S.x < SCR_W) {
        d = L + 2 * S.x;
        d[0] = tile;
        d[1] = S.pal;
    }
    S.x++;
}

/* Cells x .. x + w - 1 of the line: spaces in PAL_WHITE */
static void blank(uint8_t x, uint8_t w)
{
    uint8_t *d = L + 2 * x;

    for (; w; w--) {
        *d++ = 0;
        *d++ = PAL_WHITE;
    }
}

/* n cells from (x, y) across, cell i tile c[2i] in text style c[2i + 1], each written only if it differs from what
 * it shows: scr_col_diff (scr.c) across, here as pages.c is its only caller (no resident bytes). The cell of (x, y)
 * is the tilemap at 0x4000 in bank 5 + (80 y + x) 2, its tile then its attribute (style 16). */
#ifdef __SDCC
static void row_diff(uint8_t x, uint8_t y, const uint8_t *c, uint8_t n) __naked
{
    (void)x;
    (void)y;
    (void)c;
    (void)n;
    __asm
    ld hl, 6
    add hl, sp
    ld b, (hl)                ; n
    dec hl
    ld d, (hl)
    dec hl
    ld e, (hl)                ; de = c
    dec hl
    ld a, (hl)                ; y
    dec hl
    ld c, (hl)                ; x
    push de
    ld l, a
    ld h, 0
    add hl, hl
    add hl, hl
    add hl, hl
    add hl, hl
    ld e, l
    ld d, h
    add hl, hl
    add hl, hl
    add hl, de
    ld e, c
    ld d, 0
    add hl, de
    add hl, hl
    ld a, h
    add a, 0x40
    ld h, a                   ; hl = the cell of (x, y)
    pop de
    ld a, b
    or a
    ret z
pgrd_loop:
    ld a, (de)
    cp (hl)
    jr z, pgrd_t
    ld (hl), a
pgrd_t:
    inc hl
    inc de
    ld a, (de)
    add a, a
    add a, a
    add a, a
    add a, a
    cp (hl)
    jr z, pgrd_a
    ld (hl), a
pgrd_a:
    inc hl
    inc de
    djnz pgrd_loop
    ret
    __endasm;
}
#else
#define row_diff scr_row_diff     /* the host screen (tests/scr_host.h) */
void scr_row_diff(uint8_t x, uint8_t y, const uint8_t *c, uint8_t n);
#endif

/* Cells x .. x + w - 1 of the line onto row y */
static void put(uint8_t y, uint8_t x, uint8_t w)
{
    row_diff(x, y, L + 2 * x, w);
}

/* ---- the tiles ---- */

/* Tile t from 8 bit rows r (MSB left), colour index c on 0, two pixels a byte; twice: from 4 rows, each twice (half
 * a tall glyph). In assembly on the Next (zsdcc made about 4,600 T-states a tile of it, and a full draw defines up to
 * 93): the arguments as zsdcc pushes them, the bytes as one byte each. */
#ifdef __SDCC
static void def_rows(uint8_t t, const uint8_t *r, uint8_t c, uint8_t twice) __naked
{
    (void)t;
    (void)r;
    (void)c;
    (void)twice;
    __asm
    ld hl, 6
    add hl, sp
    ld a, (hl)
    or a
    ld a, 0xFF                ; a bit a row, rotated: 1, the next source row after it
    jr z, pgdr_once
    ld a, 0x55
pgdr_once:
    push af
    ld hl, 4
    add hl, sp
    ld a, (hl)
    push af
    inc sp
    call _scr_tiledef         ; hl = the definition of t
    inc sp
    push hl
    ld hl, 7
    add hl, sp
    ld e, (hl)
    inc hl
    ld d, (hl)                ; de = r
    inc hl
    ld c, (hl)                ; c = the colour, right pixel
    ld a, c
    add a, a
    add a, a
    add a, a
    add a, a
    ld b, a                   ; b = the colour, left pixel
    pop hl
    ld a, 8
pgdr_row:
    push af
    ld a, (de)
    push de
    ld d, a
    ld e, 4
pgdr_pair:
    xor a
    sla d
    jr nc, pgdr_l
    or b
pgdr_l:
    sla d
    jr nc, pgdr_r
    or c
pgdr_r:
    ld (hl), a
    inc hl
    dec e
    jr nz, pgdr_pair
    pop de
    pop af                    ; a = the rows left
    ex (sp), hl               ; h = the row pattern
    rlc h
    ex (sp), hl
    jr nc, pgdr_same
    inc de
pgdr_same:
    dec a
    jr nz, pgdr_row
    pop af
    ret
    __endasm;
}
#else
static void def_rows(uint8_t t, const uint8_t *r, uint8_t c, uint8_t twice)
{
    uint8_t *d = scr_tiledef(t), i, k, b;

    for (i = 0; i < 8; i++)
        for (b = r[twice ? i >> 1 : i], k = 0; k < 4; k++, b = (uint8_t)(b << 2))
            *d++ = (uint8_t)(((b & 0x80) ? c << 4 : 0) | ((b & 0x40) ? c : 0));
}
#endif
#define def_bits(t, r, c) def_rows(t, r, c, 0)

/* Pair k of the tall glyph cache defined as its character: the rows of the unscii glyph each twice */
static void def_pair(uint8_t k)
{
    const uint8_t *g = scr_font8((uint8_t)(pages_pair[k] + 32));
    uint8_t t = (uint8_t)(PG_TTALL + 2 * k);

    def_rows(t, g, ART_INK, 1);
    def_rows((uint8_t)(t + 1), g + 4, ART_INK, 1);
}

static void sweep_now(void);

/* The first tile of the tall glyph of c (33..127): its pair, a free one taken (and defined) as it first comes; 0
 * with none free even after a sweep. A pair is freed only by the sweep, when the image being drawn no longer needs
 * its character: so a tile still shown is never defined as another character (row 174). */
static uint8_t tall(uint8_t c)
{
    uint8_t *m = pages_tall + (uint8_t)(c - 32), k;

    if (!(*m & 0x7F)) {
        for (k = 0; k < PG_NTALL && pages_pair[k]; k++)
            ;
        if (k == PG_NTALL && !S.swept) {
            sweep_now();
            for (k = 0; k < PG_NTALL && pages_pair[k]; k++)
                ;
        }
        if (k == PG_NTALL)
            return 0;
        pages_pair[k] = (uint8_t)(c - 32);
        *m = (uint8_t)(*m + k + 1);
        def_pair(k);
    }
    return (uint8_t)(PG_TTALL - 2 + 2 * (*m & 0x7F));
}

/* ---- text ---- */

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
    return sc == SC_B ? 4 : 1;
}

static uint8_t ch(uint8_t sc)
{
    return sc == SC_B ? 4 : (uint8_t)(sc + 1);
}

/* Row r of the n characters of s at scale sc, at the pen (cut at the edge of the screen). Medium: the tall pair (a
 * character past the cache: the app font on the lower row). Big: each cell is 2 x 2 pixels of the glyph, one of the
 * quadrant tiles (cards.c big4), the empty one the space. Through pointers: a call a cell was most of a full draw. */
static void text(const uint8_t *s, uint8_t n, uint8_t sc, uint8_t r)
{
    uint8_t *d = L + 2 * S.x;
    const uint8_t *g;
    uint8_t c, a, b, k, pal = S.pal;

    if (S.x >= SCR_W)
        return;
    k = (uint8_t)(SCR_W - S.x);
    if (sc == SC_B)
        k = (uint8_t)(k >> 2);
    if (n > k)
        n = k;
    S.x = (uint8_t)(S.x + (sc == SC_B ? (uint8_t)(n << 2) : n));
    for (; n; n--) {
        c = *s++;
        if (c < 32 || c > 127)
            c = 32;
        if (sc == SC_B) {
            g = scr_font8(c) + 2 * r;
            a = g[0];
            b = g[1];
            for (k = 4; k; k--) {
                c = (uint8_t)(((a >> 4) & 0x0C) | (b >> 6));
                *d++ = c ? (uint8_t)(PG_TQUAD + c) : 0;
                *d++ = pal;
                a = (uint8_t)(a << 2);
                b = (uint8_t)(b << 2);
            }
            continue;
        }
        c = (uint8_t)(c - 32);
        if (sc == SC_M) {
            k = (uint8_t)(pages_tall[c] & 0x7F);
            k = k ? (uint8_t)(PG_TTALL - 2 + 2 * k) : c ? tall((uint8_t)(c + 32)) : 0;
            c = k ? (uint8_t)(k + r) : r ? c : 0;
        }
        *d++ = c;
        *d++ = pal;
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

/* Card c of the image drawn */
static const uint8_t *old_card(uint8_t c)
{
    return pages_old + SLG_CARD(c);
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

/* The layout of quarter i of the card (S.q*, qrect): the lengths of its label, value and unit (S.ln, tn, un), the
 * scales of its value and unit (S.vs, us) and the width of both (S.w). The scale of the card (PG_SC_*) gives the
 * value big or medium and the unit medium or small; a value too wide steps down (big to medium, then no unit, then
 * cut). */
static void qlayout(uint8_t i)
{
    const uint8_t *v = S.card + SLG_C_VAL(i);
    uint8_t sc = (uint8_t)(S.lay[4] & 0x0F), ln = 0, tn = 0, un = 0, vs, w;

    qrect(i);
    if (!(v[SLG_V_FLAGS] & SLG_VF_EMPTY)) {
        ln = flen(v + SLG_V_LABEL, SLG_LABEL_LEN);
        tn = flen(v + SLG_V_TEXT, SLG_TEXT_LEN);
        un = flen(v + SLG_V_UNIT, SLG_UNIT_LEN);
    }
    if (ln > S.qw)
        ln = S.qw;
    vs = sc == PG_SC_BIG ? SC_B : SC_M;
    for (;;) {
        w = (uint8_t)(tn * cw(vs));
        if (un)
            w = (uint8_t)(w + 1 + un);
        if (w <= S.qw)
            break;
        if (vs == SC_B)
            vs = SC_M;
        else if (un)
            un = 0;
        else
            tn--;
    }
    S.ln = ln;
    S.tn = tn;
    S.un = un;
    S.vs = vs;
    S.us = sc == PG_SC_MED ? SC_S : SC_M;
    S.w = w;
}

/* Quarter i of the card (qlayout): its label (small) in the colour of knob i, its value in G4 (white in the frame)
 * and its unit in G3 at the foot of the value, centred */
static void quarter(uint8_t i)
{
    const uint8_t *v = S.card + SLG_C_VAL(i);
    uint8_t ln, tn, un, vs, us, vb, vh, uh, top, w, r, y, lx, vx, vp, k;

    qlayout(i);
    ln = S.ln;
    tn = S.tn;
    un = S.un;
    vs = S.vs;
    us = S.us;
    vb = ch((S.lay[4] & 0x0F) == PG_SC_BIG ? SC_B : SC_M);
    vh = (uint8_t)(vb - ch(vs));              /* the rows of the value band above the value, the unit */
    uh = (uint8_t)(vb - ch(us));
    top = (uint8_t)(vb + 1);
    top = S.qh > top ? (uint8_t)(S.qh - top) : 0;
    k = top >= 3;                             /* a row between label and value when there are 3 to spare */
    top = (uint8_t)((uint8_t)(top - k) >> 1);
    lx = (uint8_t)(S.qx + ((uint8_t)(S.qw - ln) >> 1));
    vx = (uint8_t)(S.qx + ((uint8_t)(S.qw - S.w) >> 1));
    w = (uint8_t)(tn * cw(vs));
    vp = (uint8_t)(4 * S.c + i) == S.frame ? PAL_WHITE : PAL_G4;
    for (r = 0; r < S.qh; r++) {
        blank(S.qx, S.qw);
        y = (uint8_t)(r - top);               /* rows above the label wrap to past every test */
        if (!y) {
            pen(lx, PAL_T(i));
            text(v + SLG_V_LABEL, ln, SC_S, 0);
        }
        y = (uint8_t)(y - 1 - k);
        if (y < vb) {
            pen(vx, vp);
            if (y >= vh)
                text(v + SLG_V_TEXT, tn, vs, (uint8_t)(y - vh));
            if (un && y >= uh) {
                pen((uint8_t)(vx + w + 1), PAL_G3);
                text(v + SLG_V_UNIT, un, us, (uint8_t)(y - uh));
            }
        }
        put((uint8_t)(S.qy + r), S.qx, S.qw);
    }
}

/* Marks (pages_tall bit 7) the characters of s, n of them */
static void need(const uint8_t *s, uint8_t n)
{
    for (; n; n--, s++)
        if (*s > 32 && *s < 128)
            pages_tall[*s - 32] |= 0x80;
}

/* Frees the pairs whose character no medium text of the image being drawn needs (a mark and sweep over the layouts
 * of its quarters). A cell that shows a freed pair shows a text that changes, so the draw writes it again: the pairs
 * still needed keep their tiles. */
static void sweep(void)
{
    const uint8_t *l = img_layout(), *v;
    uint8_t c, i, k;

    for (c = 0; c < pages_img[SLG_H_NCARDS]; c++, l += PG_CARD_LEN) {
        card_at(c, l);
        for (i = 0; i < (S.card[SLG_C_NVALS] == 1 ? 1 : SLG_NVALS_MAX); i++) {
            qlayout(i);
            v = S.card + SLG_C_VAL(i);
            if (S.vs == SC_M)
                need(v + SLG_V_TEXT, S.tn);
            if (S.us == SC_M)
                need(v + SLG_V_UNIT, S.un);
        }
    }
    for (k = 0; k < PG_NTALL; k++) {
        c = pages_pair[k];
        if (c && !(pages_tall[c] & 0x80)) {
            pages_tall[c] = 0;
            pages_pair[k] = 0;
        }
    }
    for (c = 0; c < NCHARS; c++)
        pages_tall[c] &= 0x7F;
}

/* The sweep, run when a new character finds no free pair, in the middle of a part: the card and quarter being drawn
 * kept around it */
static void sweep_now(void)
{
    uint8_t keep[QKEEP];

    memcpy(keep, &S.lay, QKEEP);
    sweep();
    memcpy(&S.lay, keep, QKEEP);
    S.swept = 1;
}

/* A height 0..SLG_CURVE_TOP in pixels of h rows */
static uint8_t hpx(uint8_t t, uint8_t h)
{
    if (t > SLG_CURVE_TOP)
        t = SLG_CURVE_TOP;
    return (uint8_t)(((uint16_t)t * h * 8 + SLG_CURVE_TOP / 2) / SLG_CURVE_TOP);
}

#define G_D (S.card + SLG_C_GDATA)

/* Bit k of the 16-bit mask at the start of the graph data (the slicer steps, the notes of the scale) */
static uint8_t gbit(uint8_t k)
{
    return (uint8_t)((G_D[k >> 3] >> (k & 7)) & 1);
}

/* Column cx of the iw columns and ih rows of a graph: its height in pixels (a key: the row of its cap), its G_* in
 * S.gf and its style in S.pal (the track colour when it comes in) */
typedef uint8_t (*col_t)(uint8_t cx, uint8_t iw, uint8_t ih);

/* The curve: each column the point nearest it of the 32 */
static uint8_t curve_col(uint8_t cx, uint8_t iw, uint8_t ih)
{
    return hpx(G_D[iw > 1 ? (uint8_t)(((uint16_t)cx * 31 + (iw - 1) / 2) / (iw - 1)) : 0], ih);
}

/* Bars: [0] n (at most 8), [1..n] the heights, one column each, spread evenly */
static uint8_t bar_col(uint8_t cx, uint8_t iw, uint8_t ih)
{
    const uint8_t *d = G_D;
    uint8_t n = d[0] > 8 ? 8 : d[0], k;

    for (k = 0; k < n; k++)
        if (cx == (uint8_t)(((uint16_t)(2 * k + 1) * iw) / (2 * n)))
            return hpx(d[1 + k], ih);
    return 0;
}

/* The slicer: 16 steps over all rows but the last, a closed step dim as high as DEPTH leaves open (STUT all of it,
 * OFF every step dim); in the last row the step playing */
static uint8_t step_col(uint8_t cx, uint8_t iw, uint8_t ih)
{
    const uint8_t *d = G_D;
    uint8_t k, on, px;

    for (k = 0; k < 16; k++)
        if (cx == (uint8_t)(((uint16_t)k * iw) >> 4))
            break;
    if (k == 16)
        return 0;
    S.gf = d[3] && k == d[2] ? G_STEP | G_PLAY : G_STEP;
    on = gbit(k);
    px = (uint8_t)(8 * (ih - 1));
    if (!on && d[3] != 2)
        px = (uint8_t)((uint16_t)px * (uint8_t)(127 - (d[4] & 127)) / 127);
    if (!on || !d[3])
        S.pal = PAL_G3;
    return px;
}

/* The scale: 12 keys of two columns, a cap and a stem, the black keys higher (their cap on the top row, the white
 * ones half way down); the root white, the scale in the track colour, the rest dim */
static uint8_t key_col(uint8_t cx, uint8_t iw, uint8_t ih)
{
    uint8_t k = cx ? (uint8_t)(cx - 1) : 0, x;

    k = (uint8_t)(((uint16_t)12 * k + iw - 1) / iw);    /* the first key whose column is cx - 1 or after */
    if (k >= 12)
        return 0;
    x = (uint8_t)(((uint16_t)k * iw) / 12);
    if (x > cx)
        return 0;
    S.gf = (uint8_t)(G_KEY | (cx != x));
    if (!gbit(k))
        S.pal = PAL_G3;
    else if (k == G_D[2])
        S.pal = PAL_WHITE;
    return ((0x54A >> k) & 1) ? 0 : (uint8_t)(ih >> 1);
}

/* By SLG_GR_* less 1 (a table: zsdcc mis-handles a chain of tests of one value, warning 110, as keys.c says) */
static const col_t COLS[4] = { curve_col, bar_col, step_col, key_col };

static const col_t *cols(void)
{
    return COLS;                  /* a function: zsdcc adds to a banked address in line, which z80asm refuses */
}

/* Row r (from the top) of the iw graph columns of ih rows, into the line from x */
static void graph_row(uint8_t r, uint8_t x, uint8_t iw, uint8_t ih)
{
    uint8_t *d = L + 2 * x, *h = GH, *c = GP, *f = GF, b = (uint8_t)(ih - 1 - r), y, k, a;

    for (; iw; iw--, d += 2) {
        a = *f++;
        y = *h++;
        k = *c++;
        if (a & G_KEY) {
            if (r >= y && r <= (y ? ih - 1 : ih >> 1)) {
                d[0] = (uint8_t)(PG_TKEY + (a & 1) + (r == y ? 0 : 2));
                d[1] = k;
            }
        } else if ((a & G_STEP) && !b) {
            if (a & G_PLAY) {
                d[0] = TL_PLAYHEAD;
                d[1] = PAL_WHITE;
            }
        } else {
            a = (uint8_t)(8 * (b - ((a & G_STEP) ? 1 : 0)));       /* the pixels below this cell */
            if (y > a) {
                y = (uint8_t)(y - a);
                d[0] = (uint8_t)(PG_TLEVEL - 1 + (y > 8 ? 8 : y));
                d[1] = k;
            }
        }
    }
}

/* The graph of the card, in the colour of the selected track: under the values all its rows less a column each
 * side, beside them all its columns but the last less a row at the top and the bottom. Each column is worked out
 * once (pages_gcol), then the rows are made. */
static void graph(void)
{
    const col_t *f = cols();
    uint8_t ty = S.card[SLG_C_GRAPH], below = (S.lay[4] >> 4) == PG_G_BELOW, pal = PAL_T(pages_img[SLG_H_TRACK] & 3);
    uint8_t iw, ih, cx, r, t;

    grect();
    iw = (uint8_t)(S.qw - 1 - below);
    ih = below ? S.qh : (uint8_t)(S.qh - 2);
    if (ty < SLG_GR_CURVE || ty > SLG_GR_SCALE)
        iw = 0;
    else
        f += ty - 1;
    for (cx = 0; cx < iw; cx++) {
        S.pal = pal;
        S.gf = 0;
        GH[cx] = (*f)(cx, iw, ih);
        GP[cx] = S.pal;
        GF[cx] = S.gf;
    }
    for (r = 0; r < S.qh; r++) {
        blank(S.qx, S.qw);
        t = (uint8_t)(r - !below);
        if (t < ih)
            graph_row(t, (uint8_t)(S.qx + below), iw, ih);
        put((uint8_t)(S.qy + r), S.qx, S.qw);
    }
}

/* The edge across of box t0 from the pen up to x1, in PAL_WHITE */
static void edge(uint8_t x1, uint8_t t0)
{
    uint8_t *d = L + 2 * S.x;

    for (; S.x < x1; S.x++, d += 2) {
        d[0] = (uint8_t)(t0 + 4);
        d[1] = PAL_WHITE;
    }
}

/* The borders of card c at l (its PG_CARD bytes): the top border with the title (white on the card with the frame,
 * which has a G3 box; the others G4 and G2) and the GLOBAL tag of a song card (not on GLO, all of whose cards are of
 * the song), the bottom border and the sides */
static void borders(uint8_t c, const uint8_t *l)
{
    uint8_t x0 = l[0], x1 = l[2], w = (uint8_t)(x1 - x0 + 1), t0 = (uint8_t)(S.frame >> 2) == c ? PG_TBOX3 : PG_TBOX2;
    uint8_t n, i, tag;

    card_at(c, l);
    tag = (S.card[SLG_C_FLAGS] & SLG_CF_GLOBAL) && pages_btn != SLG_B_GLO;
    pen(x0, PAL_WHITE);
    emit(t0);
    emit(0);
    n = flen(S.card + SLG_C_TITLE, SLG_TITLE_LEN);
    i = (uint8_t)(x1 - x0 - 3);
    if (tag)
        i = (uint8_t)(i - 9);
    S.pal = t0 == PG_TBOX3 ? PAL_WHITE : PAL_G4;
    text(S.card + SLG_C_TITLE, n > i ? i : n, SC_S, 0);
    S.pal = PAL_WHITE;
    emit(0);
    edge(x1, t0);
    emit((uint8_t)(t0 + 1));
    if (tag) {
        pen((uint8_t)(x1 - 8), PAL_HELP);
        str(" GLOBAL ", 8);
    }
    put(l[1], x0, w);
    pen(x0, PAL_WHITE);
    emit((uint8_t)(t0 + 2));
    edge(x1, t0);
    emit((uint8_t)(t0 + 3));
    put(l[3], x0, w);
    n = (uint8_t)(l[3] - l[1] - 1);           /* the sides: a column of (tile, style) */
    for (i = 0; i < n; i++) {
        L[2 * i] = (uint8_t)(t0 + 5);
        L[2 * i + 1] = PAL_WHITE;
    }
    scr_col_diff(x0, (uint8_t)(l[1] + 1), L, n);
    scr_col_diff(x1, (uint8_t)(l[1] + 1), L, n);
}

/* Card c at l whole: its borders, its quarters and its graph */
static void card(uint8_t c, const uint8_t *l)
{
    uint8_t i;

    borders(c, l);
    for (i = 0; i < (S.card[SLG_C_NVALS] == 1 ? 1 : SLG_NVALS_MAX); i++)
        quarter(i);
    if (l[4] >> 4)
        graph();
}

/* Every card of the image */
static void cards(void)
{
    const uint8_t *l = img_layout();
    uint8_t c;

    for (c = 0; c < pages_img[SLG_H_NCARDS]; c++, l += PG_CARD_LEN)
        card(c, l);
}

/* The parts of the image that differ from the one drawn (pages_old, the same header): a card whose title, count,
 * flags or graph kind changed, else its quarters whose value changed and its graph if its data did */
static void update(void)
{
    const uint8_t *l = img_layout(), *n, *o;
    uint8_t c, i;

    for (c = 0; c < pages_img[SLG_H_NCARDS]; c++, l += PG_CARD_LEN) {
        n = img_card(c);
        o = old_card(c);
        if (memcmp(n, o, SLG_C_VAL(0))) {
            card(c, l);
            continue;
        }
        card_at(c, l);
        for (i = 0; i < SLG_NVALS_MAX; i++)
            if ((!i || n[SLG_C_NVALS] != 1) && memcmp(n + SLG_C_VAL(i), o + SLG_C_VAL(i), SLG_VAL_LEN))
                quarter(i);
        if ((l[4] >> 4) && memcmp(n + SLG_C_GDATA, o + SLG_C_GDATA, SLG_GDATA_LEN))
            graph();
    }
}

/* ---- the white frame ---- */

/* 1 when value idx (card x 4 + place) of image im is there: its card, a place its card has, not empty */
static uint8_t is_val(const uint8_t *im, uint8_t idx)
{
    const uint8_t *c = im + SLG_CARD(idx >> 2);
    uint8_t i = (uint8_t)(idx & 3);

    return (uint8_t)(idx >> 2) < im[SLG_H_NCARDS] && i < c[SLG_C_NVALS] &&
           !(c[SLG_C_VAL(i) + SLG_V_FLAGS] & SLG_VF_EMPTY);
}

/* The first value of image im from idx on, idx itself if it is one, going by d (1 or -1), round; NONE: none */
static uint8_t seek(const uint8_t *im, uint8_t idx, int8_t d)
{
    uint8_t k;

    for (k = 0; k < NIDX; k++, idx = (uint8_t)(idx + d)) {
        if (idx >= NIDX)
            idx = d > 0 ? 0 : NIDX - 1;
        if (is_val(im, idx))
            return idx;
    }
    return NONE;
}

/* The frame onto the value seek finds from idx, in the image drawn; nothing before the first image */
static void go(uint8_t idx, int8_t d)
{
    if (S.shown && (idx = seek(pages_old, idx, d)) != NONE)
        S.frame = idx;
}

/* A new image im: a frame on a value it does not have goes to the value before it (the first value when there is
 * none before) */
static void clamp(const uint8_t *im)
{
    uint8_t i = S.frame;

    while (i < NIDX && !is_val(im, i))
        i--;                                  /* below 0 it wraps past NIDX */
    if (i >= NIDX)
        i = seek(im, 0, 1);
    if (i != NONE)
        S.frame = i;
}

/* Quarter idx & 3 of card idx >> 2 at l, the cards of the layout (none past the one value of a card of one) */
static void qpart(const uint8_t *l, uint8_t idx)
{
    uint8_t c = (uint8_t)(idx >> 2);

    card_at(c, l + PG_CARD_LEN * c);
    if (S.card[SLG_C_NVALS] != 1 || !(idx & 3))
        quarter((uint8_t)(idx & 3));
}

/* The frame drawn where S.frame is: the quarters it left and took, the borders of their cards if the card changed */
static void reframe(void)
{
    const uint8_t *l = img_layout();
    uint8_t o = (uint8_t)(S.fdrawn >> 2), n = (uint8_t)(S.frame >> 2);

    if (o != n) {
        borders(o, l + PG_CARD_LEN * o);
        borders(n, l + PG_CARD_LEN * n);
    }
    qpart(l, S.fdrawn);
    S.fdrawn = S.frame;
    qpart(l, S.frame);
}

/* The steps not sent yet as one SLC_PAGE: 1 when sent (or none), 0 while the ring is full (they stay) */
static uint8_t flush(void)
{
    uint8_t a[5];

    if (!S.pend)
        return 1;
    a[0] = pages_btn;
    a[1] = S.pidx;
    a[2] = (uint8_t)S.pend;
    a[3] = a[4] = 0;
    if (!app_link.send(SLC_PAGE, a))
        return 0;
    S.pend = 0;
    return 1;
}

/* LEFT, RIGHT, the mouse: n steps of the framed value, added to the steps of the frame; steps made on another value
 * go first (if the ring refuses them, these n are dropped) */
static void step(int8_t n)
{
    int16_t p;

    if (!S.shown || !is_val(pages_old, S.frame))
        return;
    if (S.pend && S.pidx != S.frame && !flush())
        return;
    S.pidx = S.frame;
    p = (int16_t)(S.pend + n);
    S.pend = p > 127 ? 127 : p < -127 ? -127 : (int8_t)p;
}

/* The page button of letter let, SLG_B_HOME for none */
static uint8_t btn_of(uint8_t let)
{
    const uint8_t *p = BTN_LET;
    uint8_t b;

    for (b = 0; b < SLG_B_HOME && *p != let; b++, p++)
        ;
    return b;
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
 * card with the frame (G3), of the image drawn */
static void ftext(const sl_view_t *v)
{
    uint8_t sel = v ? (uint8_t)(v->sel & 3) : 0, n = pages_old[SLG_H_NCARDS];
    const char *e = v && sel != SLC_DRUMS ? nm_engine(v->trk[sel].engine) : 0;
    const uint8_t *tt = old_card((uint8_t)(S.frame >> 2)) + SLG_C_TITLE;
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

/* Row y: the status bar, a row of the footer or a rule */
static void row(uint8_t y, const sl_view_t *v)
{
    uint8_t i;

    blank(0, SCR_W);
    if (y == LC_BAR_Y)
        bar(v);
    else if (y == LC_FSTEP_Y && v)
        steps(v);
    else if (y == LC_FTEXT_Y)
        ftext(v);
    else if (y != LC_FSTEP_Y)
        for (i = 0; i < SCR_W; i++)
            L[2 * i] = TL_RULE;
    put(y, 0, SCR_W);
}

/* ---- the tiles ---- */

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

/* The fixed tiles: the boxes, the keys, the quadrants (q = 1..15: PG_TQUAD is the second transport tile), the
 * levels (a column of 7 pixels, a gap to the next), the transport */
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
    for (q = 1; q < 16; q++) {
        for (i = 0; i < 8; i++)
            r[i] = (uint8_t)(((q & (i < 4 ? 8 : 2)) ? 0xF0 : 0) | ((q & (i < 4 ? 4 : 1)) ? 0x0F : 0));
        def_bits((uint8_t)(PG_TQUAD + q), r, ART_INK);
    }
    for (q = 0; q < 8; q++) {
        for (i = 0; i < 8; i++)
            r[i] = i >= 7 - q ? 0xFE : 0;
        def_bits((uint8_t)(PG_TLEVEL + q), r, ART_INK);
    }
    if (!S.tall_ok) {
        memset(pages_tall, 0, NCHARS);
        memset(pages_pair, 0, PG_NTALL);
        S.tall_ok = 1;
    }
    for (q = 0; q < PG_NTALL; q++)            /* the pairs kept: another screen may have used their tiles */
        if (pages_pair[q])
            def_pair(q);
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
    return PG_CANNED;             /* a function: zsdcc stores a banked address in a local a byte at a time, the high */
}                                 /* byte of which z80asm refuses */

static void canned(uint8_t k)
{
    const uint8_t *s = canned_at();
    uint8_t *d;
    uint16_t n, len;
    uint8_t z;

    for (k++; k; k--)
        for (d = pages_img, n = 0, len = SLG_HDR; n < len;) {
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

/* The held arrow the canned build plays after each image, to time the draw of one value: 32 new texts of the first
 * value, 4 frames apart (80 ms, as the Pi sends them), from 1 s after the image; then the image again */
#define TICKS   33
#define TICK_F  4
extern uint8_t app_full_ms;
uint8_t pages_upd_ms, pages_upd_max;   /* resident: the last and the most a change of the held arrow took (ms) */

static uint8_t tick(void)
{
    uint8_t *f = pages_img + SLG_CARD(0) + SLG_C_VAL(0) + SLG_V_TEXT;
    char b[7];
    const char *p;

    if (!S.tick || --S.tick_f)
        return 0;
    S.tick_f = TICK_F;
    if (--S.tick) {
        p = sh_int(b, (int16_t)(TICKS - S.tick));
        memset(f, 0, SLG_TEXT_LEN);
        memcpy(f, p, strlen(p));
    } else {
        canned(S.can);
    }
    return 1;
}
#endif

void pages_open(uint8_t btn)
{
    flush();
    pages_btn = btn;
    pages_seq = S.ok = S.shown = S.frame = S.help_t = S.pend = 0;
    S.redo = 1;
}

uint8_t pages_go(uint8_t let)
{
    uint8_t b = btn_of(let);

    if (kbd_track == SLC_DRUMS && NO_DRUM(b))
        return 1;
    if (app_screen != SCREEN_PAGES)
        pages_from = app_screen;
    pages_open(b);
    app_screen = SCREEN_PAGES;
    al_view(&app_link, SLV_PAGES, b);
    return 0;
}

uint8_t pages_follow(void)
{
    if (app_screen != SCREEN_PAGES || kbd_track != SLC_DRUMS)
        return PG_F_NONE;
    if (pages_btn == SLG_B_EDIT)
        return PG_F_DRUMS;
    if (!NO_DRUM(pages_btn))
        return PG_F_NONE;
    app_screen = pages_from;
    return PG_F_BACK;
}

uint8_t pages_hit(uint8_t x, uint8_t y)
{
    pg_rect_t r;
    uint8_t i;

    for (i = 0; i < NIDX; i++)
        if (is_val(pages_img, i) && pages_rect(i, &r) && (uint8_t)(x - r.x) < r.w && (uint8_t)(y - r.y) < r.h)
            return i;
    return HIT_NONE;
}

uint8_t pages_point(uint8_t idx, int8_t n)
{
    if (idx >= NIDX || !S.shown || !is_val(pages_old, idx))
        return 0;
    S.frame = idx;
    if (n)
        step(n);
    return 1;
}

void pages_draw(const sl_view_t *v, uint8_t full)
{
    uint8_t y, got;
#ifdef PAGES_CANNED
    uint8_t t0 = (uint8_t)kbd_ticks;
#endif

    flush();
#ifdef PAGES_CANNED

    got = S.can_up != S.can + 1;
    if (got) {
        canned(S.can);
        S.can_up = (uint8_t)(S.can + 1);
        pages_btn = pages_img[SLG_H_BTN];
        S.redo = 1;
        S.tick = TICKS;
        S.tick_f = 50;
    } else {
        got = tick();
    }
#else
    y = pages_img[SLG_H_VER];
    pages_img[SLG_H_VER] = 0;     /* a copy writes it: so a copy that tore is told from none */
    got = pg_fetch(pages_img, SLG_MAX, &pages_seq);
    if (!got && !pages_img[SLG_H_VER])
        pages_img[SLG_H_VER] = y;
    else if (!got)
        S.ok = 0;                 /* torn: pages_img is not whole */
#endif
    if (got && (S.ok = valid()) != 0)
        clamp(pages_img);
    if (full)
        S.redo = 1;
    if (S.help_t && !--S.help_t)
        S.help_msg = 0;
    if (S.ok && (got || S.redo)) {
        y = S.redo || !S.shown;
        if (y) {
            def_tiles();
            row(LC_RULE_Y, v);
            row(LC_FRULE_Y, v);
        }
        S.swept = 0;
        if (y || memcmp(pages_img, pages_old, SLG_HDR)) {
            cards();
            S.fdrawn = S.frame;
        } else {
            update();
        }
        memcpy(pages_old, pages_img, SLG_CARD(pages_img[SLG_H_NCARDS]));
        S.shown = 1;
        S.redo = 0;
    }
    if (!S.shown)
        return;                   /* the screen before stays until the first image */
    if (S.ok && S.frame != S.fdrawn)
        reframe();
    y = v && (v->flags & SLS_F_PLAYING);
    if (y != S.play)
        transport(y);
    row(LC_BAR_Y, v);
    row(LC_FSTEP_Y, v);
    row(LC_FTEXT_Y, v);
#ifdef PAGES_CANNED
    if (got) {
        y = (uint8_t)((uint8_t)kbd_ticks - t0);
        if (S.tick == TICKS) {
            app_full_ms = y;
            pages_upd_max = 0;
        } else {
            pages_upd_ms = y;
            if (y > pages_upd_max)
                pages_upd_max = y;
        }
    }
#endif
}

void pages_tab_draw(const sl_view_t *v, sl_diff_t diff, uint8_t full)
{
    (void)diff;
    pages_draw(v, full);
}

uint8_t pages_tab_key(act_t a, uint8_t rep)
{
    (void)rep;                    /* a held arrow steps as a press */
#ifdef PAGES_CANNED
    if (a.k == ACT_PLAY) {        /* SPACE: the next canned image */
        S.can = (uint8_t)((S.can + 1) % PG_CANNED_N);
        return 1;
    }
#endif
    switch (a.k) {
    case ACT_DIAL_PREV:
        go((uint8_t)(S.frame - 1), -1);
        return 1;
    case ACT_DIAL_NEXT:
        go((uint8_t)(S.frame + 1), 1);
        return 1;
    case ACT_DIAL_CHANGE:
        step(a.arg);
        return 1;
    case ACT_PAGES:               /* the same page key: the first value of the next card */
        if (btn_of((uint8_t)a.arg) != pages_btn)
            return 0;
        go((uint8_t)((S.frame | 3) + 1), 1);
        return 1;
    case ACT_HOME:
        app_screen = SCREEN_TRACKS;
        return 1;
    default:
        return 0;
    }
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
    flush();
    S.shown = S.ok = S.pend = 0;
}

void pages_stub_draw(const sl_view_t *v, sl_diff_t diff, uint8_t full)
{
    (void)v;
    (void)diff;
    if (!full)
        return;
    scr_fill(0, 0, SCR_W, SCR_H, CH_SPACE, PAL_WHITE);
    if (app_screen == SCREEN_HOME)
        scr_text(1, LC_BAR_Y, "HOME", PAL_WHITE);
    else
        scr_text(1, LC_BAR_Y, "ABOUT", PAL_WHITE);
}

uint8_t pages_stub_key(act_t a, uint8_t rep)
{
    (void)rep;
    if (a.k != ACT_HOME)
        return 0;
    app_screen = SCREEN_TRACKS;
    return 1;
}
