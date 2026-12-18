/* SPDX-License-Identifier: GPL-3.0-only */
/* scr.h on the host, for the tests (see scr_host.h): the same cells and clipping as scr.c on the Next, written
 * into host_ch and host_pal. The font of scr.c is not drawn: a test checks which tile went where (scr_font8 gives
 * the real font, for a screen that draws glyphs from it). The tile memory is host_tdef: scr_init draws the art tiles
 * there, and scr_glyph_art and scr_glyph_big their glyphs, with the code of scr.c itself (SCR_HOST_ART, below);
 * tiles a screen defines itself go there too (scr_tiledef). */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "scr_host.h"
#include "sloop_font8.h"

/* scr.c with SCR_HOST_ART: def_art and scr_art_defs, and its scr_glyph_art and scr_glyph_big under the names
 * scr_px_glyph_art and scr_px_glyph_big; those of this file record the character, then draw through them. */
void scr_px_glyph_art(uint8_t tile, uint8_t ch, uint8_t ink, uint8_t bg);
void scr_px_glyph_big(uint8_t tile, uint8_t ch, uint8_t ink, uint8_t bg);
#define SCR_HOST_ART
#define scr_glyph_art scr_px_glyph_art
#define scr_glyph_big scr_px_glyph_big
#include "../scr.c"
#undef scr_glyph_art
#undef scr_glyph_big
#undef TDEF                     /* the one macro of scr.c left: the rest are Next only */

uint8_t host_ch[SCR_H][SCR_W];
uint8_t host_pal[SCR_H][SCR_W];
const scr_style_t *host_styles;
uint8_t host_tdef[256][32];
uint8_t host_glyph[256];
uint32_t host_calls, host_cells;
void (*host_hook)(void);
uint8_t host_bulk1[4 * 2048];

const scr_style_t scr_styles_m2[16] = SCR_STYLES_M2_INIT;

void scr_init(void)
{
    scr_styles(scr_styles_m2);
    scr_art_defs(host_tdef);
    scr_fill(0, 0, SCR_W, SCR_H, CH_SPACE, PAL_WHITE);
    host_nr(0x4A, 0x00);          /* the fallback black and the tilemap on, as scr.c scr_init sets them */
    host_nr(0x6B, TM_ON_80X32);
}

uint32_t host_styles_cells;

uint16_t host_art[4];

uint16_t host_palx[256];
uint8_t host_palx_on[256];

uint8_t host_reg[256];
uint16_t host_l2pal[256];
uint16_t host_cop[LPIC_COP_MAX];
uint32_t host_cop_starts;
uint8_t host_cop_start_ok;
uint8_t host_l2clip[4];
/* 16-byte aligned: left to itself the compiler asks 32 KB for each, more than the macOS linker gives a section, and
 * it warns */
uint8_t host_l2[LPIC_LINES][256] __attribute__((aligned(16)));
uint8_t host_pic[LPIC_LINES][256] __attribute__((aligned(16)));
uint8_t host_mouse_b = 0xFF;
uint8_t host_ay[16];

void host_nr(uint8_t reg, uint8_t val)
{
    static uint8_t ctrl, idx, half, first;
    static uint16_t cop;          /* the byte index of the copper */
    static uint16_t since;        /* the bytes written since the copper stopped */
    static uint16_t last;         /* the byte index of the last byte written */
    static uint8_t mode;          /* NR 0x62 bits 7..6 */
    static uint8_t clip;          /* the index of the Layer 2 clip window */

    host_reg[reg] = val;
    if (reg == 0x18) {
        host_l2clip[clip] = val;
        clip = (uint8_t)((clip + 1) & 3);
    } else if (reg == 0x1C) {
        if (val & 1)
            clip = 0;
    } else if (reg == 0x43) {
        ctrl = val;
        half = 0;
    } else if (reg == 0x40) {
        idx = val;
        half = 0;
    } else if (reg == 0x44 && ((ctrl & 0x70) == 0x30 || (ctrl & 0x70) == 0x10)) {
        uint16_t c;

        if (!half) {
            first = val;
            half = 1;
            return;
        }
        c = (uint16_t)(first << 1 | (val & 1));
        if ((ctrl & 0x70) == 0x10) {
            host_l2pal[idx++] = c;
        } else {
            host_palx[idx] = c;
            host_palx_on[idx++] = 1;
        }
        half = 0;
    } else if (reg == 0x61) {
        cop = (uint16_t)((cop & 0x700) | val);
    } else if (reg == 0x62) {
        cop = (uint16_t)((cop & 0xFF) | (val & 7) << 8);
        if (!(val & 0xC0)) {
            since = 0;
        } else if (!mode) {
            host_cop_starts++;
            host_cop_start_ok = (uint8_t)(since && !(since & 1) && (last & 1) && (last >> 1) < LPIC_COP_MAX &&
                                          host_cop[last >> 1] == LPIC_HALT);
        }
        mode = val & 0xC0;
    } else if (reg == 0x60) {
        if ((cop >> 1) < LPIC_COP_MAX) {
            uint16_t *w = &host_cop[cop >> 1];

            *w = (cop & 1) ? (uint16_t)((*w & 0xFF00) | val) : (uint16_t)((*w & 0x00FF) | val << 8);
        }
        last = cop;
        cop = (uint16_t)((cop + 1) & 0x7FF);
        since++;
    }
}

uint8_t *host_page(uint8_t page)
{
    if (page >= 2 * LPIC_L2BANK && page < 2 * LPIC_L2BANK + 6)
        return &host_l2[0][0] + (size_t)(page - 2 * LPIC_L2BANK) * 8192;
    if (page >= 2 * LPIC_BANK && page < 2 * LPIC_BANK + 6)
        return &host_pic[0][0] + (size_t)(page - 2 * LPIC_BANK) * 8192;
    return 0;
}

void scr_styles(const scr_style_t *t)
{
    memset(host_palx_on, 0, sizeof host_palx_on);
    host_styles = t;
    host_styles_cells = host_cells;
    host_art[0] = C_G1;           /* scr.c writes the greys of today with every table */
    host_art[1] = C_G2;
    host_art[2] = C_G3;
    host_art[3] = C_G4;
}

void scr_font(void)
{
}

/* No screen redefines the glyph tiles 0..95: the host screen (and the screenshots) take them from the font. One that
 * did would show stale glyphs on the host, so it stops the test here. */
void scr_glyphs(uint8_t first_tile, const uint8_t *glyphs, uint8_t n)
{
    (void)glyphs;
    fprintf(stderr, "scr_glyphs(%u, .., %u): the host screen draws tiles 0..95 from the font only\n", first_tile, n);
    abort();
}

const uint8_t *scr_font8(uint8_t ch)
{
    return sl_font8[(ch < 32 || ch > 127) ? 0 : ch - 32];
}

uint8_t *scr_tiledef(uint8_t tile)
{
    return host_tdef[tile];
}

void scr_glyph_art(uint8_t tile, uint8_t ch, uint8_t ink, uint8_t bg)
{
    host_glyph[tile] = ch;
    scr_px_glyph_art(tile, ch, ink, bg);
}

void scr_glyph_big(uint8_t tile, uint8_t ch, uint8_t ink, uint8_t bg)
{
    uint8_t i;

    for (i = 0; i < 4; i++)
        host_glyph[(uint8_t)(tile + i)] = ch;
    scr_px_glyph_big(tile, ch, ink, bg);
}

void scr_tile(uint8_t x, uint8_t y, uint8_t tile, uint8_t pal)
{
    host_calls++;
    host_cells++;
    if (x >= SCR_W || y >= SCR_H)
        return;
    host_ch[y][x] = tile;
    host_pal[y][x] = pal;
}

void scr_put(uint8_t x, uint8_t y, uint8_t ch, uint8_t pal)
{
    scr_tile(x, y, (ch < 32 || ch > 127) ? 0 : (uint8_t)(ch - 32), pal);
}

void scr_text(uint8_t x, uint8_t y, const char *s, uint8_t pal)
{
    host_calls++;
    while (*s) {
        scr_put(x++, y, (uint8_t)*s++, pal);
        host_calls--;
    }
}

void scr_fill(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint8_t ch, uint8_t pal)
{
    uint8_t i, j;

    host_calls++;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            scr_put(x + i, y + j, ch, pal);
    host_calls -= (uint32_t)w * h;
}

void scr_tiles(uint8_t x, uint8_t y, const uint8_t *tiles, uint8_t n, uint8_t pal)
{
    uint8_t i;

    host_calls++;
    for (i = 0; i < n; i++)
        scr_tile(x + i, y, tiles[i], tiles[i] ? pal : PAL_WHITE);
    host_calls -= n;
}

/* host_cells counts only the cells it wrote: those that differed. The Z80 one does not clip: a row off the screen
 * stops the test. */
void scr_tiles_diff(uint8_t x, uint8_t y, const uint8_t *tiles, uint8_t n, uint8_t pal)
{
    uint8_t i;

    if (host_hook)
        host_hook();
    if (y >= SCR_H || x + n > SCR_W) {
        fprintf(stderr, "scr_tiles_diff off the screen: %u %u %u\n", x, y, n);
        abort();
    }
    host_calls++;
    for (i = 0; i < n; i++)
        if (host_ch[y][x + i] != tiles[i] || host_pal[y][x + i] != pal) {
            host_ch[y][x + i] = tiles[i];
            host_pal[y][x + i] = pal;
            host_cells++;
        }
}

void scr_col_diff(uint8_t x, uint8_t y, const uint8_t *c, uint8_t n)
{
    uint8_t i;

    if (host_hook)
        host_hook();
    if (x >= SCR_W || y + n > SCR_H) {
        fprintf(stderr, "scr_col_diff off the screen: %u %u %u\n", x, y, n);
        abort();
    }
    host_calls++;
    for (i = 0; i < n; i++, c += 2)
        if (host_ch[y + i][x] != c[0] || host_pal[y + i][x] != c[1]) {
            host_ch[y + i][x] = c[0];
            host_pal[y + i][x] = c[1];
            host_cells++;
        }
}

void scr_row_diff(uint8_t x, uint8_t y, const uint8_t *c, uint8_t n)
{
    uint8_t i;

    if (host_hook)
        host_hook();
    if (y >= SCR_H || x + n > SCR_W) {
        fprintf(stderr, "scr_row_diff off the screen: %u %u %u\n", x, y, n);
        abort();
    }
    host_calls++;
    for (i = 0; i < n; i++, c += 2)
        if (host_ch[y][x + i] != c[0] || host_pal[y][x + i] != c[1]) {
            host_ch[y][x + i] = c[0];
            host_pal[y][x + i] = c[1];
            host_cells++;
        }
}

void scr_tfill(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint8_t tile, uint8_t pal)
{
    uint8_t i, j;

    host_calls++;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            scr_tile(x + i, y + j, tile, pal);
    host_calls -= (uint32_t)w * h;
}

const char *host_row(uint8_t y)
{
    static char row[SCR_W + 1];
    uint8_t x, t;

    memset(row, 0, sizeof row);
    if (y >= SCR_H)
        return row;
    for (x = 0; x < SCR_W; x++) {
        t = host_ch[y][x];
        row[x] = (char)(t < TL_FIRST ? t + 32 : HOST_ART);
    }
    return row;
}
