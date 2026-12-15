/* SPDX-License-Identifier: GPL-3.0-only */
/* shot_raster: the host screen (next/tests/scr_host.h) as the pixels the Next shows, for the screenshots of the
 * manual. 80 x 32 cells of 8 x 8 pixels: 640 x 256, 8-bit RGB. */
#ifndef SHOTS_RASTER_H
#define SHOTS_RASTER_H
#include <stdint.h>

/* Each cell draws its tile (host_ch): tiles 0..95 from the font of the app (scr_font8), 96 and up from the tile
 * memory (host_tdef: the art tiles of scr.c, and those a screen wrote). Each 4-bit colour index is the colour of the
 * cell style (host_pal) in the table loaded last (host_styles): 0 and 1 the background and ink, 2..8 black, white,
 * red and the greys of the art (host_art), 9..11 the ramp of the style, 12..15 black (15, transparent, shows the
 * black fallback); a colour written outside scr_styles (host_nr: the logo) takes its index. A 3-bit channel v of the 9-bit colour becomes v << 5 | v << 2 | v >> 1. */
void shot_raster(uint8_t rgb[256][640][3]);

#endif
