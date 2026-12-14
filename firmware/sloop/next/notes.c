/* SPDX-License-Identifier: GPL-3.0-only */
/* notes: see notes.h; the cells are those of layout.h (LN_*, with LC_* for the status bar and the footer). The roll
 * is ported from SLOOP ui_draw.c:254 graph_roll on the cells of the mockup m3-notes.html. No apostrophes in this file
 * (z88dk pragma pre-pass).
 *
 * As in steps.c, nothing of what is on the screen is copied here but a few bytes (the c_* below): each part is drawn
 * from the state into a row of tiles, and scr_tiles_diff writes the cells of it that differ from the screen. A roll
 * column is worked out from the pattern copy each time it is drawn (column below): the codes of its 15 cells (the
 * shape of the upper and of the lower semitone, NH_*), then their tiles and styles, written by scr_col_diff. */
#include <stdint.h>
#include <string.h>
#include "scr.h"
#include "layout.h"
#include "notes.h"
#include "cards.h"
#include "names.h"
#include "shared.h"
#include "screens.h"
#include "kbd.h"
#include "../proto/sloop_cmd.h"
#include "../proto/sloop_pattern.h"
#define SL_IDS_NO_NAMES
#define SL_IDS_NO_LANES
#include "sloop_ids.h"

/* The screen bank SB_NOTES (screens.h), its own: code and rodata; the data and BSS stay resident */
#ifdef __SDCC
#pragma codeseg BANK_29
#pragma constseg BANK_29
#endif

#define NONE  ((uint8_t)0xFF)
#define OCT0  48                  /* kbd_base at octave 0 */
#define ROWS  LN_ROLL_H
#define TOPP  (2 * LN_ROLL_H - 1) /* the top pitch of the roll over notes_lo */
#define LOMAX (127 - TOPP)        /* the highest notes_lo: 98 */

uint8_t notes_zoom, notes_arm, notes_lo;
#ifndef __SDCC
notes_work_t notes_work;
#define WORK(f) (notes_work.f++)
#define CELLS(n) (notes_work.cells += (n))
#define OVER() (notes_work.over = 1)
#else
#define WORK(f)
#define CELLS(n)
#define OVER()
#endif

/* What is on the screen: the track, the copy (pat_ok), its length, the view (steps across, the first, the shift of a
 * step in cells), the note under edit (step, pitch, steps, named), the playhead (step and roll column), the frame,
 * the card of the footer, the octave, and the footer steps */
static uint8_t c_trk = NONE, c_ok, c_len, c_nv, c_v0, c_sh, c_cur, c_cp, c_cl, c_named, c_pos, c_ph, c_fsel, c_card;
static uint8_t c_oct, c_flen, c_valid;
static uint8_t c_ce;              /* the first roll cell past the length */
static uint8_t c_rb[2 * ROWS];    /* the empty cells of the roll rows: tile, style (rstyles) */
static uint8_t c_tr[8], c_nt;     /* the rows with a note in the column drawn, how many (put_note) */
static uint8_t c_nr, c_nx, c_nw;  /* the name of the note under edit: its row (NONE none), first cell, width */
static uint8_t c_occ[8];
static const uint8_t *c_pat;      /* the steps of the copy shown */
static const char *c_name;        /* the name of the note under edit (TXT 0) */
static const sl_view_t *cv;       /* the state of the last notes_draw, for the bar */
/* The messages over the status bar, drawn only while the screen shows (c_shown: from its full draw to notes_leave) */
static uint8_t help_t, c_shown;
static const char *help_msg;
static const char *status_msg;

static const char *const LABEL[NV_N] = {
    "NOTE", "PITCH", "LEN", "FORCE", "SLIDE", "NUDGE", "FILL", "MOVE", "COPY", "DELETE", "LEN", "DIV", "SWG", "GATE",
};
static const char *const FORCE_N[5] = { "GHOST", "SOFT", "NORM", "HARD", "ACC" };
static const char *const FILL_N[3] = { "NORMAL", "FILL", "NO FILL" };
/* The values (vals.h): vi is where SLS_VALS has each on SLV_NOTES (sloop_state.h) */
static const val_t V_NOTES[NV_N] = {
    { VK_EDIT, SLE_N_CURSOR, 0, 0 },
    { VK_EDIT, SLE_N_PITCH, 3, 0 },
    { VK_EDIT, SLE_N_LEN, 4, 0 },
    { VK_EDIT, SLE_N_FORCE, 5, 0 },
    { VK_EDIT, SLE_N_SLIDE, 6, 0 },
    { VK_EDIT, SLE_N_NUDGE, 7, 0 },
    { VK_EDIT, SLE_N_FILL, 8, 0 },
    { VK_LOCAL, SLE_N_MOVE, 0, 0 },
    { VK_LOCAL, SLE_N_COPY, 0, 0 },
    { VK_LOCAL, SLE_N_DELETE, 0, 0 },
    { VK_PARAM, SL_P_SLEN, 9, 0 },
    { VK_PARAM, SL_P_SDIV, 10, 0 },
    { VK_PARAM, SL_P_SSWING, 11, 0 },
    { VK_PARAM, SL_P_SGATE, 12, 0 },
};

/* ---- text ---- */

static char *cat(char *b, const char *s)
{
    char *d = b;

    while (*d)
        d++;
    while ((*d++ = *s++) != 0)
        ;
    return b;
}

/* s in a field of w cells at (x, y) from cell dx, the rest blank, all in text style pal */
static void put(uint8_t x, uint8_t y, uint8_t w, uint8_t dx, const char *s, uint8_t pal)
{
    uint8_t b[SCR_W];

    memset(b, 0, w);
    for (; *s; s++, dx++) {
        if (dx >= w) {
            OVER();
            break;
        }
        b[dx] = (uint8_t)(*s - CH_SPACE);
    }
    scr_tiles_diff(x, y, b, w, pal);
}

/* A value in a field of w cells: s in pal, then the unit u in G3 at once after it, the rest blank */
static void vput(uint8_t x, uint8_t y, uint8_t w, const char *s, uint8_t pal, const char *u)
{
    uint8_t b[SCR_W], n = 0, m;

    memset(b, 0, w);
    for (; *s && n < w; s++)
        b[n++] = (uint8_t)(*s - CH_SPACE);
    for (m = n; *u && m < w; u++)
        b[m++] = (uint8_t)(*u - CH_SPACE);
#ifndef __SDCC
    if (*s || *u)
        OVER();
#endif
    if (n)
        scr_tiles_diff(x, y, b, n, pal);
    if (n < w)
        scr_tiles_diff(x + n, y, b + n, w - n, PAL_G3);
}

/* v in decimal, then s, into b */
static char *num(char *b, int16_t v, const char *s)
{
    char t[7];

    strcpy(b, sh_int(t, v));
    cat(b, s);
    return b;
}

/* The name of pitch p, a C (60: C4), into b */
static char *cname(char *b, uint8_t p)
{
    char t[7];

    b[0] = CH_A + 2;
    strcpy(b + 1, sh_int(t, (int16_t)(p / 12) - 1));
    return b;
}

static int16_t clamp(int16_t v, int16_t lo, int16_t hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

/* One cell, written only if it changed */
static void vcell(uint8_t x, uint8_t y, uint8_t t, uint8_t pal)
{
    scr_tiles_diff(x, y, &t, 1, pal);
}

/* ---- tiles and styles ---- */

/* Pixels x0..x1 (0..7, x0 <= x1) of the tile row at d (4 bytes, the left pixel in the high nibble) in colour c */
static void span(uint8_t *d, uint8_t x0, uint8_t x1, uint8_t c)
{
    d += x0 >> 1;
    if (x0 & 1) {
        *d = (uint8_t)((*d & 0xF0) | c);
        d++;
        x0++;
    }
    for (; x0 < x1; x0 += 2)
        *d++ = (uint8_t)(c << 4 | c);
    if (x0 == x1)
        *d = (uint8_t)((*d & 0x0F) | (c << 4));
}

/* The half shapes NH_* (notes.h): their colour (high nibble) and form */
#define S_START 1                 /* the first cell: from pixel 1 (the gap of a step start), the left edge */
#define S_END   2                 /* the last cell: the right edge */
#define S_HOL   4                 /* hollow */
#define S_CAP   8                 /* solid: a white cap on pixels 1 and 2; with S_HOL: the stub of a SLIDE */
#define SC(c)   ((uint8_t)((c) << 4))
static const uint8_t SHP[15] = {
    0,
    SC(ART_FULL) | S_START, SC(ART_FULL),                                      /* FS FB */
    SC(ART_DIM) | S_START, SC(ART_DIM),                                        /* GS GB */
    SC(ART_FULL) | S_HOL | S_START, SC(ART_FULL) | S_HOL,                       /* SS SB */
    SC(ART_FULL) | S_HOL | S_END, SC(ART_FULL) | S_HOL | S_START | S_END,      /* SE S1 */
    SC(ART_FULL) | S_CAP | S_START, SC(ART_FULL) | S_HOL | S_CAP,              /* AS ST */
    SC(ART_WHITE) | S_HOL | S_START, SC(ART_WHITE) | S_HOL,                     /* WS WB */
    SC(ART_WHITE) | S_HOL | S_END, SC(ART_WHITE) | S_HOL | S_START | S_END,    /* WE W1 */
};
/* The first-cell shapes, in the order of NT_BEAT (FS GS SS S1 AS WS W1); NONE: a shape from pixel 0 */
static const uint8_t START_I[15] = { NONE, 0, NONE, 1, NONE, 2, NONE, NONE, 3, 4, NONE, 5, NONE, NONE, 6 };

/* 1 for a shape from pixel 0 (not a first cell). A function: START_I[s] in line made zsdcc take the high byte of
 * the banked address (START_I / 256), out of the byte range of z80asm, which warns */
static uint8_t body(uint8_t s)
{
    return !(SHP[s] & S_START);
}

/* Pixels x0 (0 or 1) to 7 of the tile row at d in colour c */
static void srow(uint8_t *d, uint8_t x0, uint8_t c)
{
    uint8_t cc = (uint8_t)(c << 4 | c);

    d[0] = x0 ? (uint8_t)((d[0] & 0xF0) | c) : cc;
    d[1] = cc;
    d[2] = cc;
    d[3] = cc;
}

/* Shape s on the three rows from d (tile bytes) */
static void shape(uint8_t *d, uint8_t s)
{
    uint8_t f = SHP[s], c = f >> 4, x0 = f & S_START;

    if ((f & (S_HOL | S_CAP)) == (S_HOL | S_CAP)) {
        span(d + 4, 0, 3, c);
        return;
    }
    srow(d, x0, c);
    srow(d + 8, x0, c);
    if (!(f & S_HOL)) {
        srow(d + 4, x0, c);
        if (f & S_CAP) {                      /* pixels 1 and 2 white */
            d[0] = (uint8_t)((d[0] & 0xF0) | ART_WHITE);
            d[1] = (uint8_t)((d[1] & 0x0F) | (ART_WHITE << 4));
            d[4] = d[0];
            d[5] = d[1];
            d[8] = d[0];
            d[9] = d[1];
        }
        return;
    }
    if (f & S_START)
        d[4] = (uint8_t)((d[4] & 0xF0) | c);
    if (f & S_END)
        d[7] = (uint8_t)((d[7] & 0xF0) | c);
}

/* The tile at d as the empty roll cell e (32 bytes) with shape s on the upper (h 0) or lower half (h 1); s 0 none.
 * Returns the next tile (tiles are 32 bytes apart). */
static uint8_t *cell_art(uint8_t *d, const uint8_t *e, uint8_t s, uint8_t h)
{
    memcpy(d, e, 32);
    if (s)
        shape(d + (h << 4), s);
    return d + 32;
}

/* The transport: a white triangle (playing) or a G4 square (stopped), 16 x 8 pixels at d (two tiles; cards.c) */
static void transport(uint8_t *d, uint8_t playing)
{
    uint8_t x, y, w, c;

    memset(d, 0, 2 * 32);
    for (y = 1; y < 8; y++) {
        if (playing)
            w = (uint8_t)(3 * (y < 4 ? y : 8 - y));
        else
            w = (y >= 2 && y <= 6) ? 10 : 0;
        if (!w)
            continue;
        x = (uint8_t)(1 + w);                 /* the last pixel: 2 .. 1 + w, across the two tiles */
        c = playing ? ART_WHITE : ART_G4;
        span(d + (y << 2), 2, x < 7 ? x : 7, c);
        if (x >= 8)
            span(d + 32 + (y << 2), 0, (uint8_t)(x - 8), c);
    }
}

/* Row j of a lower bar tile at d: a bar (b 2) or a dot (b 1, rows 5 and 6) on pixels x and x + 1 */
static void bar_lo(uint8_t *d, uint8_t x, uint8_t b, uint8_t j)
{
    if (b == 2)
        span(d, x, (uint8_t)(x + 1), ART_MID);
    else if (b == 1 && j >= 5)
        span(d, x, (uint8_t)(x + 1), ART_G2);
}

/* The edges of the box tiles NT_BOX + 0..7 (TL TR BL BR T B L R): 1 the top row, 2 the bottom, 4 pixels 0 and 1,
 * 8 pixels 6 and 7 (as scr.c draws TL_FRAME_*) */
static const uint8_t BOXF[8] = { 5, 9, 6, 10, 1, 2, 4, 8 };

/* The box tiles at d by their edges f (BOXF: a parameter, as the address of a table in a local made zsdcc take its
 * high byte, out of the byte range of z80asm) */
static void box_art(uint8_t *d, const uint8_t *f)
{
    uint8_t i, j, t;

    for (i = 0; i < 8; i++, d += 32) {
        t = *f++;
        for (j = 0; j < 32; j += 4) {
            d[j] = (t & 4) ? ART_INK << 4 | ART_INK : 0;
            d[j + 1] = 0;
            d[j + 2] = 0;
            d[j + 3] = (t & 8) ? ART_INK << 4 | ART_INK : 0;
        }
        if (t & 1)
            memset(d, ART_INK << 4 | ART_INK, 4);
        if (t & 2)
            memset(d + 28, ART_INK << 4 | ART_INK, 4);
    }
}

/* Every tile of the screen (notes.h NT_*), each written once: the roll tiles from the empty cells e, one for each
 * line on pixel 0 (none, a beat, a bar, the playhead) */
static const uint8_t LINE[4] = { 0, ART_G2, ART_G3, ART_WHITE };

static void art(void)
{
    const uint8_t *s;
    uint8_t e[4][32], *d, i, j;

    memset(e[0], 0, 16);
    memset(e[0] + 16, ART_INK << 4 | ART_INK, 12);
    memset(e[0] + 28, ART_MID << 4 | ART_MID, 4);
    for (i = 1, s = LINE + 1; i < 4; i++, s++) {   /* a pointer: LINE[i] made zsdcc take LINE / 256 */
        memcpy(e[i], e[0], 32);
        for (j = 0; j < 32; j += 4)
            e[i][j] = (uint8_t)((e[i][j] & 0x0F) | (*s << 4));
    }
    d = scr_tiledef(NT_E(0));
    for (i = 0; i < 4; i++)
        d = cell_art(d, e[i], 0, 0);
    for (i = 0; i < 2; i++)                   /* NT_TOP, NT_BOT */
        for (j = 1; j < 15; j++)
            d = cell_art(d, e[0], j, i);
    for (i = 0; i < 4; i++)                   /* NT_BEAT: the halves (lo) and lines (b), the 7 first cells each */
        for (j = 1; j < 15; j++)
            if (!body(j))
                d = cell_art(d, e[1 + (i & 1)], j, i >> 1);
    for (i = 0; i < 4; i++) {                 /* NT_DUAL */
        d = cell_art(d, e[0], (i >> 1) ? NH_FB : NH_FS, 0);
        shape(d - 16, (i & 1) ? NH_FB : NH_FS);
    }
    d = scr_tiledef(NT_CAP);
    memset(d, 0, 32);
    for (i = 4; i < 8; i++)
        span(d + (i << 2), 0, i < 6 ? 0 : 2, ART_WHITE);
    transport(scr_tiledef(NT_PLAY), 1);
    transport(scr_tiledef((uint8_t)(NT_PLAY + 2)), 0);
    box_art(scr_tiledef(NT_BOX), BOXF);
    d = scr_tiledef(NT_VRULE);
    memset(d, 0, (NT_END - NT_VRULE) * 32);
    for (i = 0; i < 32; i += 4)
        span(d + i, 3, 4, ART_G2);
    d += 32;                                  /* NT_BAR_UP: rows 2..7 of the left (1), right (2) or both bars */
    for (i = 0; i < 3; i++, d += 32)
        for (j = 8; j < 32; j += 4) {
            if ((i + 1) & 1)
                span(d + j, 1, 2, ART_MID);
            if ((i + 1) & 2)
                span(d + j, 5, 6, ART_MID);
        }
    for (i = 1; i < 9; i++, d += 32)          /* NT_BAR_LO: left i / 3, right i % 3 (1 a dot, 2 a bar) */
        for (j = 0; j < 7; j++) {
            bar_lo(d + (j << 2), 1, i >= 6 ? 2 : i >= 3, j);
            bar_lo(d + (j << 2), 5, (uint8_t)(i - 3 * (i >= 6 ? 2 : i >= 3)), j);
        }
    span(d + 4, 1, 2, ART_WHITE);             /* NT_BAR_PH */
    span(d + 8, 1, 2, ART_WHITE);
    span(d + 36, 5, 6, ART_WHITE);
    span(d + 40, 5, 6, ART_WHITE);
}

static void style(scr_style_t *s, uint16_t bg, uint16_t ink, uint16_t mid, const scr_style_t *r)
{
    s->bg = bg;
    s->ink = ink;
    s->full = r->full;
    s->mid = mid;
    s->dim = r->dim;
}

/* The text styles of the screen for track k (notes.h) */
static void styles(uint8_t k)
{
#ifdef __SDCC
    scr_style_t t[16];
#else
    static scr_style_t t[16];     /* the host screen keeps the pointer */
#endif
    const scr_style_t *r = &scr_styles_m2[PAL_T(k)];

    memcpy(t, scr_styles_m2, sizeof t);
    style(&t[NS_INV], r->full, C_BLACK, r->mid, r);
    style(&t[NS_R1], C_G1, C_BLACK, C_G2, r);
    style(&t[NS_R2], C_G1, C_BLACK, C_BLACK, r);
    style(&t[NS_R3], C_BLACK, C_BLACK, C_BLACK, r);
    style(&t[NS_R4], C_BLACK, C_G1, C_G1, r);
    style(&t[NS_RP], C_BLACK, C_BLACK, C_BLACK, &scr_styles_m2[PAL_WHITE]);
    t[NS_RP].dim = C_WHITE;
    style(&t[NS_G2], C_BLACK, C_G2, C_G4, &scr_styles_m2[PAL_WHITE]);
    scr_styles(t);
}

/* ---- the roll ---- */

/* The roll is drawn a column at a time (column below): the notes of a column are those of the note chain over its
 * step (a NOTE step and the TIEs after it, note_len of SLOOP ui.c), found by walking back over the TIEs, so a
 * column costs the same however busy the pattern is, and the playhead draws two. */

/* The roll row of pitch p, or NONE out of view */
static uint8_t prow(uint8_t p)
{
    return (p < notes_lo || p > notes_lo + TOPP) ? NONE : (uint8_t)((notes_lo + TOPP - p) >> 1);
}

/* The roll cell of step j of the view (j at most v0 + nv) */
static uint8_t jcell(uint8_t j)
{
    return (uint8_t)((j - c_v0) << c_sh);
}

/* Where the name of the note under edit goes (c_nr its row, NONE without one; c_nx, c_nw its first cell and width) */
static void name_at(void)
{
    uint8_t r = c_named ? prow(c_cp) : NONE, n = (uint8_t)strlen(c_name);

    c_nr = r == NONE ? NONE : r ? (uint8_t)(r - 1) : 1;
    c_nx = jcell(c_cur);
    c_nw = (uint8_t)(n > LN_ROLL_W - c_nx ? LN_ROLL_W - c_nx : n);
}

/* Shape s at pitch p into the codes of a column (upper << 4 | lower); a stub (NH_ST) only into an empty half */
static void put_note(uint8_t *col, uint8_t p, uint8_t s)
{
    uint8_t d = (uint8_t)(notes_lo + TOPP - p);

    if (d > TOPP)
        return;
    col += d >> 1;
    if (!*col)                        /* a row with a note: column() draws it */
        c_tr[c_nt++] = d >> 1;
    if (d & 1) {
        if (s != NH_ST || !(*col & 0x0F))
            *col = (uint8_t)((*col & 0xF0) | s);
    } else if (s != NH_ST || !(*col & 0xF0)) {
        *col = (uint8_t)((*col & 0x0F) | (s << 4));
    }
}

/* The body, end, start and lone cell shapes of a bar (index first << 1 | last), by class: 0 F, 1 G, 2 S, 3 A, 4 W */
static const uint8_t SH[5][4] = {
    { NH_FB, NH_FB, NH_FS, NH_FS },
    { NH_GB, NH_GB, NH_GS, NH_GS },
    { NH_SB, NH_SE, NH_SS, NH_S1 },
    { NH_FB, NH_FB, NH_AS, NH_AS },
    { NH_WB, NH_WE, NH_WS, NH_W1 },
};

/* The shape of class k at index i (SH) */
static uint8_t sh_of(uint8_t k, uint8_t i)
{
    return ((const uint8_t *)SH)[(k << 2) + i];   /* SH as one array of 20 */
}

/* The step chain over step j (at s): its NOTE step (walking back over the TIEs), or 0 when j is a REST or empty */
static const uint8_t *chain(const uint8_t *s, uint8_t j)
{

    while (j && s[SLP_S_TIME] == SLP_ST_TIE) {
        j--;
        s -= SLP_STEP_LEN;
    }
    return s[SLP_S_TIME] == SLP_ST_NOTE && s[SLP_S_N] ? s : 0;
}

/* One half shape s (half h) as a tile: on a beat line b the first-cell shapes have their own tile (NT_BEAT) */
static uint8_t single(uint8_t h, uint8_t s, uint8_t b)
{
    if (b && START_I[s] != NONE)
        return NT_BEAT(h, b, START_I[s]);
    return h ? NT_BOT(s) : NT_TOP(s);
}

/* The tile of a cell of codes u (upper) and l (lower), on the line b (0 none, 1 a beat, 2 a bar, 3 the playhead) */
static uint8_t cell_tile(uint8_t u, uint8_t l, uint8_t b)
{
    if (!u && !l)
        return NT_E(b);
    if (b == 3)                               /* a note under the playhead: white (NS_RP), no line */
        b = 0;
    if (!l || (u && l == NH_ST))          /* a stub only into an empty half */
        return single(0, u, b);
    if (!u || u == NH_ST)
        return single(1, l, b);
    return NT_DUAL(body(u), body(l));     /* both halves: solid, the note under edit too (its name is above) */
}

/* The empty cells of the roll rows into c_rb: NT_E(0) in the style of the row by the pitch class of its lower half
 * (notes.h NS_R1..NS_R4) */
static void rstyles(void)
{
    uint8_t r, k = (uint8_t)((notes_lo + TOPP - 1) % 12), *d = c_rb;

    for (r = 0; r < ROWS; r++) {
        *d++ = NT_E(0);
        *d = NS_R4;
        if (k == 0)
            *d = NS_R1;
        if (k == 2)
            *d = NS_R2;
        if (k == 4)
            *d = NS_R3;
        d++;
        if (k < 2)
            k += 12;
        k -= 2;
    }
}

/* The codes of roll column c (not past the length) into col, every row (ported from graph_roll: each note a bar as
 * long as its step and TIEs, its force the fill, a SLIDE stub after the first note of a step; the note under edit
 * outlined over them). Returns the line of the column: 0 none, 1 a beat, 2 a bar (16 steps), 3 the playhead. */
static uint8_t codes(uint8_t *col, uint8_t c)
{
    uint8_t j, k, n, sm = (uint8_t)((1 << c_sh) - 1), cs, ce, f, l, cls;
    const uint8_t *s, *q;

    j = (uint8_t)(c_v0 + (c >> c_sh));
    cs = 0;                                   /* the first cell of step j, the last; set by if, as f below: */
    if (!(c & sm))                            /* flags from comparisons made zsdcc fail here (unbalanced stack, */
        cs = 1;                               /* gen.c 8745) */
    ce = 0;
    if ((c & sm) == sm)
        ce = 1;
    if (c_ok) {
        q = c_pat + ((uint16_t)j << 3) + ((uint16_t)j << 1);
        s = chain(q, j);
        if (s) {                              /* the notes over step j: first and last cells by the chain */
            f = 0;
            if (s == q && cs)
                f = 2;
            if (ce && (j + 1 >= c_len || q[SLP_STEP_LEN + SLP_S_TIME] != SLP_ST_TIE))
                f |= 1;
            n = s[SLP_S_N] > 4 ? 4 : s[SLP_S_N];
            for (k = 0; k < n; k++) {
                cls = 3;                      /* ACC; else by the level of note k: NORM GHOST SOFT HARD as */
                if (!(s[SLP_S_FLAGS] & SLP_SF_ACCENT)) {   /* F G S F (note_force of ui.c) */
                    cls = (s[SLP_S_LVL] >> (k << 1)) & 3;
                    if (cls == SLP_LV_HARD)
                        cls = 0;
                }
                put_note(col, s[SLP_S_NOTE + k], sh_of(cls, f));
            }
        }
        if (cs && j && q[SLP_S_TIME] != SLP_ST_TIE) {
            s = chain(q - SLP_STEP_LEN, (uint8_t)(j - 1));   /* the chain before ends here: its SLIDE stub */
            if (s && (s[SLP_S_FLAGS] & SLP_SF_SLIDE))
                put_note(col, s[SLP_S_NOTE], NH_ST);
        }
    }
    l = (uint8_t)(c_cur + c_cl - 1);          /* the last step of the note under edit */
    if (c_cur != NONE && j >= c_cur && j <= l) {
        f = 0;
        if (j == c_cur && cs)
            f = 2;
        if (j == l && ce)
            f |= 1;
        put_note(col, c_cp, sh_of(4, f));
    }
    if (c == c_ph)
        return 3;
    if (cs && !(j & 3))
        return (j & 15) ? 1 : 2;
    return 0;
}

/* Tile t into the ROWS cells (tile, style) at d */
static void tiles(uint8_t *d, uint8_t t)
{
    uint8_t r = ROWS;

    do {
        *d = t;
        d += 2;
    } while (--r);
}

/* Roll column c, every row: the codes as tiles in the styles of the rows (c_rb: the empty cells, and the rows
 * with a note, c_tr), the name of the note under edit over them; each cell written only if it changed */
static void column(uint8_t c)
{
    uint8_t col[ROWS], b[2 * ROWS], r, t, e, *d;

    WORK(cols);
    CELLS(ROWS);
    memcpy(b, c_rb, sizeof b);
    if (c >= c_ce) {                          /* past the length: black */
        for (d = b, r = ROWS; r; r--, d += 2) {
            d[0] = 0;
            d[1] = PAL_WHITE;
        }
    } else {
        memset(col, 0, ROWS);
        c_nt = 0;
        t = codes(col, c);
        if (t)                                /* c_rb holds NT_E(0) */
            tiles(b, NT_E(t));
        for (r = 0; r < c_nt; r++) {
            e = c_tr[r];
            d = b + 2 * e;
            e = col[e];
            d[0] = cell_tile(e >> 4, e & 0x0F, t);
            if (t == 3)
                d[1] = NS_RP;
        }
    }
    if (c_nr != NONE && c >= c_nx && c < c_nx + c_nw) {   /* the name of the note under edit */
        d = b + 2 * c_nr;
        d[0] = (uint8_t)(c_name[c - c_nx] - CH_SPACE);
        d[1] = PAL_WHITE;
    }
    scr_col_diff((uint8_t)(LN_ROLL_X + c), LN_ROLL_Y, b, ROWS);
}

/* Columns a..b - 1 into the mask m (a NONE: none) */
static void mark(uint8_t *m, uint8_t a, uint8_t b)
{
    if (a == NONE)
        return;
    if (b > LN_ROLL_W)
        b = LN_ROLL_W;
    for (; a < b; a++)
        m[a >> 3] |= (uint8_t)(1 << (a & 7));
}

/* The columns of the note under edit and of its name into the mask m */
static void cur_mark(uint8_t *m)
{
    if (c_cur != NONE)
        mark(m, jcell(c_cur), jcell(c_cur + c_cl > c_v0 + c_nv ? (uint8_t)(c_v0 + c_nv) : (uint8_t)(c_cur + c_cl)));
    if (c_nr != NONE)
        mark(m, c_nx, (uint8_t)(c_nx + c_nw));
}

/* The cap of the playhead over the roll */
static void cap(void)
{
    uint8_t t[LN_ROLL_W];

    memset(t, 0, sizeof t);
    if (c_ph != NONE)
        t[c_ph] = NT_CAP;
    scr_tiles_diff(LN_ROLL_X, LN_CAP_Y, t, LN_ROLL_W, PAL_WHITE);
}

/* The whole roll; the gutter (the C names) when the rows moved; the range and the zoom under it */
static void roll(uint8_t gutter)
{
    uint8_t r, p;
    char b[12], t[7];

    WORK(rolls);
    for (r = 0; r < LN_ROLL_W; r++)
        column(r);
    for (r = 0, p = (uint8_t)(notes_lo + TOPP - 1); gutter && r < ROWS; r++, p -= 2) {
        b[0] = 0;
        if (c_rb[2 * r + 1] == NS_R1)         /* a C row (rstyles) */
            cname(b, p);
        put(LN_GUTTER_X, (uint8_t)(LN_ROLL_Y + r), LN_ROLL_X - LN_GUTTER_X, 0, b, PAL_G3);
    }
    cap();
    num(b, c_v0 + 1, "-");
    cat(b, sh_int(t, c_len < c_v0 + c_nv ? c_len : c_v0 + c_nv));
    put(LN_ROLL_X, LN_RANGE_Y, 12, 0, b, PAL_G3);
    num(b, c_nv, "");
    strcpy(t, "ZOOM ");
    cat(t, b);
    put(LN_ROLL_X + LN_ROLL_W - 7, LN_RANGE_Y, 7, (uint8_t)(7 - strlen(t)), t, NS_G2);
}

/* ---- frames and boxes ---- */

/* Row y from x0, w cells: the tiles a, then b, then c at the end, in style pal */
static void hline(uint8_t x0, uint8_t y, uint8_t w, uint8_t a, uint8_t b, uint8_t c, uint8_t pal)
{
    uint8_t r[SCR_W];

    memset(r, b, w);
    r[0] = a;
    r[w - 1] = c;
    scr_tiles_diff(x0, y, r, w, pal);
}

/* The card box from (x0, y0) to (x1, y1) in style pal */
static void box(uint8_t x0, uint8_t y0, uint8_t x1, uint8_t y1, uint8_t pal)
{
    uint8_t y, w = (uint8_t)(x1 - x0 + 1);

    hline(x0, y0, w, NT_BOX, (uint8_t)(NT_BOX + 4), (uint8_t)(NT_BOX + 1), pal);
    hline(x0, y1, w, (uint8_t)(NT_BOX + 2), (uint8_t)(NT_BOX + 5), (uint8_t)(NT_BOX + 3), pal);
    for (y = y0 + 1; y < y1; y++) {
        vcell(x0, y, (uint8_t)(NT_BOX + 6), pal);
        vcell(x1, y, (uint8_t)(NT_BOX + 7), pal);
    }
}

/* The white frame round w x h cells from (x0, y0) (on), or what is there without it: the edge of the card box in
 * style e0 on its top row, e1 on its bottom row (NONE: blank) */
static void frame(uint8_t x0, uint8_t y0, uint8_t w, uint8_t h, uint8_t on, uint8_t e0, uint8_t e1)
{
    uint8_t y, y1 = (uint8_t)(y0 + h - 1);

    if (on) {
        hline(x0, y0, w, TL_FRAME_TL, TL_FRAME_T, TL_FRAME_TR, PAL_WHITE);
        hline(x0, y1, w, TL_FRAME_BL, TL_FRAME_B, TL_FRAME_BR, PAL_WHITE);
    } else {
        if (e0 == NONE)
            hline(x0, y0, w, 0, 0, 0, PAL_WHITE);
        else
            hline(x0, y0, w, (uint8_t)(NT_BOX + 4), (uint8_t)(NT_BOX + 4), (uint8_t)(NT_BOX + 4), e0);
        if (e1 == NONE)
            hline(x0, y1, w, 0, 0, 0, PAL_WHITE);
        else
            hline(x0, y1, w, (uint8_t)(NT_BOX + 5), (uint8_t)(NT_BOX + 5), (uint8_t)(NT_BOX + 5), e1);
    }
    for (y = y0 + 1; y < y1; y++) {
        vcell(x0, y, on ? TL_FRAME_L : 0, PAL_WHITE);
        vcell((uint8_t)(x0 + w - 1), y, on ? TL_FRAME_R : 0, PAL_WHITE);
    }
}

/* The frame of value k (NOTES 0..3 on the box edge, the sheet 4..9, PATTERN 10..13 on its box edge) */
static void vframe(uint8_t k, uint8_t on)
{
    if (k < 4)
        frame(LN_VAL_X(k), LN_BOX_Y0, LN_VAL_W, LN_VFRAME_Y1 - LN_BOX_Y0 + 1, on, PAL_G3, NONE);
    else if (k < NV_PLEN)
        frame(LN_SHEET_X, LN_SFRAME_Y(k - 4), LN_SHEET_W, 4, on, NONE, k == NV_DELETE ? PAL_G3 : NONE);
    else
        frame(LN_PVAL_X(k - NV_PLEN), LN_PBOX_Y0, LN_PVAL_W, LN_PFRAME_Y1 - LN_PBOX_Y0 + 1, on, NS_G2, NONE);
}

/* Where value k shows: its column and width, the row of its label (its value on the next) */
static void vpos(uint8_t k, uint8_t *x, uint8_t *y, uint8_t *w)
{
    if (k < 4) {
        *x = LN_VAL_X(k) + 1;
        *y = LN_LABEL_Y;
        *w = LN_VAL_W - 2;
    } else if (k < NV_PLEN) {
        *x = LN_SHEET_X + 1;
        *y = (uint8_t)(LN_SFRAME_Y(k - 4) + 1);
        *w = LN_SHEET_W - 2;
    } else {
        *x = (uint8_t)(LN_PVAL_X(k - NV_PLEN) + 1);
        *y = LN_PLABEL_Y;
        *w = LN_PVAL_W - 2;
    }
}

/* ---- the values ---- */

/* Value k as text into b (or a name), its unit into u. Each case returns at once: a string chosen by ?: into a
 * local made zsdcc store the high byte of its banked address (str / 256), which z80asm warns of */
static const char *vtext(const sl_view_t *v, uint8_t k, char *b, char *u)
{
    uint8_t n = v->vals[2] > 0;
    char t[7];

    *u = 0;
    if (!c_valid)
        return "";
    if (!n && k && k < 4)
        return "--";
    switch (k) {
    case 0:
        strcpy(u, "/");
        cat(u, sh_int(t, c_len));
        return num(b, v->vals[0] + 1, "");
    case 1:                               /* the name, then note k of the chord of n */
        strcpy(u, " ");
        cat(u, sh_int(t, v->vals[1] + 1));
        cat(u, "/");
        cat(u, sh_int(t, v->vals[2]));
        return v->txt[0];
    case 2:
        strcpy(u, " STEP");
        return num(b, v->vals[4], "");
    case 3:
        return FORCE_N[clamp(v->vals[5], 0, 4)];
    case 4:
        if (v->vals[6])
            return "ON";
        return "OFF";
    case 5:                               /* signed */
        b[0] = 43;
        b[1] = 0;
        if (v->vals[7] <= 0)
            b[0] = 0;
        return cat(b, sh_int(t, v->vals[7]));
    case 6:
        return FILL_N[clamp(v->vals[8], 0, 2)];
    case NV_MOVE:
        return "< >";
    case NV_COPY:
    case NV_DELETE:
        return "--";
    case NV_PLEN:
        return num(b, v->vals[9], "");
    case NV_PLEN + 1:
        return v->txt[1];
    case NV_PLEN + 2:
        strcpy(u, "%");
        return num(b, v->vals[11], "");
    default:                              /* GATE 1..127 as a percentage */
        strcpy(u, "%");
        return num(b, (int16_t)((clamp(v->vals[12], 0, 127) * 100 + 63) / 127), "");   /* 16 bits: 12,763 */
    }
}

static void values(const sl_view_t *v)
{
    uint8_t k, x, y, w;
    char b[12], u[12];
    const char *s;

    for (k = 0; k < NV_N; k++) {
        vpos(k, &x, &y, &w);
        s = vtext(v, k, b, u);
        vput(x, (uint8_t)(y + 1), w, s, k == c_fsel ? PAL_WHITE : PAL_G4, u);
    }
}

/* ---- the status bar and the footer ---- */

/* The bar, or the message over it; only while the screen shows */
static void bar(void)
{
    const sl_view_t *v = cv;
    uint8_t r[LC_BPM_X], sel = v ? v->sel & 3 : 0;
    char b[8];

    if (!c_shown)
        return;
    if (help_t || status_msg) {
        put(0, LC_BAR_Y, SCR_W, 1, help_t ? help_msg : status_msg, PAL_WHITE);
        return;
    }
    memset(r, 0, sizeof r);
    if (v) {
        r[0] = (uint8_t)(NT_PLAY + ((v->flags & SLS_F_PLAYING) ? 0 : 2));
        r[1] = (uint8_t)(r[0] + 1);
    }
    scr_tiles_diff(0, LC_BAR_Y, r, LC_BPM_X, PAL_WHITE);
    put(LC_BPM_X, LC_BAR_Y, 4, 0, "BPM", PAL_G4);
    put(LC_BPM_X + 4, LC_BAR_Y, LC_OCT_X - LC_BPM_X - 4, 0, v ? sh_int(b, v->bpm) : "", PAL_G4);
    put(LC_OCT_X, LC_BAR_Y, 4, 0, "OCT", PAL_G3);
    put(LC_OCT_X + 4, LC_BAR_Y, LC_TRACK_X - LC_OCT_X - 4, 0, sh_int(b, (int16_t)((int16_t)kbd_base - OCT0) / 12),
        PAL_G4);
    put(LC_TRACK_X, LC_BAR_Y, LC_TTILE_X - LC_TRACK_X, 0, "TRACK", PAL_G3);
    b[0] = (char)(CH_1 + sel);
    b[1] = 0;
    put(LC_TTILE_X, LC_BAR_Y, LC_TTILE_W, 1, v ? b : "", NS_INV);
    put(LC_TTILE_X + LC_TTILE_W, LC_BAR_Y, SCR_W - LC_TTILE_X - LC_TTILE_W, LC_BUTTON_X - LC_TTILE_X - LC_TTILE_W,
        "SEQ", PAL_WHITE);
}

void notes_help(const char *msg)
{
    help_msg = msg;
    help_t = msg ? NOTES_HELP_FRAMES : 0;
    bar();
}

void notes_status(const char *msg)
{
    status_msg = msg;
    bar();
}

/* Step j as a bar: 0 past the length, 1 an empty step (a dot), 2 a step with a note */
static uint8_t bar_of(uint8_t j)
{
    if (j >= c_flen)
        return 0;
    return ((c_occ[j >> 3] >> (j & 7)) & 1) + 1;
}

/* Footer step j: blank beyond the length, white where it plays */
static void fstep(uint8_t j)
{
    uint8_t t = TL_STEP_ON, pal = PAL_WHITE, b = bar_of(j);

    if (!b)
        t = 0;
    else if (j != c_pos) {
        pal = PAL_T(c_trk);
        if (b == 1)
            t = TL_STEP_OFF;
    }
    vcell(LC_FSTEP_X(j), LC_FSTEP_Y, t, pal);
}

/* PATTERN: the steps as bars, two a cell (a bar a step with a note, a dot an empty one) */
static void bars(void)
{
    uint8_t up[32], lo[32], i, l, r;

    for (i = 0; i < 32; i++) {
        l = bar_of((uint8_t)(2 * i));
        r = bar_of((uint8_t)(2 * i + 1));
        up[i] = (uint8_t)((l == 2) | ((r == 2) << 1));
        up[i] = up[i] ? (uint8_t)(NT_BAR_UP + up[i] - 1) : 0;
        lo[i] = (l | r) ? (uint8_t)(NT_BAR_LO + 3 * l + r - 1) : 0;
    }
    scr_tiles_diff(LN_BARS_X, LN_PLABEL_Y, up, 32, PAL_T(c_trk));
    scr_tiles_diff(LN_BARS_X, LN_PVALUE_Y, lo, 32, PAL_T(c_trk));
}

static void bars_head(void)
{
    uint8_t m[32];

    memset(m, 0, sizeof m);
    if (c_pos != NONE)
        m[c_pos >> 1] = (uint8_t)(NT_BAR_PH + (c_pos & 1));
    scr_tiles_diff(LN_BARS_X, LN_PFRAME_Y1, m, 32, PAL_WHITE);
}

static void foot_text(const sl_view_t *v)
{
    const sl_track_t *t = &v->trk[c_trk];
    const char *e = c_trk == SLC_DRUMS ? "DRUM" : nm_engine(t->engine);
    uint8_t n;

    if (!e)
        e = "";
    n = (uint8_t)(strlen(e) + 1);
    put(LC_FENGINE_X, LC_FTEXT_Y, n, 0, e, PAL_WHITE);
    put(LC_FENGINE_X + n, LC_FTEXT_Y, LC_FPAGE_X - LC_FENGINE_X - n, 0, nm_sound(c_trk, t->sound), PAL_G4);
}

/* ---- the screen ---- */

/* The table of the screen (the rule of vals.h), passed down as steps.c does */
static void use(vals_t *vl, const val_t *t, uint8_t n)
{
    if (vl->tab != t || vl->n != n)
        vals_set(vl, t, n);
}

/* The switch to the screen (as steps.c draw_full, O1): the clear, the styles for track k, then what never changes */
static void draw_full(uint8_t k)
{
    uint8_t i, x, y, w;

    WORK(fulls);
    scr_fill(0, 0, SCR_W, SCR_H, CH_SPACE, PAL_WHITE);
    styles(k);
    c_trk = k;
    c_shown = 1;
    art();
    scr_tfill(0, LC_RULE_Y, SCR_W, 1, TL_RULE, PAL_WHITE);
    scr_tfill(0, LC_FRULE_Y, SCR_W, 1, TL_RULE, PAL_WHITE);
    box(0, LN_BOX_Y0, SCR_W - 1, LN_BOX_Y1, PAL_G3);
    box(0, LN_PBOX_Y0, SCR_W - 1, LN_PBOX_Y1, NS_G2);
    scr_text(LN_TITLE_X, LN_LABEL_Y, "NOTES", PAL_WHITE);
    scr_text(LN_TITLE_X, LN_PLABEL_Y, "PATTERN", PAL_G3);
    scr_tfill(LN_SRULE_X, LN_CAP_Y, 1, LN_BOX_Y1 - LN_CAP_Y, NT_VRULE, PAL_WHITE);
    for (i = 0; i < NV_N; i++) {
        vpos(i, &x, &y, &w);
        put(x, y, w, 0, LABEL[i], i < 4 ? PAL_T(i) : i < NV_PLEN ? PAL_G3 : PAL_T(i - NV_PLEN));
    }
    c_fsel = c_card = c_oct = c_ok = c_valid = NONE;
    c_cur = c_pos = c_ph = NONE;
    c_len = c_flen = 0;
    bar();
}

void notes_leave(void)
{
    scr_fill(0, 0, SCR_W, SCR_H, CH_SPACE, PAL_WHITE);
    scr_styles(scr_styles_m2);
    c_shown = 0;
    c_trk = NONE;
}

void notes_draw(const sl_view_t *v, vals_t *vl, sl_diff_t diff, uint8_t full, uint8_t ok)
{
    uint8_t sel, len, valid, cur = NONE, cp, cl = 1, named = 0, nv, sh, v0, lo, pos, ph, r, i, k, m[LN_ROLL_W / 8];
    int8_t oct;

    use(vl, V_NOTES, NV_N);
    cv = v;
    if (full) {
        draw_full(v ? v->sel & 3 : 0);    /* no state yet: the colours of track 1 */
        diff = SLD_ALL;
    }
    if (help_t && !--help_t)
        bar();
    if (vl->sel != c_fsel) {              /* the frame, the card of the footer */
        if (c_fsel != NONE)
            vframe(c_fsel, 0);
        vframe(vl->sel, 1);
        c_fsel = vl->sel;
        if ((vl->sel >= NV_PLEN) != c_card) {
            c_card = vl->sel >= NV_PLEN;
            put(LC_FPAGE_X, LC_FTEXT_Y, SCR_W - LC_FPAGE_X, 0, c_card ? "SEQ  2 PAGES  PATTERN" : "SEQ  2 PAGES  NOTES",
                PAL_G3);
        }
        diff |= SLD_VALS;
    }
    if (!v)
        return;
    sel = v->sel & 3;
    if (sel != c_trk) {
        c_trk = sel;
        styles(sel);
        diff = SLD_ALL;
    }
    oct = (int8_t)(((int16_t)kbd_base - OCT0) / 12);
    if ((diff & (SLD_HEAD | SLD_TRK(sel))) || (uint8_t)oct != c_oct) {
        c_oct = (uint8_t)oct;
        bar();
    }
    /* what the roll shows: the copy, the length, the note under edit, the steps across and the rows */
    len = (uint8_t)clamp(v->trk[sel].slen, 1, SLP_NSTEP);
    valid = v->view == SLV_NOTES && sel != SLC_DRUMS;
    ok = sel != SLC_DRUMS && ((ok >> sel) & 1);
    c_pat = PAT(sel) + SLP_STEPS;
    c_name = v->txt[0];
    cp = ok && PAT(sel)[SLP_LASTNOTE] && PAT(sel)[SLP_LASTNOTE] < 128 ? PAT(sel)[SLP_LASTNOTE] : 60;
    if (valid) {
        cur = (uint8_t)clamp(v->vals[0], 0, len - 1);
        if (v->vals[2] > 0) {
            cp = (uint8_t)clamp(v->vals[3], 1, 127);
            cl = (uint8_t)clamp(v->vals[4], 1, len - cur);
            named = 1;
        }
    }
    for (nv = (uint8_t)(64 >> (notes_zoom & 3)), sh = 1; sh < len; sh <<= 1)   /* graph_roll: nv at most len */
        ;
    if (nv > sh)
        nv = sh;
    for (sh = 0; (uint8_t)(nv << sh) < LN_ROLL_W; sh++)
        ;
    v0 = cur == NONE ? 0 : (uint8_t)(cur & (uint8_t)~(nv - 1));
    lo = notes_lo;
    if (c_cur == NONE) {                  /* nothing under edit yet: the view rounded on the pitch. On the switch */
        lo = (uint8_t)(clamp((int16_t)cp - (LN_ROLL_H - 1), 0, LOMAX) & ~1);   /* the state is of the old view: */
    } else if (cur != NONE) {             /* cp is the last note then, which the cursor usually shows once the */
        if (cp < lo)                      /* NOTES view applies, so the roll is not drawn twice */
            lo = (uint8_t)(cp & ~1);
        else if (cp > lo + TOPP)
            lo = (uint8_t)((cp - TOPP + 1) & ~1);
        if (lo > LOMAX)
            lo = LOMAX;
    }
    pos = NONE;
    if ((v->flags & SLS_F_PLAYING) && v->trk[sel].pos >= 0 && (int16_t)v->trk[sel].pos < (int16_t)len)
        pos = (uint8_t)v->trk[sel].pos;
    ph = pos != NONE && pos >= v0 && pos < v0 + nv ? (uint8_t)((pos - v0) << sh) : NONE;
    if (valid != c_valid) {
        c_valid = valid;
        diff |= SLD_VALS;
    }
    if (full || ok != c_ok || len != c_len || (diff & SLD_PAT(sel)) || lo != notes_lo || nv != c_nv || v0 != c_v0) {
        r = full || lo != notes_lo;
        c_ok = ok;
        c_len = len;
        c_nv = nv;
        c_sh = sh;
        c_v0 = v0;
        c_cur = cur;
        c_cp = cp;
        c_cl = cl;
        c_named = named;
        c_ph = ph;
        notes_lo = lo;
        c_ce = jcell(len < v0 + nv ? len : (uint8_t)(v0 + nv));
        rstyles();
        name_at();
        roll(r);
    } else {
        memset(m, 0, sizeof m);
        if (cur != c_cur || cp != c_cp || cl != c_cl || named != c_named) {   /* the cells of the two notes */
            cur_mark(m);
            c_cur = cur;
            c_cp = cp;
            c_cl = cl;
            c_named = named;
            name_at();
            cur_mark(m);
        }
        if (ph != c_ph) {                 /* the playhead: two columns and the cap */
            mark(m, c_ph, (uint8_t)(c_ph + 1));
            mark(m, ph, (uint8_t)(ph + 1));
            c_ph = ph;
            cap();
        }
        for (i = 0; i < LN_ROLL_W / 8; i++)
            for (k = m[i], r = (uint8_t)(i << 3); k; k >>= 1, r++)
                if (k & 1)
                    column(r);
    }
    /* PATTERN bars and the footer steps */
    if (len != c_flen || (diff & SLD_STEPS(sel)) || memcmp(c_occ, v->trk[sel].occ, sizeof c_occ) ||
        (diff & SLD_TRK(sel))) {
        c_flen = len;
        c_pos = pos;
        memcpy(c_occ, v->trk[sel].occ, sizeof c_occ);
        bars();
        bars_head();
        for (r = 0; r < SLP_NSTEP; r++)
            fstep(r);
    } else if (pos != c_pos) {
        r = c_pos;
        c_pos = pos;
        bars_head();
        if (r != NONE)
            fstep(r);
        if (pos != NONE)
            fstep(pos);
    }
    if (diff & SLD_TRK(sel))
        foot_text(v);
    if (diff & SLD_VALS)
        values(v);
}

/* ---- the keys ---- */

void notes_open(void)
{
    app_screen = SCREEN_NOTES;
    notes_zoom = 0;
    notes_arm = 0;
    help_t = 0;
}

uint8_t notes_key(act_t a, vals_t *vl, uint8_t track, notes_send_t send)
{
    uint8_t b[5] = { 0, SLC_MODE_ADD, 0, 0, 0 }, k;

    use(vl, V_NOTES, NV_N);
    k = vl->sel;
    if (notes_arm && !(a.k == ACT_DIAL_CHANGE && a.arg > 0 && k == notes_arm))
        notes_arm = 0;                    /* any other key disarms */
    switch (a.k) {
    case ACT_DIAL_PREV:
    case ACT_DIAL_NEXT:
        vals_walk(vl, a.k == ACT_DIAL_PREV ? -1 : 1);
        return 1;
    case ACT_DIAL_CHANGE:
        if (k == NV_MOVE) {               /* one step each key, by the sign (SLE_N_MOVE takes -1 or 1 only) */
            vals_flush(vl, track, send);
            b[0] = SLE_N_MOVE;
            b[2] = b[3] = a.arg < 0 ? 0xFF : 0;
            b[2] |= 1;
            send(SLC_EDIT, b);
        } else if (k == NV_COPY || k == NV_DELETE) {
            if (a.arg > 0 && notes_arm == k) {
                notes_arm = 0;
                vals_flush(vl, track, send);
                b[0] = k == NV_COPY ? SLE_N_COPY : SLE_N_DELETE;
                send(SLC_EDIT, b);
                notes_help(0);
            } else if (a.arg > 0) {       /* SLOOP GO values: AGAIN first (ui_say) */
                notes_arm = k;
                notes_help(k == NV_COPY ? "AGAIN: COPY" : "AGAIN: DELETE");
            }
        } else {
            vals_step(vl, a.arg, track, send);
        }
        return 1;
    case ACT_SOUND:                       /* comma, full stop: the zoom out, in */
        k = (uint8_t)(notes_zoom + (a.arg > 0 ? 1 : -1));
        if (k < 4)
            notes_zoom = k;
        return 1;
    case ACT_PAGES:
        if (a.arg != LET_S)
            return 0;
        if (vl->sel < NV_PLEN)
            vl->sel = NV_PLEN;
        else
            notes_help("NOT YET");        /* SONG: milestone 4 */
        return 1;
    case ACT_HOME:
        app_screen = SCREEN_TRACKS;
        return 1;
    default:
        return 0;
    }
}

/* ---- its row of screen_tab (screens.h) ---- */

void notes_tab_draw(const sl_view_t *v, sl_diff_t diff, uint8_t full)
{
    notes_draw(v, &app_vals, diff, full, app_link.pat_ok);
}

uint8_t notes_tab_key(act_t a, uint8_t rep)
{
    use(&app_vals, V_NOTES, NV_N);
    if (rep && a.k == ACT_DIAL_CHANGE && (app_vals.sel == NV_COPY || app_vals.sel == NV_DELETE))
        return 1;                         /* an auto-repeat neither arms nor acts */
    return notes_key(a, &app_vals, kbd_track, app_link.send);
}
