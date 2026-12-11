/* SPDX-License-Identifier: GPL-3.0-only */
/* scr on the Next: see scr.h and docs/next-memory.md. No apostrophes in this file (z88dk pragma pre-pass).
 *
 * Bank 5 (MMU slots 2 and 3, as the NEX loader leaves them): the tilemap at 0x4000 (80 x 32 x 2 bytes, tile then
 * attribute), the tile definitions at 0x6000 (256 tiles x 32 bytes, 4 bits per pixel, the left pixel in the high
 * nibble). The ULA screen and the ROM system variables lived there; the ULA is off and the ROM is not called after
 * kbd_start. The mailbox is in MMU slot 1 (the Makefile builds with -DMB_SLOT=1), so slot 3 stays bank 5.
 *
 * NextRegs are written with the NEXTREG instruction (ZXN_NEXTREGA) and read with nr_read: the keyboard ISR uses
 * the port pair 0x243B/0x253B (see kbd.h). */
#include <arch/zxn.h>
#include <stdint.h>
#include <string.h>
#include "scr.h"
#include "kbd.h"
#include "sloop_font8.h"

#define TMAP ((uint8_t *)0x4000)
#define TDEF ((uint8_t *)0x6000)

#define NR_CLIP_TILEMAP 0x1B
#define NR_CLIP_CTRL    0x1C
#define NR_TM_XMSB      0x2F
#define NR_TM_XLSB      0x30
#define NR_TM_Y         0x31
#define NR_PAL_INDEX    0x40
#define NR_PAL_CTRL     0x43
#define NR_PAL_VALUE9   0x44
#define NR_FALLBACK     0x4A
#define NR_TM_TRANSP    0x4C
#define NR_ULA_CTRL     0x68
#define NR_TM_CTRL      0x6B
#define NR_TM_ATTR      0x6C
#define NR_TM_BASE      0x6E
#define NR_TM_DEFS      0x6F

#define PAL_CTRL_TM1    0x30      /* write the first tilemap palette, auto-increment; all layers on their first */
#define ULA_OFF         0x80      /* NR 0x68 bit 7 */
#define TM_ON_80X32     0xC0      /* NR 0x6B: on, 80 x 32, attributes, first palette, 4-bit tiles, 256 tiles */
#define TM_BASE_OFF     0x00      /* tilemap at bank 5 + 0x0000 (0x4000) */
#define TM_DEFS_OFF     0x20      /* definitions at bank 5 + 0x2000 (0x6000) */

const scr_style_t scr_styles_m2[16] = SCR_STYLES_M2_INIT;

/* The top-left quarter ring: the eighth (1..8, from the left end to the top end) each pixel belongs to, 0 = none */
static const uint8_t RING[64] = {
    0, 0, 0, 0, 0, 7, 7, 8,
    0, 0, 0, 5, 6, 7, 7, 8,
    0, 0, 5, 5, 6, 6, 7, 8,
    0, 4, 4, 5, 5, 6, 7, 8,
    0, 3, 3, 4, 5, 0, 0, 0,
    2, 2, 3, 3, 0, 0, 0, 0,
    2, 2, 2, 2, 0, 0, 0, 0,
    1, 1, 1, 1, 0, 0, 0, 0,
};

static const uint8_t PAIR[4] = { 0x00, 0x01, 0x10, 0x11 };   /* 2 font bits to 2 pixels of index 1 */

static void pal_write(uint16_t c)
{
    ZXN_NEXTREGA(NR_PAL_VALUE9, (uint8_t)(c >> 1));          /* RRRGGGBB */
    ZXN_NEXTREGA(NR_PAL_VALUE9, (uint8_t)(c & 1));           /* the low blue bit; the index moves on */
}

void scr_styles(const scr_style_t *t)
{
    uint8_t n, i;

    ZXN_NEXTREG(NR_PAL_CTRL, PAL_CTRL_TM1);
    ZXN_NEXTREG(NR_PAL_INDEX, 0);
    for (n = 0; n < 16; n++, t++) {
        pal_write(t->bg);
        pal_write(t->ink);
        pal_write(C_BLACK);
        pal_write(C_WHITE);
        pal_write(C_RED);
        pal_write(C_G1);
        pal_write(C_G2);
        pal_write(C_G3);
        pal_write(C_G4);
        pal_write(t->full);
        pal_write(t->mid);
        pal_write(t->dim);
        for (i = 12; i < 16; i++)
            pal_write(C_BLACK);
    }
}

void scr_glyphs(uint8_t first_tile, const uint8_t *glyphs, uint8_t n)
{
    uint8_t *d = TDEF + (uint16_t)first_tile * 32;
    uint8_t r, b;
    uint16_t k = (uint16_t)SCR_GLYPHS_FIT(first_tile, n) * 8;   /* never past tile 255 (0x7FFF) */

    while (k--) {
        b = *glyphs++;
        for (r = 0; r < 4; r++) {
            *d++ = PAIR[b >> 6];
            b <<= 2;
        }
    }
}

void scr_font(void)
{
    scr_glyphs(0, sl_font8[0], 96);
}

uint8_t *scr_tiledef(uint8_t tile)
{
    return TDEF + (uint16_t)tile * 32;
}

const uint8_t *scr_font8(uint8_t ch)
{
    return sl_font8[(ch < 32 || ch > 127) ? 0 : ch - 32];
}

void scr_glyph_art(uint8_t tile, uint8_t ch, uint8_t ink, uint8_t bg)
{
    const uint8_t *g = scr_font8(ch);
    uint8_t *d = scr_tiledef(tile);
    uint8_t r, i, b;

    for (r = 0; r < 8; r++) {
        b = *g++;
        for (i = 0; i < 4; i++) {
            *d++ = (uint8_t)(((b & 0x80) ? ink : bg) << 4 | ((b & 0x40) ? ink : bg));
            b <<= 2;
        }
    }
}

/* Row r (0..15) of the large glyph is glyph row r / 2; each glyph pixel is two pixels across, one byte. The left
 * tiles take glyph columns 0..3, the right ones 4..7. */
void scr_glyph_big(uint8_t tile, uint8_t ch, uint8_t ink, uint8_t bg)
{
    const uint8_t *g = scr_font8(ch);
    uint8_t *d = scr_tiledef(tile), *p;
    uint8_t r, i, b, ii = (uint8_t)(ink << 4 | ink), bb = (uint8_t)(bg << 4 | bg);

    for (r = 0; r < 16; r++) {
        b = g[r >> 1];
        p = d + ((r & 8) ? 64 : 0) + (r & 7) * 4;
        for (i = 0; i < 4; i++) {
            p[i] = (b & 0x80) ? ii : bb;
            p[32 + i] = (b & 0x08) ? ii : bb;
            b <<= 1;
        }
    }
}

/* Colour index c in the pixels x0..x1, y0..y1 (inclusive) of a tile */
static void rect(uint8_t tile, uint8_t x0, uint8_t y0, uint8_t x1, uint8_t y1, uint8_t c)
{
    uint8_t *t = TDEF + (uint16_t)tile * 32;
    uint8_t x, y, *p;

    for (y = y0; y <= y1; y++)
        for (x = x0; x <= x1; x++) {
            p = t + y * 4 + (x >> 1);
            *p = (x & 1) ? (*p & 0xF0) | c : (*p & 0x0F) | (uint8_t)(c << 4);
        }
}

static void def_art(void)
{
    uint8_t k, i, c;

    memset(TDEF + TL_FIRST * 32, 0, (256 - TL_FIRST) * 32);
    rect(TL_BLOCK, 0, 0, 7, 7, ART_INK);
    rect(TL_HALF_LOW, 0, 4, 7, 7, ART_INK);
    /* a step cell is 6 x 11 pixels over two rows: rows 3..7 of the upper tile, 0..5 of the lower */
    rect(TL_STEP_ON, 0, 3, 5, 7, ART_FULL);
    rect(TL_STEP_MID, 0, 3, 5, 7, ART_MID);
    rect(TL_STEP_OFF, 0, 3, 5, 7, ART_G1);
    rect(TL_STEP_G3, 0, 3, 5, 7, ART_G3);
    rect(TL_STEP_ON_LO, 0, 0, 5, 5, ART_FULL);
    rect(TL_STEP_MID_LO, 0, 0, 5, 5, ART_MID);
    rect(TL_STEP_OFF_LO, 0, 0, 5, 5, ART_G1);
    rect(TL_STEP_G3_LO, 0, 0, 5, 5, ART_G3);
    rect(TL_PLAYHEAD, 0, 0, 5, 1, ART_WHITE);
    for (k = 0; k < 9; k++)                      /* TL_RING_0..TL_RING_7, then TL_RING_OFF */
        for (i = 0; i < 64; i++)
            if (RING[i]) {
                c = (k < 8 && RING[i] <= k + 1) ? ART_FULL : ART_DIM;
                rect(TL_RING_0 + k, i & 7, i >> 3, i & 7, i >> 3, c);
            }
    rect(TL_FRAME_TL, 0, 0, 7, 0, ART_WHITE);
    rect(TL_FRAME_TL, 0, 0, 1, 7, ART_WHITE);
    rect(TL_FRAME_TR, 0, 0, 7, 0, ART_WHITE);
    rect(TL_FRAME_TR, 6, 0, 7, 7, ART_WHITE);
    rect(TL_FRAME_BL, 0, 7, 7, 7, ART_WHITE);
    rect(TL_FRAME_BL, 0, 0, 1, 7, ART_WHITE);
    rect(TL_FRAME_BR, 0, 7, 7, 7, ART_WHITE);
    rect(TL_FRAME_BR, 6, 0, 7, 7, ART_WHITE);
    rect(TL_FRAME_T, 0, 0, 7, 0, ART_WHITE);
    rect(TL_FRAME_B, 0, 7, 7, 7, ART_WHITE);
    rect(TL_FRAME_L, 0, 0, 1, 7, ART_WHITE);
    rect(TL_FRAME_R, 6, 0, 7, 7, ART_WHITE);
    rect(TL_BAR_ON, 0, 0, 7, 2, ART_FULL);
    rect(TL_BAR_OFF, 0, 0, 7, 2, ART_G1);
    rect(TL_BAR_G3, 0, 0, 7, 2, ART_G3);
    for (k = 1; k < 8; k++) {
        rect(TL_BAR_P(k), 0, 0, 7, 2, ART_G1);
        rect(TL_BAR_P(k), 0, 0, k - 1, 2, ART_FULL);
        rect(TL_BAR_G3_P(k), 0, 0, 7, 2, ART_G1);
        rect(TL_BAR_G3_P(k), 0, 0, k - 1, 2, ART_G3);
    }
    rect(TL_RULE, 0, 3, 7, 3, ART_G1);
    rect(TL_FRAME_RTL, 0, 3, 7, 3, ART_WHITE);
    rect(TL_FRAME_RTL, 0, 3, 1, 7, ART_WHITE);
    rect(TL_FRAME_RT, 0, 3, 7, 3, ART_WHITE);
    rect(TL_FRAME_RTR, 0, 3, 7, 3, ART_WHITE);
    rect(TL_FRAME_RTR, 6, 3, 7, 7, ART_WHITE);
    rect(TL_LIGHT_RED, 0, 2, 5, 6, ART_RED);
    rect(TL_LIGHT_OFF, 0, 2, 5, 6, ART_G2);
    rect(TL_LIGHT_WHITE, 0, 2, 5, 6, ART_WHITE);
    for (i = 0; i < 15; i++)
        rect(TL_SOLID + i, 0, 0, 7, 7, i);
}

void scr_init(void)
{
    ZXN_NEXTREG(NR_TM_CTRL, 0x00);               /* off while it is set up */
    ZXN_NEXTREGA(NR_ULA_CTRL, nr_read(NR_ULA_CTRL) | ULA_OFF);
    scr_styles(scr_styles_m2);
    scr_font();
    def_art();
    scr_fill(0, 0, SCR_W, SCR_H, CH_SPACE, PAL_WHITE);
    ZXN_NEXTREG(NR_TM_BASE, TM_BASE_OFF);
    ZXN_NEXTREG(NR_TM_DEFS, TM_DEFS_OFF);
    ZXN_NEXTREG(NR_TM_ATTR, 0x00);
    ZXN_NEXTREG(NR_TM_TRANSP, ART_TRANSPARENT);
    ZXN_NEXTREG(NR_FALLBACK, 0x00);              /* black where every layer is transparent */
    ZXN_NEXTREG(NR_TM_XMSB, 0);
    ZXN_NEXTREG(NR_TM_XLSB, 0);
    ZXN_NEXTREG(NR_TM_Y, 0);
    ZXN_NEXTREG(NR_CLIP_CTRL, 0x08);             /* reset the tilemap clip index, then the whole screen */
    ZXN_NEXTREG(NR_CLIP_TILEMAP, 0);
    ZXN_NEXTREG(NR_CLIP_TILEMAP, 159);
    ZXN_NEXTREG(NR_CLIP_TILEMAP, 0);
    ZXN_NEXTREG(NR_CLIP_TILEMAP, 255);
    ZXN_NEXTREG(NR_TM_CTRL, TM_ON_80X32);
}

/* Every cell goes through here: a cell outside 80 x 32 is ignored (row 32 and on would be the stack at 0x5400) */
void scr_tile(uint8_t x, uint8_t y, uint8_t tile, uint8_t pal)
{
    uint8_t *p;

    if (x >= SCR_W || y >= SCR_H)
        return;
    p = TMAP + ((uint16_t)y * SCR_W + x) * 2;
    p[0] = tile;
    p[1] = (uint8_t)(pal << 4);
}

void scr_put(uint8_t x, uint8_t y, uint8_t ch, uint8_t pal)
{
    scr_tile(x, y, (ch < 32 || ch > 127) ? 0 : (uint8_t)(ch - 32), pal);
}

/* scr_text and scr_fill write the tilemap directly (a call per cell was most of the time of a full screen), with
 * the same clipping as scr_tile */
void scr_text(uint8_t x, uint8_t y, const char *s, uint8_t pal)
{
    uint8_t *p, c, a = (uint8_t)(pal << 4);

    if (y >= SCR_H)
        return;
    p = TMAP + ((uint16_t)y * SCR_W + x) * 2;
    while ((c = (uint8_t)*s++) != 0 && x < SCR_W) {
        *p++ = (c < 32 || c > 127) ? 0 : (uint8_t)(c - 32);
        *p++ = a;
        x++;
    }
}

void scr_fill(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint8_t ch, uint8_t pal)
{
    scr_tfill(x, y, w, h, (ch < 32 || ch > 127) ? 0 : (uint8_t)(ch - 32), pal);
}

void scr_tiles(uint8_t x, uint8_t y, const uint8_t *tiles, uint8_t n, uint8_t pal)
{
    uint8_t *p, t, a = (uint8_t)(pal << 4);

    if (x >= SCR_W || y >= SCR_H)
        return;
    if (n > SCR_W - x)
        n = SCR_W - x;
    p = TMAP + ((uint16_t)y * SCR_W + x) * 2;
    for (; n; n--) {
        t = *tiles++;
        *p++ = t;
        *p++ = t ? a : 0;
    }
}

/* scr_tiles_diff and scr_col_diff in assembly (plan 3 task 14): zsdcc kept the pointers in the frame, about 34
 * instructions a cell; these take 60 to 80 T-states a cell. The arguments are on the stack (zsdcc, the caller
 * pops them): x, y, the pointer, n, then pal for scr_tiles_diff. The cell of (x, y) is TMAP + (80 y + x) 2. */
void scr_tiles_diff(uint8_t x, uint8_t y, const uint8_t *tiles, uint8_t n, uint8_t pal) __naked
{
    (void)x;
    (void)y;
    (void)tiles;
    (void)n;
    (void)pal;
    __asm
    ld hl, 7
    add hl, sp
    ld a, (hl)
    add a, a
    add a, a
    add a, a
    add a, a
    push af
    dec hl
    ld b, (hl)
    dec hl
    ld d, (hl)
    dec hl
    ld e, (hl)
    dec hl
    ld a, (hl)
    dec hl
    ld c, (hl)
    call scr_cell
    pop af
    ld c, a
    ld a, b
    or a
    ret z
scr_td_loop:
    ld a, (de)
    cp (hl)
    jr z, scr_td_t
    ld (hl), a
scr_td_t:
    inc hl
    ld a, c
    cp (hl)
    jr z, scr_td_a
    ld (hl), a
scr_td_a:
    inc hl
    inc de
    djnz scr_td_loop
    ret
    ; HL = TMAP + (80 A + C) 2, keeps B and DE
scr_cell:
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
    ld h, a
    pop de
    ret
    __endasm;
}

void scr_col_diff(uint8_t x, uint8_t y, const uint8_t *c, uint8_t n) __naked
{
    (void)x;
    (void)y;
    (void)c;
    (void)n;
    __asm
    ld hl, 6
    add hl, sp
    ld b, (hl)
    dec hl
    ld d, (hl)
    dec hl
    ld e, (hl)
    dec hl
    ld a, (hl)
    dec hl
    ld c, (hl)
    call scr_cell
    ld c, 159                 ; to the tile of the next row
    ld a, b
    or a
    ret z
scr_cd_loop:
    ld a, (de)
    cp (hl)
    jr z, scr_cd_t
    ld (hl), a
scr_cd_t:
    inc hl
    inc de
    ld a, (de)
    add a, a
    add a, a
    add a, a
    add a, a
    cp (hl)
    jr z, scr_cd_a
    ld (hl), a
scr_cd_a:
    inc de
    ld a, l
    add a, c
    ld l, a
    adc a, h
    sub l
    ld h, a
    djnz scr_cd_loop
    ret
    __endasm;
}

/* scr_col_diff across: its arguments the same, the next cell the next two bytes of the tilemap */
void scr_row_diff(uint8_t x, uint8_t y, const uint8_t *c, uint8_t n) __naked
{
    (void)x;
    (void)y;
    (void)c;
    (void)n;
    __asm
    ld hl, 6
    add hl, sp
    ld b, (hl)
    dec hl
    ld d, (hl)
    dec hl
    ld e, (hl)
    dec hl
    ld a, (hl)
    dec hl
    ld c, (hl)
    call scr_cell
    ld a, b
    or a
    ret z
scr_rd_loop:
    ld a, (de)
    cp (hl)
    jr z, scr_rd_t
    ld (hl), a
scr_rd_t:
    inc hl
    inc de
    ld a, (de)
    add a, a
    add a, a
    add a, a
    add a, a
    cp (hl)
    jr z, scr_rd_a
    ld (hl), a
scr_rd_a:
    inc hl
    inc de
    djnz scr_rd_loop
    ret
    __endasm;
}

void scr_tfill(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint8_t t, uint8_t pal)
{
    uint8_t *p, i, a = (uint8_t)(pal << 4);

    if (x >= SCR_W || y >= SCR_H)
        return;
    if (w > SCR_W - x)
        w = SCR_W - x;
    if (h > SCR_H - y)
        h = SCR_H - y;
    for (; h; h--, y++) {
        p = TMAP + ((uint16_t)y * SCR_W + x) * 2;
        if (!(t | a)) {           /* spaces in PAL_WHITE, the clear screen: all zero, LDIR (plan 3 task 12) */
            memset(p, 0, (uint16_t)w * 2);
            continue;
        }
        for (i = w; i; i--) {
            *p++ = t;
            *p++ = a;
        }
    }
}
