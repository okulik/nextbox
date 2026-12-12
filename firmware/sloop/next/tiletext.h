/* SPDX-License-Identifier: GPL-3.0-only */
/* tiletext: the line buffer, the text and the tile definitions of the screens drawn from a page image, pages.c (the
 * page screens, bank 33) and home.c (HOME and ABOUT, bank 34). A static header: banks never call each other, so each
 * of those files has its own copy of these functions, from this one source (as theme.h). Include it after the codeseg
 * and constseg pragmas of the file, so the code goes to its bank. The labels of the assembly are local to each module.
 *
 * Each part of a screen is made a row at a time in a line buffer (tile and style a cell) and written with row_diff,
 * so only the cells whose tile or style changed are written. The text has three scales: SC_S the app font, SC_M the
 * app font twice as tall (two tiles a character, its top and its bottom half), SC_B unscii at 4 x on 15 quadrant
 * tiles (2 x 2 glyph pixels a cell). The file that includes it defines first:
 *   S         its variables, with uint8_t x, pal: where emit puts the next cell, in which style;
 *   L         the line buffer, 2 x SCR_W bytes;
 *   TT_QUAD   the tile before the 15 quadrant tiles (+ q, q = 1..15; q = 0 is tile 0, the space), only where big
 *             text is drawn (home.c; without it SC_B is not built);
 *   TT_TALL(c) the top tile of the medium glyph of character c + 32 (c = 1..95), 0 when it has none (the bottom tile
 *             is the next one).
 * Portable C: on the host row_diff is scr_row_diff of tests/scr_host.c. No apostrophes in this file (z88dk pragma
 * pre-pass). */
#ifndef SLOOP_TILETEXT_H
#define SLOOP_TILETEXT_H
#include <stdint.h>
#include <string.h>
#include "scr.h"

#define SC_S  0                   /* small: the app font, 1 x 1 cells a character */
#define SC_M  1                   /* medium: the app font twice as tall, 1 x 2 */
#define SC_B  2                   /* big: unscii at 4 x on the quadrant tiles, 4 x 4 */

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

/* Cells x .. x + w - 1 of the line: spaces in PAL_WHITE (0: the bytes all 0, a memset) */
typedef char tt_white0[PAL_WHITE == 0 ? 1 : -1];
static void blank(uint8_t x, uint8_t w)
{
    memset(L + 2 * x, 0, 2 * (uint16_t)w);
}

/* n cells from (x, y) across, cell i tile c[2i] in text style c[2i + 1], each written only if it differs from what
 * it shows: scr_col_diff (scr.c) across, here as only the banks of these screens call it (no resident bytes). The
 * cell of (x, y) is the tilemap at 0x4000 in bank 5 + (80 y + x) 2, its tile then its attribute (style 16). */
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
ttrd_loop:
    ld a, (de)
    cp (hl)
    jr z, ttrd_t
    ld (hl), a
ttrd_t:
    inc hl
    inc de
    ld a, (de)
    add a, a
    add a, a
    add a, a
    add a, a
    cp (hl)
    jr z, ttrd_a
    ld (hl), a
ttrd_a:
    inc hl
    inc de
    djnz ttrd_loop
    ret
    __endasm;
}
#else
#define row_diff scr_row_diff     /* the host screen (tests/scr_host.h) */
void scr_row_diff(uint8_t x, uint8_t y, const uint8_t *c, uint8_t n);
#endif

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
    jr z, ttdr_once
    ld a, 0x55
ttdr_once:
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
ttdr_row:
    push af
    ld a, (de)
    push de
    ld d, a
    ld e, 4
ttdr_pair:
    xor a
    sla d
    jr nc, ttdr_l
    or b
ttdr_l:
    sla d
    jr nc, ttdr_r
    or c
ttdr_r:
    ld (hl), a
    inc hl
    dec e
    jr nz, ttdr_pair
    pop de
    pop af                    ; a = the rows left
    ex (sp), hl               ; h = the row pattern
    rlc h
    ex (sp), hl
    jr nc, ttdr_same
    inc de
ttdr_same:
    dec a
    jr nz, ttdr_row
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


/* ---- text ---- */

/* The length of the text in a field of n bytes (NUL padded, no NUL when full) */
static uint8_t flen(const uint8_t *s, uint8_t n)
{
    uint8_t i = 0;

    while (i < n && s[i])
        i++;
    return i;
}

/* Row r of the n characters of s at scale sc, at the pen (cut at the edge of the screen). Medium: the tall pair,
 * TT_TALL (a character without one: the app font on the lower row). Big: each cell is 2 x 2 pixels of the glyph, one
 * of the quadrant tiles, the empty one the space. Through pointers and a loop for each scale: a call a cell was most
 * of a full draw. A character outside 32..127 is a space. */
static void text(const uint8_t *s, uint8_t n, uint8_t sc, uint8_t r)
{
    uint8_t *d = L + 2 * S.x;
#ifdef TT_QUAD
    const uint8_t *g;
    uint8_t a, b;
#endif
    uint8_t c, k, pal = S.pal;

    if (S.x >= SCR_W)
        return;
    k = (uint8_t)(SCR_W - S.x);
#ifdef TT_QUAD
    if (sc == SC_B) {
        k = (uint8_t)(k >> 2);
        if (n > k)
            n = k;
        S.x = (uint8_t)(S.x + (uint8_t)(n << 2));
        for (; n; n--) {
            c = *s++;
            if (c < 32 || c > 127)
                c = 32;
            g = scr_font8(c) + 2 * r;
            a = g[0];
            b = g[1];
            for (k = 4; k; k--) {
                c = (uint8_t)(((a >> 4) & 0x0C) | (b >> 6));
                *d++ = c ? (uint8_t)(TT_QUAD + c) : 0;
                *d++ = pal;
                a = (uint8_t)(a << 2);
                b = (uint8_t)(b << 2);
            }
        }
        return;
    }
#endif
    if (n > k)
        n = k;
    S.x = (uint8_t)(S.x + n);
    if (sc == SC_M) {
        for (; n; n--) {
            c = (uint8_t)(*s++ - 32);
            if (c > 95)
                c = 0;
            if (c) {
                k = TT_TALL(c);
                c = k ? (uint8_t)(k + r) : r ? c : 0;
            }
            *d++ = c;
            *d++ = pal;
        }
        return;
    }
    for (; n; n--) {
        c = (uint8_t)(*s++ - 32);
        if (c > 95)
            c = 0;
        *d++ = c;
        *d++ = pal;
    }
}

/* s, a NUL ended string, at most n characters */
static void str(const char *s, uint8_t n)
{
    text((const uint8_t *)s, flen((const uint8_t *)s, n), SC_S, 0);
}

#endif
