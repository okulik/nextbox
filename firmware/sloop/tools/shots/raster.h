/* SPDX-License-Identifier: GPL-3.0-only */
/* shot_raster: the host screen (next/tests/scr_host.h) as the pixels the Next shows, for the screenshots of the
 * manual. 80 x 32 cells of 8 x 8 pixels: 640 x 256, 8-bit RGB. */
#ifndef SHOTS_RASTER_H
#define SHOTS_RASTER_H
#include <stdint.h>

/* Each cell draws its tile (host_ch): tiles 0..95 from the font of the app (scr_font8), 96 and up from the tile
 * memory (host_tdef: the art tiles of scr.c, and those a screen wrote). Each 4-bit colour index is the colour of the
 * cell style (host_pal) in the table loaded last (host_styles): 0 and 1 the background and ink, 2..8 black, white,
 * red and the greys of the art (host_art), 9..11 the ramp of the style, 12..14 black; a colour written outside
 * scr_styles (host_nr: the logo of ABOUT) takes its index. Index 15 (ART_TRANSPARENT) shows what is under the
 * tilemap, and so does every cell with the tilemap off (NR 0x6B bit 7 clear): Layer 2 when it is on (NR 0x69 bit 7)
 * in its window, x 64..575 and y 32..223, each of its 256 x 192 pixels two across, from bank NR 0x12 (9: host_l2,
 * 37: host_pic; another shows none) in the colours of host_l2pal; else the fallback of the line. That is NR 0x4A
 * with the copper stopped (NR 0x62 bits 7..6 clear), else the colour the copper list (host_cop, run from its start)
 * has set by copper line y - 32 (copper line 0 is the first line of Layer 2), and above line 32 the colour it ends
 * the frame with, its last band. An 8-bit colour (NR 0x4A) has the low blue bit set when either blue bit is. A
 * 3-bit channel v of the 9-bit colour becomes v << 5 | v << 2 | v >> 1. */
void shot_raster(uint8_t rgb[256][640][3]);

#endif
