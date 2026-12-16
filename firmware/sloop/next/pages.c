/* SPDX-License-Identifier: GPL-3.0-only */
/* pages: see pages.h; the layouts are those of layout.h (PG_*), the image that of proto/sloop_page.h. No apostrophes
 * in this file (z88dk pragma pre-pass).
 *
 * A card drawn is a page of the image, or a page and the one that continues it (SLG_CF_JOIN), as the layout of the
 * screen (layout.h) places it. Its places (a value: its label, its value tall, its unit) are worked out once for each
 * image (card_geo, pages_geo), from the widths the Pi sends (SLG_VF_TMAX, UMAX), as the mockup of O2 places them. The
 * parts of a card are made a row at a time in the line buffer (pages_line: tiles and styles) and written through
 * row_diff, so only the cells whose tile or style changed are written: a whole card (its borders, its places, the
 * white frame round the value framed, its graph), a place, the graph, the rows of the frame. A full draw makes every
 * card and empties the rows under them; an image that differs from the one drawn (pages_old) only in values or graph
 * data makes only those places and graphs (update); a card whose title, flags or places changed is made whole. When
 * the white frame moves, the rows of the two rings are made again (reframe), the two cards when it changed card.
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
#include "theme.h"
#include "../proto/sloop_cmd.h"
#include "../proto/sloop_page.h"
#ifdef PAGES_CANNED
#include "sloop_canned.h"
#endif

#define OCT0  48                  /* kbd_base at octave 0 (cards.c) */
#define MSG_FRAMES 75             /* 1.5 s: a message over the status bar (cards.c, TRACKS_HELP_FRAMES) */
#define G_STEP 0x80               /* a graph column (pages_gcol): a slicer step, */
#define G_PLAY 0x40               /* the step playing, */
#define G_KEY  0x20               /* a column of the keyboard of the scale, with: */
#define G_KR   0x01               /* the right cell of its white key, the left one of the black key over it; */
#define G_KB   0x02               /* a black key over it in the top KEY_BH rows (its style in the height byte); */
#define G_KX   0x04               /* the left cell of a white key with a black key over the next cell (a gap) */
#define KEY_BH (GRAPH_H * 5 / 9)  /* the rows of the black keys */
#define NCHARS 96                 /* ASCII 32..127 */
#define NIDX   (4 * SLG_NCARDS_MAX)   /* the value indexes, card x 4 + place */
#define NONE   0xFF
#define GRAPH_H (PG_CARD_H - 2)   /* the rows of a graph: the inside of the card */
/* The buttons that have nothing for the drum track (row 175): ENV, LFO, SEL and ARP */
#define NO_DRUM(b) ((uint8_t)((1 << SLG_B_ENV | 1 << SLG_B_LFO | 1 << SLG_B_SEL | 1 << SLG_B_ARP) >> (b)) & 1)
/* A card drawn (pages_dc): its first page, its pages (1, or 2 with the one that continues it), its box x0, y0, x1,
 * the first column of its graph (2 past its places) and its rows that hold a part of a place (bit r: row y0 + r) */
#define DC_LEN 8
#define DC_C0  0
#define DC_NP  1
#define DC_X0  2
#define DC_Y0  3
#define DC_X1  4
#define DC_GX  5
#define DC_RL  6                  /* (the low byte of the rows, then the high byte) */
#define DC_RH  7

uint8_t pages_btn, pages_from;

/* The variables of the screen: pages_ram, in bank 33 (pages_ram.asm), zero when the app starts. Only the code of
 * pages.c reads them, with the bank mapped (main maps it before every call here). */
typedef struct {
    uint8_t ok;                   /* pages_img holds a whole image of the screen of pages_btn that has a layout */
    uint8_t framed;               /* the screen before is cleared and the rules and hints drawn (no image yet) */
    uint8_t shown;                /* an image is drawn (pages_old): the screen is this one */
    uint8_t redo;                 /* the next image draws in full: the tiles, the rules, every card */
    uint8_t frame;                /* the value in the white frame, card x 4 + place */
    uint8_t fdrawn;               /* the value the frame is drawn on */
    uint8_t want;                 /* the family whose first card the frame takes when the next image comes, NONE */
    uint8_t pidx;                 /* the value the steps not sent yet were made on, */
    int8_t pend;                  /* and their sum (-127..127; on pages_btn) */
    uint8_t ptrk;                 /* the track they were made on (kbd_track): dropped once another is selected */
    uint8_t play;                 /* the transport tiles defined for SLS_F_PLAYING (1) or not (0) */
    uint8_t help_t;               /* frames the message of pages_help stays */
    const char *help_msg, *status_msg;
    uint8_t x, pal;               /* where emit puts the next cell of the line, in which style */
    const uint8_t *card;          /* the page whose graph is being worked out */
    uint8_t nd;                   /* the cards drawn of the layout of pages_img */
    uint8_t giw;                  /* the columns of the graph worked out (pages_gcol), 0 none */
    uint8_t gf;                   /* the G_* of the graph column being worked out */
    uint8_t gplain;               /* the graph worked out has no G_* (a curve, bars): lvl_row */
    uint8_t tall_ok;              /* pages_tall and pages_pair hold the cache (they start as whatever page 67 held) */
    uint8_t swept;                /* sweep ran for the image being drawn */
    uint8_t tn, un, tw, uw, bw;   /* a value (vblock): the lengths of its text, unit, its fields, its block */
    uint16_t rring;               /* the rows of the card being made the frame takes (bit r: row y0 + r) */
    uint8_t theme;                /* the theme of the styles loaded (theme.h) */
#ifdef PAGES_CANNED
    uint8_t can, can_up;          /* the canned image to show, the one in pages_img + 1 */
    uint8_t tick, tick_f;         /* the held arrow it plays after each: changes left, frames to the next */
#endif
} pg_t;
/* The image (pages_img, where pg_fetch copies), the image drawn (pages_old), the line being made (pages_line: 80
 * cells of tile and style), the columns of the graph being drawn (pages_gcol: 80 of a height, a style and a G_*), the
 * tall glyph cache (pages_tall: per character its pair + 1, 0 none, bit 7 the mark of need; pages_pair: per pair its
 * character - 32, 0 free), the seq of pg_fetch (pages_seq, outside slot 6 as pg_fetch wants), the places (pages_geo:
 * per value x, y and width, 0 none), the cards drawn (pages_dc: DC_LEN bytes each), the card drawn of each page
 * (pages_cmap) and the places of a card before card_geo (pages_keep): on the Next in the second page of bank 33,
 * slot 7 (pages_ram.asm). */
#ifdef __SDCC
#define PAGES_RAM 48              /* the bytes of pages_ram in pages_ram.asm: at least sizeof (pg_t), checked here */
typedef char pg_fits[sizeof(pg_t) <= PAGES_RAM ? 1 : -1];
extern pg_t pages_ram;
extern uint8_t pages_img[SLG_MAX], pages_old[SLG_MAX], pages_line[2 * SCR_W], pages_gcol[3 * SCR_W];
extern uint8_t pages_tall[NCHARS], pages_pair[PG_NTALL], pages_seq;
extern uint8_t pages_geo[3 * NIDX], pages_dc[DC_LEN * SLG_NCARDS_MAX], pages_cmap[SLG_NCARDS_MAX];
extern uint8_t pages_keep[3 * 8];
#else
static pg_t pages_ram;
static uint8_t pages_img[SLG_MAX], pages_old[SLG_MAX], pages_line[2 * SCR_W], pages_gcol[3 * SCR_W];
static uint8_t pages_tall[NCHARS], pages_pair[PG_NTALL], pages_seq;
static uint8_t pages_geo[3 * NIDX], pages_dc[DC_LEN * SLG_NCARDS_MAX], pages_cmap[SLG_NCARDS_MAX];
static uint8_t pages_keep[3 * 8];
#endif
#define S  pages_ram
#define L  pages_line              /* the line: each cell its tile, then its style (row_diff) */
#define GEO(i) (pages_geo + 3 * (i))   /* x, y, w */
#define DC(d)  (pages_dc + DC_LEN * (d))

static const uint8_t LAYOUTS[] = { PG_LAYOUTS };
static const char BTN_NAME[] = "ENV\0LFO\0FX\0SEL\0EDIT\0ARP\0GLO\0HOME";
static const uint8_t BTN_LET[SLG_B_HOME] = { LET_N, LET_L, LET_F, LET_K, LET_E, LET_A, LET_G };   /* the page keys */
/* The tiles drawn from bit rows (8 rows, MSB left): the box (corners TL TR BL BR, across, down; lines through the
 * middle of the cell), the keys of the scale (a solid cell, the same with its top row empty) and the two tiles of
 * the transport, stopped and playing */
static const uint8_t SHAPES[12][8] = {
    { 0, 0, 0, 0x1F, 0x18, 0x18, 0x18, 0x18 }, { 0, 0, 0, 0xF8, 0x18, 0x18, 0x18, 0x18 },
    { 0x18, 0x18, 0x18, 0x1F, 0, 0, 0, 0 }, { 0x18, 0x18, 0x18, 0xF8, 0, 0, 0, 0 },
    { 0, 0, 0, 0xFF, 0, 0, 0, 0 }, { 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18 },
    { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF }, { 0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF },
    { 0, 0, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0 }, { 0, 0, 0xF0, 0xF0, 0xF0, 0xF0, 0xF0, 0 },
    { 0, 0x38, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x38 }, { 0, 0, 0, 0xE0, 0xFC, 0xE0, 0, 0 },
};

/* The line, the text and the tile definitions (tiletext.h, the same source as home.c): the tall glyphs from the
 * cache (pages_tall: per character its pair + 1, the pair taken by tall as the character first comes); no big text
 * here (no TT_QUAD) */
static uint8_t tall(uint8_t c);
#define TT_TALL(c) \
    ((pages_tall[c] & 0x7F) ? (uint8_t)(PG_TTALL - 2 + 2 * (pages_tall[c] & 0x7F)) : tall((uint8_t)((c) + 32)))
#include "tiletext.h"

/* Cells x .. x + w - 1 of the line onto row y */
static void put(uint8_t y, uint8_t x, uint8_t w)
{
    row_diff(x, y, L + 2 * x, w);
}

/* ---- the tiles ---- */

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

/* 1 when page c of image im continues the one before it (the first never does) */
static uint8_t joins(const uint8_t *im, uint8_t c)
{
    return c && (im[SLG_CARD(c) + SLG_C_FLAGS] & SLG_CF_JOIN) ? 1 : 0;
}

static const uint8_t *layouts(void)
{
    return LAYOUTS;               /* a function: zsdcc stores a banked address in a local a byte at a time, the high */
}                                 /* byte of which z80asm refuses */

/* The cards drawn of the layout of the image (PG_CARD_LEN bytes each), 0 when it has none; S.nd their count */
static const uint8_t *img_layout(void)
{
    const uint8_t *p = layouts();
    uint8_t c, n = 0;

    for (c = 0; c < pages_img[SLG_H_NCARDS]; c++)
        n += !joins(pages_img, c);
    S.nd = n;
    while (*p != PG_END) {
        if (p[0] == pages_img[SLG_H_BTN] && p[1] == n)
            return p + 2;
        p += 2 + PG_CARD_LEN * p[1];
    }
    return 0;
}

/* The cards drawn of pages_img from its layout l: pages_dc (the places and the graph come with card_geo) and
 * pages_cmap */
static void layout(const uint8_t *l)
{
    uint8_t c, d = 0, *p = pages_dc;

    for (c = 0; c < pages_img[SLG_H_NCARDS]; c++) {
        if (joins(pages_img, c)) {
            p[DC_NP - DC_LEN] = 2;
            pages_cmap[c] = (uint8_t)(d - 1);
            continue;
        }
        p[DC_C0] = c;
        p[DC_NP] = 1;
        p[DC_X0] = l[0];
        p[DC_Y0] = l[1];
        p[DC_X1] = l[2];
        pages_cmap[c] = d++;
        p += DC_LEN;
        l += PG_CARD_LEN;
    }
}

/* Value v: the lengths of its text and unit (S.tn, un), the fields of its text and unit (S.tw, uw: as wide as their
 * widest, SLG_VF_TMAX and UMAX, or as the texts when wider), and its block, returned (S.bw: the text field, then a
 * cell and the unit field) */
static uint8_t vblock(const uint8_t *v)
{
    uint8_t f = v[SLG_V_FLAGS], t;

    S.tn = flen(v + SLG_V_TEXT, SLG_TEXT_LEN);
    S.un = flen(v + SLG_V_UNIT, SLG_UNIT_LEN);
    t = (uint8_t)((f & SLG_VF_TMAX_MASK) >> SLG_VF_TMAX_SHIFT);
    S.tw = t > S.tn ? t : S.tn;
    t = (uint8_t)(f >> SLG_VF_UMAX_SHIFT);
    S.uw = t > S.un ? t : S.un;
    S.bw = S.uw ? (uint8_t)(S.tw + 1 + S.uw) : S.tw;
    return S.bw;
}

/* The width of the place of value v: its block or its label, the wider */
static uint8_t vlen(const uint8_t *v)
{
    uint8_t n = flen(v + SLG_V_LABEL, SLG_LABEL_LEN), b = vblock(v);

    return n > b ? n : b;
}

/* 1 when value idx (card x 4 + place) of image im is there: its card, a place its card has, not empty */
static uint8_t is_val(const uint8_t *im, uint8_t idx)
{
    const uint8_t *c = im + SLG_CARD(idx >> 2);
    uint8_t i = (uint8_t)(idx & 3);

    return (uint8_t)(idx >> 2) < im[SLG_H_NCARDS] && i < c[SLG_C_NVALS] &&
           !(c[SLG_C_VAL(i) + SLG_V_FLAGS] & SLG_VF_EMPTY);
}

/* The places of card d (pages_geo) and the first column of its graph, as the mockup of O2 (gen_cardsmock.py
 * draw_grid, gen_uniformmock.py draw_card) places them: columns of places (four of a card of two pages, its first
 * page on the first row of places and the second on the second; two of a card of one page, two by two as the knobs
 * sit), each column as wide as its widest place, two cells between them; the columns centred in the card with the
 * spare cells spread between them, but on a card with a graph, whose graph takes them; a place in the middle of its
 * column; a card of one value: that one in the middle of the card, lower. 1 when they moved. */
static uint8_t card_geo(uint8_t d)
{
    uint8_t *dc = DC(d), *g, c0 = dc[DC_C0], two = (uint8_t)(dc[DC_NP] - 1), np, nc;
    uint8_t idx0 = (uint8_t)(4 * c0), cw[4], cx[4], k, j, w = 0, n = 0, step, x, nat, extra, one, y;
    uint16_t m;
    const uint8_t *cd = img_card(c0);

    np = (uint8_t)(4 << two);                 /* the places: 4, 8 on a card of two pages */
    nc = (uint8_t)(2 << two);                 /* the columns: 2, 4 */
    memcpy(pages_keep, GEO(idx0), 3 * np);
    memset(cw, 0, 4);
    for (k = 0; k < np; k++) {                /* the places: their widths, the widest of each column */
        g = GEO(idx0 + k);
        g[2] = is_val(pages_img, (uint8_t)(idx0 + k)) ? vlen(img_card((uint8_t)(c0 + (k >> 2))) + SLG_C_VAL(k & 3))
                                                      : 0;
        j = (uint8_t)(k & (nc - 1));
        if (g[2] > cw[j])
            cw[j] = g[2];
    }
    for (j = 0; j < nc; j++)
        if (cw[j]) {
            n++;
            w = (uint8_t)(w + cw[j]);
        }
    one = !two && cd[SLG_C_NVALS] == 1;
    nat = (uint8_t)(2 + w + 2 * n);           /* the border and a cell each side, the gaps */
    if (!one) {                               /* (a card of one value: its value in the middle whatever its title) */
        k = (uint8_t)(flen(cd + SLG_C_TITLE, SLG_TITLE_LEN) + 5);
        if ((cd[SLG_C_FLAGS] & SLG_CF_GLOBAL) && pages_img[SLG_H_BTN] != SLG_B_GLO)
            k = (uint8_t)(k + 9);             /* the GLOBAL tag */
        if (k > nat)
            nat = k;
    }
    w = (uint8_t)(dc[DC_X1] - dc[DC_X0] + 1);
    extra = !cd[SLG_C_GRAPH] && w > nat ? (uint8_t)(w - nat) : 0;
    step = (uint8_t)(extra / (uint8_t)(n + 1));
    x = (uint8_t)(dc[DC_X0] + 2 + step + ((uint8_t)(extra - (uint8_t)(step * (uint8_t)(n + 1))) >> 1));
    for (j = 0; j < nc; j++) {                /* where each column starts (an empty one is the last: FILTER) */
        cx[j] = x;
        x = (uint8_t)(x + cw[j] + 2 + step);
    }
    dc[DC_GX] = (uint8_t)(x - step);          /* 2 past the last place */
    y = (uint8_t)(PG_PLACE_DY + (uint8_t)(one * (PG_ONE_DY - PG_PLACE_DY)));
    m = (uint16_t)(7 << y);                   /* the rows of the first row of places, */
    if (!one)                                 /* and of the second (on a card of one: its first) */
        m |= (uint16_t)(7 << (y + PG_ROW_DY));
    dc[DC_RL] = (uint8_t)m;
    dc[DC_RH] = (uint8_t)(m >> 8);
    y = (uint8_t)(y + dc[DC_Y0]);
    for (k = 0; k < np; k++) {
        g = GEO(idx0 + k);
        j = (uint8_t)(k & (nc - 1));
        g[0] = (uint8_t)(cx[j] + ((uint8_t)(cw[j] - g[2]) >> 1));
        g[1] = (uint8_t)(y + PG_ROW_DY * (k >> (1 + two)));
    }
    return (uint8_t)memcmp(pages_keep, GEO(idx0), 3 * np);   /* (the same places: the same graph columns) */
}

uint8_t pages_rect(uint8_t idx, pg_rect_t *r)
{
    const uint8_t *g = GEO(idx);

    if (!S.ok || !S.shown || idx >= NIDX || (uint8_t)(idx >> 2) >= pages_img[SLG_H_NCARDS] || !g[2])
        return 0;
    r->x = g[0];
    r->y = g[1];
    r->w = g[2];
    r->h = 3;
    return 1;
}

/* ---- the tall glyphs: which the image needs ---- */

/* Marks (pages_tall bit 7) the characters of the text of value idx of pages_img */
static void need(uint8_t idx)
{
    const uint8_t *s = img_card((uint8_t)(idx >> 2)) + (uint8_t)(SLG_C_VAL(idx & 3) + SLG_V_TEXT);
    uint8_t n;

    for (n = SLG_TEXT_LEN; n && *s; n--, s++)
        if (*s > 32 && *s < 128)
            pages_tall[*s - 32] |= 0x80;
}

/* Frees the pairs whose character no value of the image being drawn needs (a mark and sweep). A cell that shows a
 * freed pair shows a text that changes, so the draw writes it again: the pairs still needed keep their tiles. */
static void sweep(void)
{
    uint8_t c, i;

    for (c = 0; c < NIDX; c++)
        if (is_val(pages_img, c))
            need(c);
    for (i = 0; i < PG_NTALL; i++) {
        c = pages_pair[i];
        if (c && !(pages_tall[c] & 0x80)) {
            pages_tall[c] = 0;
            pages_pair[i] = 0;
        }
    }
    for (c = 0; c < NCHARS; c++)
        pages_tall[c] &= 0x7F;
}

/* The sweep, run when a new character finds no free pair, in the middle of a part */
static void sweep_now(void)
{
    sweep();
    S.swept = 1;
}

/* ---- the graphs ---- */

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

/* Column cx of the iw columns and ih rows of a graph: its height in pixels (the keyboard: the style of a black key),
 * its G_* in S.gf and its style in S.pal (the track colour when it comes in) */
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

    k = (uint8_t)(((uint16_t)cx * (2 * n) + iw - 1) / iw);   /* (2 k + 1) of the bar at cx or after */
    k = (uint8_t)(k >> 1);                    /* (2 k + 1 >= that: the first k) */
    if (k < n && cx == (uint8_t)(((uint16_t)(2 * k + 1) * iw) / (2 * n)))
        return hpx(d[1 + k], ih);
    return 0;
}

/* The slicer: 16 steps over all rows but the last, a closed step dim as high as DEPTH leaves open (STUT all of it,
 * OFF every step dim); in the last row the step playing */
static uint8_t step_col(uint8_t cx, uint8_t iw, uint8_t ih)
{
    const uint8_t *d = G_D;
    uint8_t k, on, px;

    k = (uint8_t)(((uint16_t)cx * 16 + iw - 1) / iw);   /* the first step whose column is cx or after */
    if (k >= 16 || cx != (uint8_t)(((uint16_t)k * iw) >> 4))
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

/* The scale: a piano keyboard of solid blocks (owner O2, option A, docs/mockups/m5b-scale-o2.html): the 7 white
 * keys two cells wide down all the rows, the 5 black keys two cells wide over the joins in the top KEY_BH rows (so
 * D, G and A show their lower part), 14 columns in the middle of the graph; a 1-pixel gap at the right of each key
 * (the level tiles 8 and 7, their right column empty) and under each black key (level 7 and the solid cell with its
 * top row empty); the root white, the scale in the track colour, the rest dim. The style of the white key, G_KEY with
 * G_KR and G_KB in the G_* of the column, the style of the black key in its height byte */
static uint8_t key_style(uint8_t k, uint8_t track)
{
    if (k == G_D[2])
        return PAL_WHITE;
    return gbit(k) ? track : PAL_G3;
}

static uint8_t key_col(uint8_t cx, uint8_t iw, uint8_t ih)
{
    static const uint8_t WHITE[7] = { 0, 2, 4, 5, 7, 9, 11 };
    uint8_t c = iw > 14 ? (uint8_t)((uint8_t)(iw - 14) >> 1) : 0, k, t = S.pal;

    (void)ih;
    if (cx < c || (c = (uint8_t)(cx - c)) >= 14)
        return 0;                              /* (no G_KEY: an empty column) */
    k = WHITE[c >> 1];
    S.pal = key_style(k, t);
    S.gf = (uint8_t)(G_KEY | (c & 1));
    if (!(c & 1)) {                           /* a left cell: the black key over it is the one before this key */
        if (k != 4 && k != 11)
            S.gf |= G_KX;                     /* (the one after it over the next cell) */
        if (!c)
            return 0;
        k = WHITE[(c >> 1) - 1];
    }
    if (k == 4 || k == 11)                    /* (no black key after E or B) */
        return 0;
    S.gf |= G_KB;
    return key_style((uint8_t)(k + 1), t);
}
/* By SLG_GR_* less 1 (a table: zsdcc mis-handles a chain of tests of one value, warning 110, as keys.c says) */
static const col_t COLS[4] = { curve_col, bar_col, step_col, key_col };

static const col_t *cols(void)
{
    return COLS;                  /* a function: zsdcc adds to a banked address in line, which z80asm refuses */
}

/* The n columns at p (pages_gcol: each its height, style and G_*) of a curve or bars into the line at d, the row
 * whose bottom is b8 pixels over the bottom of the graph: the level tile of the pixels of each column in it (none
 * when it is lower). In assembly on the Next (zsdcc made about 900 T-states a cell of it, and the graphs of ENV + LFO
 * are 630 cells): the arguments as zsdcc pushes them, the bytes as one byte each. */
typedef char lvl_tiles[PG_TLEVEL == 183 ? 1 : -1];   /* (182: the tile of one pixel, less 1, in the assembly) */
#ifdef __SDCC
static void lvl_row(uint8_t *d, const uint8_t *p, uint8_t n, uint8_t b8) __naked
{
    (void)d;
    (void)p;
    (void)n;
    (void)b8;
    __asm
    ld hl, 2
    add hl, sp
    ld e, (hl)
    inc hl
    ld d, (hl)                ; de = d
    inc hl
    ld c, (hl)
    inc hl
    ld b, (hl)                ; bc = p
    inc hl
    ld a, (hl)                ; n
    inc hl
    ld h, (hl)                ; h = b8
    ld l, a                   ; l = the columns left
    or a
    ret z
pglr_loop:
    ld a, (bc)                ; the height
    sub h
    jr c, pglr_none
    jr z, pglr_none
    cp 9
    jr c, pglr_lvl
    ld a, 8
pglr_lvl:
    add a, 182
    ld (de), a
    inc bc
    inc de
    ld a, (bc)                ; the style
    ld (de), a
    inc bc
    inc bc
    inc de
    dec l
    jr nz, pglr_loop
    ret
pglr_none:
    inc bc
    inc bc
    inc bc
    inc de
    inc de
    dec l
    jr nz, pglr_loop
    ret
    __endasm;
}
#else
static void lvl_row(uint8_t *d, const uint8_t *p, uint8_t n, uint8_t b8)
{
    uint8_t y;

    for (; n; n--, d += 2, p += 3)
        if (p[0] > b8) {
            y = (uint8_t)(p[0] - b8);
            d[0] = (uint8_t)(PG_TLEVEL - 1 + (y > 8 ? 8 : y));
            d[1] = p[1];
        }
}
#endif

/* Row r (from the top) of the iw graph columns of ih rows (pages_gcol: each its height, style and G_*), into the line
 * from x. A column of a curve or bars (no G_*: lvl_row): the level tile of the pixels of its height in this row. */
static void graph_row(uint8_t r, uint8_t x, uint8_t iw, uint8_t ih)
{
    uint8_t *d = L + 2 * x, *p = pages_gcol, b = (uint8_t)(ih - 1 - r), b8 = (uint8_t)(b << 3), y, k, a;

    if (S.gplain) {
        lvl_row(d, p, iw, b8);
        return;
    }
    for (; iw; iw--, d += 2, p += 3) {
        y = p[0];
        a = p[2];
        if (!a) {                             /* (the most cells) */
            if (y > b8) {
                y = (uint8_t)(y - b8);
                d[0] = (uint8_t)(PG_TLEVEL - 1 + (y > 8 ? 8 : y));
                d[1] = p[1];
            }
            continue;
        }
        k = p[1];
        if (a & G_KEY) {
            if (r < KEY_BH && (a & G_KB)) {   /* the black key: a gap at its right (the left cell of a white key) */
                d[0] = (a & G_KR) ? PG_TKEY : (uint8_t)(PG_TLEVEL + 7);
                d[1] = y;
            } else {                          /* the white key, its top row empty under a black key */
                k = (uint8_t)(r == KEY_BH && (a & G_KB));
                d[0] = (a & G_KR) || (r < KEY_BH && (a & G_KX)) ? (uint8_t)(PG_TLEVEL + 7 - k) : (uint8_t)(PG_TKEY + k);
                d[1] = p[1];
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

/* The columns of the graph of card d (pages_gcol, S.giw of them; 0 when it has none), in the colour of the selected
 * track: from DC_GX to two cells short of its right border, the whole inside of the card down (the graph of its
 * first page: the page that continues it has the same or none) */
static void gcols(uint8_t d)
{
    const col_t *f = cols();
    const uint8_t *dc = DC(d);
    uint8_t ty, cx, pal = PAL_T(pages_img[SLG_H_TRACK] & 3), *p = pages_gcol;

    S.card = img_card(dc[DC_C0]);
    ty = S.card[SLG_C_GRAPH];
    S.gplain = ty == SLG_GR_CURVE || ty == SLG_GR_BARS;
    S.giw = dc[DC_X1] > dc[DC_GX] + 1 ? (uint8_t)(dc[DC_X1] - 1 - dc[DC_GX]) : 0;
    if (ty < SLG_GR_CURVE || ty > SLG_GR_SCALE)
        S.giw = 0;
    else
        f += ty - 1;
    for (cx = 0; cx < S.giw; cx++, p += 3) {
        S.pal = pal;
        S.gf = 0;
        p[0] = (*f)(cx, S.giw, GRAPH_H);
        p[1] = S.pal;
        p[2] = S.gf;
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

/* 1 when the white frame is on card d */
static uint8_t framed(uint8_t d)
{
    return (uint8_t)(S.frame >> 2) < pages_img[SLG_H_NCARDS] && pages_cmap[S.frame >> 2] == d;
}

/* The top border of card d with the title of its first page (white on the card with the frame, which has a G3 box;
 * the others G4 and G2) and the GLOBAL tag of a song card (not on GLO, all of whose cards are of the song) */
static void top(uint8_t d, uint8_t t0)
{
    const uint8_t *dc = DC(d), *cd = img_card(dc[DC_C0]);
    uint8_t x0 = dc[DC_X0], x1 = dc[DC_X1], n, i, tag;

    tag = (cd[SLG_C_FLAGS] & SLG_CF_GLOBAL) && pages_img[SLG_H_BTN] != SLG_B_GLO;
    pen(x0, PAL_WHITE);
    emit(t0);
    emit(0);
    n = flen(cd + SLG_C_TITLE, SLG_TITLE_LEN);
    i = (uint8_t)(x1 - x0 - 3);
    if (tag)
        i = (uint8_t)(i - 9);
    S.pal = t0 == PG_TBOX3 ? PAL_WHITE : TH_TITLE(S.theme);
    text(cd + SLG_C_TITLE, n > i ? i : n, SC_S, 0);
    S.pal = PAL_WHITE;
    emit(0);
    edge(x1, t0);
    emit((uint8_t)(t0 + 1));
    if (tag) {
        pen((uint8_t)(x1 - 8), PAL_HELP);
        str(" GLOBAL ", 8);
    }
}

/* 1 when c starts a number: a digit, +, - or . (the bits of + to 9: 43 to 57) */
static uint8_t isnum(uint8_t c)
{
    c = (uint8_t)(c - 43);
    if (c > 57 - 43)
        return 0;
    return (uint8_t)((0x7FED >> c) & 1);
}

/* Row y of place idx (its label on dy 0, its value on 1 and 2, its unit on 2) into the line: the label small in the
 * colour of its knob, in the middle of the place; the value tall in G4 (white in the frame) in a block of its text
 * field and its unit field in the middle of the place, a number at the right of the text field, a word without a unit
 * in the middle of it, a word with a unit at its left; the unit small in G3 after the text field */
static void label(const uint8_t *v, const uint8_t *g, uint8_t k)
{
    uint8_t n = flen(v + SLG_V_LABEL, SLG_LABEL_LEN);

    pen((uint8_t)(g[0] + ((uint8_t)(g[2] - n) >> 1)), PAL_T(k));
    text(v + SLG_V_LABEL, n, SC_S, 0);
}

/* (r: 0 the top row of the value, 1 the bottom one, with the unit; pal: G4, or white in the frame) */
static void tall_row(const uint8_t *v, const uint8_t *g, uint8_t r, uint8_t pal)
{
    uint8_t x, c, tn, bw = vblock(v);

    tn = S.tn;
    x = (uint8_t)(g[0] + ((uint8_t)(g[2] - bw) >> 1));
    c = S.un ? 0 : (uint8_t)((uint8_t)(bw - tn) >> 1);
    if (isnum(v[SLG_V_TEXT]))
        c = (uint8_t)(S.tw - tn);
    pen((uint8_t)(x + c), pal);
    text(v + SLG_V_TEXT, tn, SC_M, r);
    if (r) {                                  /* (no unit: none drawn) */
        pen((uint8_t)(x + S.tw + 1), PAL_G3);
        text(v + SLG_V_UNIT, S.un, SC_S, 0);
    }
}

/* Row dy of the white frame round the place at g into the line (dy 0 its top, 1..3 its sides, 4 its bottom: corners
 * and across), in the cells round the place, which no other part of the card takes */
static void ring(const uint8_t *g, uint8_t dy)
{
    uint8_t *d = L + 2 * (g[0] - 1), *e = L + 2 * (g[0] + g[2]), t = PG_TBOXW, k;

    if (dy && dy < 4)
        t = (uint8_t)(t + 5);
    else if (dy)
        t = (uint8_t)(t + 2);
    d[0] = t;
    d[1] = e[1] = PAL_WHITE;
    e[0] = (uint8_t)(t == PG_TBOXW + 5 ? t : t + 1);
    if (t != PG_TBOXW + 5)
        for (k = g[2], d += 2; k; k--, d += 2) {
            d[0] = (uint8_t)(PG_TBOXW + 4);
            d[1] = PAL_WHITE;
        }
}

/* Row y of card d into the line, its cells x0..x1, its box t0: a border, or the sides, the parts of the places on it,
 * the frame if it is on this card, and with g the graph (gcols first) */
static void crow(uint8_t d, uint8_t y, uint8_t t0, uint8_t g)
{
    const uint8_t *dc = DC(d), *v, *p;
    uint8_t x0 = dc[DC_X0], x1 = dc[DC_X1], r = (uint8_t)(y - dc[DC_Y0]), idx, k, n, dy;
    uint16_t m = (uint16_t)(dc[DC_RL] | dc[DC_RH] << 8) | S.rring;

    if (!r) {
        top(d, t0);
        return;
    }
    pen(x0, PAL_WHITE);
    if (r == PG_CARD_H - 1) {
        emit((uint8_t)(t0 + 2));
        edge(x1, t0);
        emit((uint8_t)(t0 + 3));
        return;
    }
    blank(x0, (uint8_t)(x1 - x0 + 1));
    idx = (uint8_t)(4 * dc[DC_C0]);
    p = GEO(idx);
    v = img_card(dc[DC_C0]) + SLG_C_VAL(0);
    n = (m >> r) & 1 ? (uint8_t)(4 * dc[DC_NP]) : 0;   /* (a row with no part of a place: none) */
    for (k = 0; k < n; k++, idx++, p += 3, v += SLG_VAL_LEN) {
        if (k == 4)
            v += SLG_CARD_LEN - 4 * SLG_VAL_LEN;   /* the page that continues it */
        if (!p[2])
            continue;
        dy = (uint8_t)(y - p[1]);
        if (!dy)
            label(v, p, (uint8_t)(k & 3));
        else if (dy < 3)
            tall_row(v, p, (uint8_t)(dy - 1), idx == S.frame ? PAL_WHITE : PAL_G4);
        if (idx == S.frame && (uint8_t)(dy + 1) < 5)
            ring(p, (uint8_t)(dy + 1));
    }
    if (g && S.giw && r <= GRAPH_H)
        graph_row((uint8_t)(r - 1), dc[DC_GX], S.giw, GRAPH_H);
    L[2 * x0] = L[2 * x1] = (uint8_t)(t0 + 5);    /* the sides last: a place too wide for its card stays in it */
    L[2 * x0 + 1] = L[2 * x1 + 1] = PAL_WHITE;
}

/* Rows ya..yb of card d made, their cells xa..xb written; g: the graph too */
static void rows(uint8_t d, uint8_t ya, uint8_t yb, uint8_t xa, uint8_t xb, uint8_t g)
{
    uint8_t t0 = PG_TBOX2;

    S.rring = 0;
    if (framed(d)) {                          /* the rows of the frame: from the one over its place, five */
        t0 = PG_TBOX3;
        S.rring = (uint16_t)(0x1F << (uint8_t)(GEO(S.frame)[1] - 1 - DC(d)[DC_Y0]));
    }
    if (g)
        gcols(d);
    for (; ya <= yb; ya++) {
        crow(d, ya, t0, g);
        put(ya, xa, (uint8_t)(xb - xa + 1));
    }
}

/* Card d whole */
static void card(uint8_t d)
{
    const uint8_t *dc = DC(d);

    rows(d, dc[DC_Y0], (uint8_t)(dc[DC_Y0] + PG_CARD_H - 1), dc[DC_X0], dc[DC_X1], 1);
}

/* The last column of the places of card d: one short of its graph, or of its right border */
static uint8_t vlast(uint8_t d)
{
    const uint8_t *dc = DC(d);

    return img_card(dc[DC_C0])[SLG_C_GRAPH] ? (uint8_t)(dc[DC_GX] - 1) : (uint8_t)(dc[DC_X1] - 1);
}

/* Every card of the image, its places worked out first, then the rows under them empty down to the key hints */
static void cards(void)
{
    uint8_t d, y = 0;

    for (d = 0; d < S.nd; d++) {
        card_geo(d);
        card(d);
        if (DC(d)[DC_Y0] + PG_CARD_H > y)
            y = (uint8_t)(DC(d)[DC_Y0] + PG_CARD_H);
    }
    blank(0, SCR_W);
    for (; y < PG_HINT_Y; y++)
        put(y, 0, SCR_W);
}

/* The parts of the image that differ from the one drawn (pages_old, the same header and the same cards drawn): a
 * card whose places moved, or a page of it whose title, count, flags or graph kind changed, whole; else the places
 * whose value changed and its graph if the data of its first page did */
static void update(void)
{
    const uint8_t *n, *o, *dc, *g;
    uint8_t d, c, k, idx, ch;

    for (d = 0; d < S.nd; d++) {
        dc = DC(d);
        ch = card_geo(d);
        for (c = dc[DC_C0]; c < dc[DC_C0] + dc[DC_NP]; c++)
            ch |= memcmp(img_card(c), old_card(c), SLG_C_VAL(0)) != 0;
        if (ch) {
            card(d);
            continue;
        }
        for (k = 0, idx = (uint8_t)(4 * dc[DC_C0]); k < 4 * dc[DC_NP]; k++, idx++) {
            g = GEO(idx);
            n = img_card((uint8_t)(idx >> 2)) + SLG_C_VAL(idx & 3);
            o = old_card((uint8_t)(idx >> 2)) + SLG_C_VAL(idx & 3);
            if (g[2] && memcmp(n, o, SLG_VAL_LEN))
                rows(d, g[1], (uint8_t)(g[1] + 2), g[0], (uint8_t)(g[0] + g[2] - 1), 0);
        }
        n = img_card(dc[DC_C0]);
        if (n[SLG_C_GRAPH] && memcmp(n + SLG_C_GDATA, old_card(dc[DC_C0]) + SLG_C_GDATA, SLG_GDATA_LEN))
            rows(d, (uint8_t)(dc[DC_Y0] + 1), (uint8_t)(dc[DC_Y0] + GRAPH_H), dc[DC_GX], (uint8_t)(dc[DC_X1] - 2), 1);
    }
}

/* ---- the white frame ---- */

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

/* The first value of the first card (a page that continues none) of image im after the one of the frame, round
 * (after: the first card from 0), whose family is the button b (SLG_C_FAM); NONE: none */
static uint8_t fam_next(const uint8_t *im, uint8_t b, uint8_t after)
{
    uint8_t n = im[SLG_H_NCARDS], c = (uint8_t)(S.frame >> 2), k;

    while (c && c < n && joins(im, c))
        c--;
    if (!after)
        c = (uint8_t)(n - 1);
    for (k = 0; k < n; k++) {
        c = (uint8_t)(c + 1 < n ? c + 1 : 0);
        if (!joins(im, c) && im[SLG_CARD(c) + SLG_C_FAM] == b)
            return seek(im, (uint8_t)(4 * c), 1);
    }
    return NONE;
}

/* The frame drawn where S.frame is: on the same card the rows of the rings it left and took, in the cells of the
 * places; else the two cards */
static void reframe(void)
{
    uint8_t o = S.fdrawn, n = S.frame, d = pages_cmap[n >> 2], ya, yb;

    S.fdrawn = n;
    if ((uint8_t)(o >> 2) >= pages_img[SLG_H_NCARDS] || pages_cmap[o >> 2] != d) {
        if ((uint8_t)(o >> 2) < pages_img[SLG_H_NCARDS])
            card(pages_cmap[o >> 2]);
        card(d);
        return;
    }
    ya = GEO(o)[1];
    yb = GEO(n)[1];
    if (ya > yb) {
        yb = ya;
        ya = GEO(n)[1];
    }
    rows(d, (uint8_t)(ya - 1), (uint8_t)(yb + 3), (uint8_t)(DC(d)[DC_X0] + 1), vlast(d), 0);
}

/* The steps not sent yet as one SLC_PAGE: 1 when sent (or none, or dropped), 0 while the ring is full (they stay).
 * SLC_PAGE acts on the track the Pi has selected: steps made on another track than kbd_track are dropped, as a track
 * key in their frame (main sends SLC_SELECT) would take them to the new one */
static uint8_t flush(void)
{
    uint8_t a[5];

    if (!S.pend)
        return 1;
    if (S.ptrk != kbd_track) {
        S.pend = 0;
        return 1;
    }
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
 * or track go first (if the ring refuses them, these n are dropped). None on the image of another track than
 * kbd_track (a track key: the image of the new one has not come yet) */
static void step(int8_t n)
{
    int16_t p;

    if (!S.shown || !is_val(pages_old, S.frame) || pages_old[SLG_H_TRACK] != kbd_track)
        return;
    if (S.pend && (S.pidx != S.frame || S.ptrk != kbd_track) && !flush())
        return;
    S.pidx = S.frame;
    S.ptrk = kbd_track;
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
    pen(LC_BPM_X, TH_TITLE(S.theme));
    str("BPM", 3);
    if (v) {
        pen(LC_BPM_X + 4, PAL_G4);
        str(sh_int(n, v->bpm), 4);
    }
    if (oct) {
        pen(LC_OCT_X, TH_LABEL(S.theme));
        str("OCT", 3);
        pen(LC_OCT_X + 4, PAL_G4);
        emit(oct < 0 ? 45 - 32 : 43 - 32);               /* minus or plus */
        emit((uint8_t)(16 + (oct < 0 ? -oct : oct)));
    }
    pen(LC_TRACK_X, TH_LABEL(S.theme));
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

/* Row 31: the engine (white) and sound (G4) of the selected track, then the screen (its families: ENV LFO, SEL ARP),
 * its pages and the title of the card with the frame (its first page), G3, of the image drawn */
static void ftext(const sl_view_t *v)
{
    uint8_t sel = v ? (uint8_t)(v->sel & 3) : 0, n = pages_old[SLG_H_NCARDS], c = (uint8_t)(S.frame >> 2);
    uint8_t b2 = SLG_SECOND(SLG_SCREEN(pages_btn));
    const char *e = v && sel != SLC_DRUMS ? nm_engine(v->trk[sel].engine) : 0;
    const uint8_t *tt;
    char b[7];

    if (joins(pages_old, c))
        c--;
    tt = old_card(c) + SLG_C_TITLE;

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
    str(btn_name(SLG_SCREEN(pages_btn)), 4);
    if (b2 < SLG_B_HOME) {
        S.x++;
        str(btn_name(b2), 4);
    }
    S.x = (uint8_t)(S.x + 2);
    str(sh_int(b, n), 1);
    if (n == 1)
        str(" PAGE  ", 7);
    else
        str(" PAGES  ", 8);
    text(tt, flen(tt, SLG_TITLE_LEN), SC_S, 0);
}

/* Row y: the status bar, a row of the footer, the key hints or the rule under the bar */
static void row(uint8_t y, const sl_view_t *v)
{
    uint8_t i;

    blank(0, SCR_W);
    if (y == LC_BAR_Y) {
        bar(v);
    } else if (y == LC_FSTEP_Y) {
        if (v)
            steps(v);
    } else if (y == LC_FTEXT_Y) {
        ftext(v);
    } else if (y == PG_HINT_Y) {
        pen(PG_HINT_X, PAL_G3);
        str(PG_HINT, sizeof PG_HINT - 1);
    } else {
        for (i = 0; i < SCR_W; i++)
            L[2 * i] = TL_RULE;
    }
    put(y, 0, SCR_W);
}

/* ---- the tiles ---- */

/* The transport: a white triangle when playing, a G4 square when stopped (cards.c), 16 x 8 pixels from x 2 (SHAPES) */
static void transport(uint8_t playing)
{
    const uint8_t *s = &SHAPES[8][0];

    S.play = playing;
    if (playing)
        s += 16;
    def_bits(PG_TPLAY, s, playing ? ART_WHITE : ART_G4);
    def_bits((uint8_t)(PG_TPLAY + 1), s + 8, playing ? ART_WHITE : ART_G4);
}

/* The fixed tiles: the boxes (G3, G2 and the white frame), the keys, the levels (a column of 7 pixels, a gap to the
 * next), the transport */
static void def_tiles(void)
{
    uint8_t r[8], q, i;
    const uint8_t *s = &SHAPES[0][0];

    for (i = 0; i < 6; i++, s += 8) {
        def_bits((uint8_t)(PG_TBOX3 + i), s, ART_G3);
        def_bits((uint8_t)(PG_TBOX2 + i), s, ART_G2);
        def_bits((uint8_t)(PG_TBOXW + i), s, ART_WHITE);
    }
    for (i = 0; i < 2; i++, s += 8)
        def_bits((uint8_t)(PG_TKEY + i), s, ART_INK);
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

/* 1 when pages_img holds an image of the screen of pages_btn with a layout: its cards drawn then (layout) */
static uint8_t valid(void)
{
    const uint8_t *l;

    if (pages_img[SLG_H_VER] != SLG_VER || pages_img[SLG_H_BTN] != SLG_SCREEN(pages_btn) || !(l = img_layout()))
        return 0;
    layout(l);
    return 1;
}

/* 1 when a page of pages_img continues another where one of the image drawn does not, or the other way round: the
 * cards drawn are others */
static uint8_t rejoined(void)
{
    uint8_t c;

    for (c = 0; c < pages_img[SLG_H_NCARDS]; c++)
        if (joins(pages_img, c) != joins(pages_old, c))
            return 1;
    return 0;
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
    pages_seq = S.ok = S.shown = S.framed = S.frame = S.help_t = S.pend = 0;
    S.play = 0xFF;                /* the transport tiles are defined by the first draw */
    S.want = btn;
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
    if (got && (S.ok = valid()) != 0) {
        y = S.want != NONE ? fam_next(pages_img, S.want, 0) : NONE;
        if (y != NONE)
            S.frame = y;
        else
            clamp(pages_img);
        S.want = NONE;
    }
    if (full || (v && v->theme != S.theme))
        S.redo = 1;
    if (S.help_t && !--S.help_t)
        S.help_msg = 0;
    if (S.ok && (got || S.redo)) {
        y = S.redo || !S.shown;
        if (y) {
            S.theme = v ? v->theme : TH_MONO;
            theme_styles(S.theme);
            def_tiles();
            row(LC_RULE_Y, v);
        }
        S.swept = 0;
        if (y || memcmp(pages_img, pages_old, SLG_HDR) || rejoined()) {
            row(PG_HINT_Y, v);
            cards();
            S.fdrawn = S.frame;
        } else {
            update();
        }
        memcpy(pages_old, pages_img, SLG_CARD(pages_img[SLG_H_NCARDS]));
        S.shown = 1;
        S.redo = 0;
    }
    if (!S.shown) {
        if (!S.framed) {          /* the screen before is cleared, the rules and the hints stand until the image */
            S.framed = 1;
            S.theme = v ? v->theme : TH_MONO;
            theme_styles(S.theme);
            for (y = 0; y < SCR_H; y++) {
                blank(0, SCR_W);
                put(y, 0, SCR_W);
            }
            row(LC_RULE_Y, v);
            row(PG_HINT_Y, v);
        }
        y = v && (v->flags & SLS_F_PLAYING);
        if (y != S.play)
            transport(y);
        row(LC_BAR_Y, v);         /* the status bar and the steps, not the footer text (it reads the image) */
        row(LC_FSTEP_Y, v);
        return;
    }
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

/* A page key of button b on this screen (pages.h): the same key the first value of the next card of its family, the
 * other family of the screen its first card (and the button of the screen: the bar, the steps, the view main sends);
 * before the first image the frame goes there when it comes. 0: another screen, main opens it. */
static uint8_t family(uint8_t b)
{
    uint8_t i;

    if (b >= SLG_B_HOME || SLG_SCREEN(b) != SLG_SCREEN(pages_btn))
        return 0;
    i = b != pages_btn;
    pages_btn = b;
    if (!S.shown) {
        if (i)
            S.want = b;
    } else if ((i = fam_next(pages_old, b, !i)) != NONE) {
        S.frame = i;
    }
    return 1;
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
    case ACT_PAGES:               /* a page key of this screen: its family */
        return family(btn_of((uint8_t)a.arg));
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
    pages_seq = S.shown = S.framed = S.ok = S.pend = 0;
    S.play = 0xFF;
    if (!TH_SCREEN(app_screen))
        scr_styles(scr_styles_m2);
}
