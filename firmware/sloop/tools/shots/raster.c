/* SPDX-License-Identifier: GPL-3.0-only */
/* shot_raster (raster.h): the host screen as pixels. */
#include <stdint.h>
#include "raster.h"
#include "scr_host.h"

#define L2_X    64                /* the Layer 2 window: x 64..575 (each pixel doubled across), y 32..223 */
#define COP_TOP 32                /* the frame line of copper line 0, the first line of the picture */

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

/* The 9-bit colour of an 8-bit RRRGGGBB one (NR 0x4A): the low blue bit set when either blue bit is */
static uint16_t c9(uint8_t c)
{
    return (uint16_t)(c << 1 | ((c & 3) ? 1 : 0));
}

/* The colour the copper list (host_cop) has set at copper line l, run from its start with the colour of NR 0x4A:
 * each NR 0x4A move before the first wait for a line past l, the HALT included */
static uint16_t cop_colour(uint16_t l)
{
    uint8_t c = host_reg[0x4A];
    uint16_t i, v;

    for (i = 0; i < LPIC_COP_MAX; i++) {
        v = host_cop[i];
        if (v & 0x8000) {
            if ((v & 0x1FF) > l)
                break;
        } else if ((v >> 8) == 0x4A) {
            c = (uint8_t)v;
        }
    }
    return c9(c);
}

/* The colour where every layer is transparent, on frame line y */
static uint16_t fallback(uint16_t y)
{
    if (!(host_reg[0x62] & 0xC0))
        return c9(host_reg[0x4A]);
    return cop_colour(y < COP_TOP ? LPIC_FRAME_LINES - 1 : (uint16_t)(y - COP_TOP));
}

/* The Layer 2 pixel of frame pixel (x, y) as a 9-bit colour, or 0xFFFF where none shows */
static uint16_t layer2(uint16_t x, uint16_t y)
{
    const uint8_t (*b)[256];

    if (!(host_reg[0x69] & 0x80) || x < L2_X || x >= L2_X + 512 || y < COP_TOP || y >= COP_TOP + LPIC_LINES)
        return 0xFFFF;
    if (host_reg[0x12] == LPIC_L2BANK)
        b = (const uint8_t (*)[256])host_l2;
    else if (host_reg[0x12] == LPIC_BANK)
        b = (const uint8_t (*)[256])host_pic;
    else
        return 0xFFFF;
    return host_l2pal[b[y - COP_TOP][(x - L2_X) >> 1]];
}

static void put(uint8_t *p, uint16_t v)
{
    p[0] = ch8(v >> 6);
    p[1] = ch8(v >> 3);
    p[2] = ch8(v);
}

void shot_raster(uint8_t rgb[256][640][3])
{
    const scr_style_t *tab = host_styles ? host_styles : scr_styles_m2;
    uint16_t c[16], v, x, y, bg[256];
    uint8_t n[64], cx, cy, i;

    for (y = 0; y < 256; y++) {                   /* where no layer shows: the border, the fallback */
        bg[y] = fallback(y);
        for (x = 0; x < 640; x++) {
            v = layer2(x, y);
            put(rgb[y][x], v == 0xFFFF ? bg[y] : v);
        }
    }
    if (!(host_reg[0x6B] & 0x80))                 /* the tilemap off */
        return;
    for (cy = 0; cy < SCR_H; cy++)
        for (cx = 0; cx < SCR_W; cx++) {
            style_colours(&tab[host_pal[cy][cx] & 15], c);
            for (i = 0; i < 16; i++)      /* the palette writes outside scr_styles (host_nr) */
                if (host_palx_on[(host_pal[cy][cx] & 15) << 4 | i])
                    c[i] = host_palx[(host_pal[cy][cx] & 15) << 4 | i];
            tile_indices(host_ch[cy][cx], n);
            for (i = 0; i < 64; i++)
                if (n[i] != ART_TRANSPARENT)
                    put(rgb[cy * 8 + i / 8][cx * 8 + i % 8], c[n[i]]);
        }
}
