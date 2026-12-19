/* SPDX-License-Identifier: GPL-3.0-only */
/* mouse_init: see mouse.h. Its code is in bank 36 (SB_LSCREEN), called once, after the launch: it costs the bank, not
 * the resident area. It calls nothing and writes the registers with the NEXTREG instruction (ZXN_NEXTREG), as lpic.c
 * does. Its two arrow tables (16 bytes) stay resident, with no constseg: zsdcc splits the address of an indexed table
 * into bytes, which z80asm refuses for a banked address (docs/next-memory.md).
 * No apostrophes in this file (z88dk pragma pre-pass). */
#pragma codeseg BANK_36
#include <stdint.h>
#include <arch/zxn.h>
#include "mouse.h"

#define NR_SPRITE_CTRL   0x15      /* sprites visible, over the border, layer order S L U (sprites on top) */
#define SPRITE_CTRL_ON   0x03
#define NR_CLIP_SPRITES  0x19
#define NR_CLIP_CTRL     0x1C
#define CLIP_RESET_SPR   0x02
#define NR_PAL_INDEX     0x40
#define NR_PAL_VALUE8    0x41
#define NR_PAL_CTRL      0x43
#define PAL_CTRL_SPR1    0x20      /* write the first sprite palette, auto-increment, all layers on their first */
#define PAL_CTRL_TM1     0x30      /* as scr.c leaves it */
#define NR_SPR_TRANSP    0x4B
#define SPR_TRANSP       0xE3      /* the transparent index of 8-bit sprite patterns */
#define SPR_BLACK        0x00
#define SPR_WHITE        0xFF

/* The arrow, 8 x 8 in the top-left of the 16 x 16 pattern: the black edge, then the white inside (the hot spot is
 * the top-left pixel) */
static const uint8_t ARROW_EDGE[8] = { 0xC0, 0xA0, 0x90, 0x88, 0x84, 0x9C, 0xA0, 0xC0 };
static const uint8_t ARROW_FILL[8] = { 0x00, 0x40, 0x60, 0x70, 0x78, 0x60, 0x40, 0x00 };

void mouse_init(void)
{
    uint8_t r, c, e, f, bit;

    IO_SPRITE_SLOT = 0;            /* pattern 0, 8 bits per pixel, 16 x 16 */
    for (r = 0; r < 16; r++) {
        e = r < 8 ? ARROW_EDGE[r] : 0;
        f = r < 8 ? ARROW_FILL[r] : 0;
        bit = 0x80;
        for (c = 0; c < 16; c++) {
            IO_SPRITE_PATTERN = (e & bit) ? SPR_BLACK : (f & bit) ? SPR_WHITE : SPR_TRANSP;
            bit >>= 1;
        }
    }
    IO_SPRITE_SLOT = 0;            /* every sprite hidden: 4 attribute bytes each, the last 0 (not visible) */
    for (r = 0; r < 128; r++)
        for (c = 0; c < 4; c++)
            IO_SPRITE_ATTRIBUTE = 0;
    ZXN_NEXTREG(NR_PAL_CTRL, PAL_CTRL_SPR1);
    ZXN_NEXTREG(NR_PAL_INDEX, SPR_BLACK);
    ZXN_NEXTREG(NR_PAL_VALUE8, 0x00);
    ZXN_NEXTREG(NR_PAL_INDEX, SPR_WHITE);
    ZXN_NEXTREG(NR_PAL_VALUE8, 0xFF);
    ZXN_NEXTREG(NR_PAL_CTRL, PAL_CTRL_TM1);
    ZXN_NEXTREG(NR_SPR_TRANSP, SPR_TRANSP);
    ZXN_NEXTREG(NR_CLIP_CTRL, CLIP_RESET_SPR);
    ZXN_NEXTREG(NR_CLIP_SPRITES, 0);
    ZXN_NEXTREG(NR_CLIP_SPRITES, 255);
    ZXN_NEXTREG(NR_CLIP_SPRITES, 0);
    ZXN_NEXTREG(NR_CLIP_SPRITES, 255);
    ZXN_NEXTREG(NR_SPRITE_CTRL, SPRITE_CTRL_ON);
}
