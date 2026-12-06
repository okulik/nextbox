/* SPDX-License-Identifier: GPL-3.0-only */
/* shared: the shared page (docs/next-memory.md). PAGE_56, the lower half of bank 28, org 0x0000, mapped into MMU
 * slot 0 (0x0000-0x1FFF, over the ROM) by shared_map after kbd_start, and left there. Every bank and the resident
 * code can call it:
 *   0x0000-0x0FFF  names.c and the drawing helpers more than one bank uses (shared.c);
 *   0x1000-0x1FFF  the four pattern copies, 1,024 bytes each (PAT).
 * mapcheck.py fails the build when the code and rodata of the page go past 0x0FFF. Code here calls resident code
 * only, never a bank. Portable C (z88dk and the host tests). No apostrophes in this file (z88dk pragma pre-pass). */
#ifndef SLOOP_SHARED_H
#define SLOOP_SHARED_H
#include <stdint.h>

#define SH_PAGE 56

/* The pattern copy of track k (an image is at most 1,024 bytes: sloop_pattern.h), taken by al_slots (applink.h).
 * On the host (the tests) an array of shared.c. */
#ifdef __SDCC
#define PAT(k) ((uint8_t *)(0x1000 + 1024 * (k)))
#else
extern uint8_t sh_pat[4][1024];
#define PAT(k) (sh_pat[k])
#endif

/* NR 0x50 = SH_PAGE: the shared page in slot 0. Call it after kbd_start (no ROM call after that). It is resident,
 * in screens.c, since the page cannot map itself; nothing on the host. */
void shared_map(void);

/* v in decimal into b (at least 7 bytes); returns the start of the number in b */
char *sh_int(char *b, int16_t v);

/* s in large characters of 2 x 2 cells at (x, y) (rows y and y + 1), drawn in the tiles from tile on (4 per
 * character, defined here) in text style pal, then blank to w cells */
void sh_big(uint8_t x, uint8_t y, const char *s, uint8_t w, uint8_t tile, uint8_t pal);

#endif
