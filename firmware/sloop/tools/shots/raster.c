/* SPDX-License-Identifier: GPL-3.0-only */
/* shot_raster (raster.h): the host screen as pixels. */
#include <stdint.h>
#include "raster.h"
#include "scr_host.h"

/* A 3-bit channel as 8 bits */
static uint8_t ch8(uint16_t v)
{
    v &= 7;
    return (uint8_t)(v << 5 | v << 2 | v >> 1);
}

/* The 16 colours of a style, in its palette offset, as scr_styles loads them (scr.c) */
static void style_colours(const scr_style_t *s, uint16_t c[16])
{
    uint8_t i;

    c[ART_BG] = s->bg;
    c[ART_INK] = s->ink;
    c[ART_BLACK] = C_BLACK;
    c[ART_WHITE] = C_WHITE;
    c[ART_RED] = C_RED;
    for (i = 0; i < 4; i++)
        c[ART_G1 + i] = host_art[i];
    c[ART_FULL] = s->full;
    c[ART_MID] = s->mid;
    c[ART_DIM] = s->dim;
    for (i = 12; i < 16; i++)
        c[i] = C_BLACK;
}

/* The 64 colour indices of the tile t, row by row */
static void tile_indices(uint8_t t, uint8_t n[64])
{
    const uint8_t *g, *d;
    uint8_t x, y;

    if (t < TL_FIRST) {
        g = scr_font8((uint8_t)(t + 32));
        for (y = 0; y < 8; y++)
            for (x = 0; x < 8; x++)
                n[y * 8 + x] = (uint8_t)(((g[y] << x) & 0x80) ? ART_INK : ART_BG);
        return;
    }
    d = scr_tiledef(t);           /* host_tdef[t] */
    for (y = 0; y < 8; y++)
        for (x = 0; x < 8; x++)
            n[y * 8 + x] = (uint8_t)((d[y * 4 + x / 2] >> ((x & 1) ? 0 : 4)) & 15);
}

void shot_raster(uint8_t rgb[256][640][3])
{
    const scr_style_t *tab = host_styles ? host_styles : scr_styles_m2;
    uint16_t c[16], v;
    uint8_t n[64], cx, cy, i, *p;

    for (cy = 0; cy < SCR_H; cy++)
        for (cx = 0; cx < SCR_W; cx++) {
            style_colours(&tab[host_pal[cy][cx] & 15], c);
            for (i = 0; i < 16; i++)      /* the palette writes outside scr_styles (host_nr) */
                if (host_palx_on[(host_pal[cy][cx] & 15) << 4 | i])
                    c[i] = host_palx[(host_pal[cy][cx] & 15) << 4 | i];
            tile_indices(host_ch[cy][cx], n);
            for (i = 0; i < 64; i++) {
                v = c[n[i]];
                p = rgb[cy * 8 + i / 8][cx * 8 + i % 8];
                p[0] = ch8(v >> 6);
                p[1] = ch8(v >> 3);
                p[2] = ch8(v);
            }
        }
}
