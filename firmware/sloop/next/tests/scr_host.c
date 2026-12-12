/* SPDX-License-Identifier: GPL-3.0-only */
/* scr.h on the host, for the tests (see scr_host.h): the same cells and clipping as scr.c on the Next, written
 * into host_ch and host_pal. The font and the art tiles of scr.c are not drawn: a test checks which tile went
 * where (scr_font8 gives the real font, for a screen that draws glyphs from it). Tiles a screen defines itself go to host_tdef (scr_tiledef). */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "scr_host.h"
#include "sloop_font8.h"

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
    scr_fill(0, 0, SCR_W, SCR_H, CH_SPACE, PAL_WHITE);
}

uint32_t host_styles_cells;

uint16_t host_art[4];

void scr_styles(const scr_style_t *t)
{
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

void scr_glyphs(uint8_t first_tile, const uint8_t *glyphs, uint8_t n)
{
    (void)first_tile;
    (void)glyphs;
    (void)n;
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
    (void)ink;
    (void)bg;
    host_glyph[tile] = ch;
}

void scr_glyph_big(uint8_t tile, uint8_t ch, uint8_t ink, uint8_t bg)
{
    uint8_t i;

    (void)ink;
    (void)bg;
    for (i = 0; i < 4; i++)
        host_glyph[(uint8_t)(tile + i)] = ch;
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
