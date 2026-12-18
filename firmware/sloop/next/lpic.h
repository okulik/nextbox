/* SPDX-License-Identifier: GPL-3.0-only */
/* lpic: the picture of the install screen and the stripes of the tape-load border. The portable part (lpic.c, bank
 * 36): the order of the lines in which the picture is shown (the ZX Spectrum 48K screen order), how many lines are
 * due at a percentage, the phase of the screen, and the copper list of the stripes of one frame. The hardware part
 * (Layer 2, the copper) is not here. No apostrophes in this file (z88dk pragma pre-pass). */
#ifndef LPIC_H
#define LPIC_H
#include <stdint.h>

#define LPIC_LINES       192      /* the lines of the picture */
#define LPIC_FRAME_LINES 312      /* the copper lines of a frame: the bands cover 0 to 311 */
#define LPIC_COP_MAX     512      /* the instructions of a copper list, the HALT included */

#define LPIC_C_BLACK  0x00        /* the fallback colour (NR 0x4A), RRRGGGBB */
#define LPIC_C_RED    0xC0
#define LPIC_C_CYAN   0x1B
#define LPIC_C_BLUE   0x03
#define LPIC_C_YELLOW 0xD8

#define LPIC_OFF    0             /* no Layer 2, no copper */
#define LPIC_LEADIN 1             /* red and cyan bands, 14 lines high, moving down */
#define LPIC_DATA   2             /* blue and yellow bands, 1 to 4 lines high, at random */
#define LPIC_STILL  3             /* the picture as it is, the border black */

#define LPIC_MOVE(c) ((uint16_t)(0x4A00 | (c)))     /* NR 0x4A := c */
#define LPIC_WAIT(l) ((uint16_t)(0x8000 | (l)))     /* wait for line l, horizontal 0 */
#define LPIC_HALT    0xFFFF

/* The picture line shown i-th (i < 192) in the 48K order. */
uint8_t lpic_line(uint8_t i);
/* The lines shown at pct percent: at most 192. */
uint8_t lpic_due(uint8_t pct);
/* The phase for the launch screen ui (LV_*) and the step of nbb (NBB_S_*). */
uint8_t lpic_phase(uint8_t ui, uint8_t step);
/* The copper list of one frame into cop; its length. offset (0 to 27) moves the lead-in pattern down by that many
 * lines; seed is the state of the xorshift of the data bands (0 counts as 1). */
uint16_t lpic_bands(uint8_t phase, uint8_t offset, uint16_t *seed, uint16_t *cop);
/* The same with a list of at most max instructions: when two more and the HALT would not fit, the last colour stays
 * for the remaining lines. */
uint16_t lpic_bands_max(uint8_t phase, uint8_t offset, uint16_t *seed, uint16_t *cop, uint16_t max);
/* 0 when a page is in 18 to 23 (banks 9 to 11, which the picture cannot use), else 1. */
uint8_t lpic_pages_ok(const uint8_t *pages, uint8_t n);

#endif
