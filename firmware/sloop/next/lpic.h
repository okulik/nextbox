/* SPDX-License-Identifier: GPL-3.0-only */
/* lpic: the picture of the install screen and the stripes of the tape-load border (lpic.c, bank 36). The portable
 * part: the order of the lines in which the picture is shown (the ZX Spectrum 48K screen order), how many lines are
 * due at a percentage, the phase of the screen, and the copper list of the stripes of one frame. The hardware part:
 * Layer 2 and its palette, the copy of the picture line by line into the install buffer, the copper. On the host the
 * hardware part writes the doubles of tests/scr_host.c (host_nr, host_page). The picture is in banks 37 to 39 of the
 * NEX (lpic_data.asm) in a build with LPIC_PICTURE only (app.mk PICTURE). No apostrophes in this file (z88dk pragma
 * pre-pass). */
#ifndef LPIC_H
#define LPIC_H
#include <stdint.h>

#define LPIC_LINES       192      /* the lines of the picture */
#define LPIC_BANK        37       /* the picture: banks 37, 38, 39 (lpic_data.asm), 64 lines a bank */
#define LPIC_L2BANK      9        /* the install buffer: banks 9 to 11 (pages 18 to 23), where the lines are copied */
#define LPIC_FRAME_LINES 312      /* the copper lines of a frame: the bands cover 0 to 311 */
#define LPIC_COP_MAX     512      /* the instructions of a copper list, the HALT included */
/* The tape sound, AY 1 tone A (the AY clock 1.75 MHz: f = 109,375 / period): the leader tone of a 48K tape, 807 Hz,
 * with the red and cyan bands; the data, its two pitches 1023 and 2047 Hz, one at random each frame, with the blue
 * and yellow ones; silence with the black border and once the screen ends */
#define LPIC_AY_LEAD 136          /* 804 Hz */
#define LPIC_AY_ONE  107          /* 1022 Hz */
#define LPIC_AY_ZERO 53           /* 2064 Hz */
#define LPIC_AY_VOL  12           /* of 15 */
#define LPIC_SPLASH_FRAMES 100    /* the frames (2 s) the splash shows the picture */
#define LPIC_SPLASH_WAIT   50     /* the frames at most it stays black after, while a key is down */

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

/* Layer 2 on at 256 x 192 from 16 KB bank bank (NR 0x70, NR 0x12, NR 0x69), not scrolled (NR 0x16, NR 0x17 and NR
 * 0x71 0) and its clip window the whole picture (NR 0x18: 0, 255, 0, 191, from x1: NR 0x1C bit 0), its first palette
 * the colours of the picture (nextbox_pic.h NB_PIC_RGB). */
void lpic_show(uint8_t bank);
/* Layer 2 off, the copper stopped, the fallback colour black. */
void lpic_hide(void);
/* The index of the darkest colour of the picture: the smallest r + g + b, the first on a tie. */
uint8_t lpic_dark(void);
/* The install buffer (banks 9 to 11) all lpic_dark. */
void lpic_clear(void);
/* Line y (below 192) of the picture into the same line of the install buffer, through MMU slot 7; slot 7 is page 73
 * (the second half of bank 36) after it, as it is after lpic_clear. */
void lpic_copy(uint8_t y);
/* The copper list cop of n instructions (n at most 1,024) loaded from index 0 and the copper running in mode 11: from
 * the list start at each frame. The first list after lpic_hide is written whole with the copper stopped, then it
 * starts; a later one is written over the running list. */
void lpic_copper(const uint16_t *cop, uint16_t n);
/* 1 when the picture is in the build (LPIC_PICTURE: banks 37 to 39 in the NEX), else 0. */
uint8_t lpic_present(void);
/* 1 when the picture may use the install buffer: it is in the build (lpic_present) and no page the app took from
 * NextZXOS is in it (lpic_pages_ok, the page guard): the launch (LV.page), the mailbox (app_page), the OPEN list
 * (app_list_page), the bulk and file areas (mailbox.h mb_bulk, mb_file). Else 0: the install screen shows no picture,
 * its window black (lscreen.c). */
uint8_t lpic_allowed(void);

/* The install screen (lscreen.c lscreen_frame), a frame while it shows, with LV.ui, LV.step and LV.pct. Its first
 * frame (LV.shown 0; it sets it) sets the display up: Layer 2 off and the copper stopped (lpic_hide), the tilemap
 * over Layer 2 and the sprites off (NR 0x15 = 0x08), no line shown, and whether the picture may use the install
 * buffer (lpic_allowed).
 * The lead-in phase (lpic_phase) entered from another (the first frame of a launch, or a retry after a failure):
 * the buffer cleared to the darkest colour and Layer 2 shown from it, when the picture may use it. Then up to 8
 * lines copied towards those due: lpic_due(pct) in NBB_S_SEND, all of them from NBB_S_SAVE on, none more after a
 * failure. The question and NOTHING CHANGED show no Layer 2: it is off on each of their frames. Last the copper list
 * of the phase (black when still). */
void lpic_frame(uint8_t ui, uint8_t step, uint8_t pct);
/* Once the install screen is gone: lpic_hide, the layers as the app has them (NR 0x15 = 0x03), LV.shown 0. The
 * tile of the transparent cells stays: the next screen draws over every cell. */
void lpic_end(void);

/* The splash, at a release start (main.c, after launch_choose; bank 36 mapped). lpic_splash_begin: for choose
 * LAUNCH_START and the picture in the build (lpic_present) the splash up and 1: the tilemap off (NR 0x6B = 0), the
 * border black and the copper stopped (lpic_hide), Layer 2 on from the picture banks (lpic_show(LPIC_BANK)), the notes
 * of the keys off (KBD_F_NOTES cleared, kbd_flags kept to restore); else 0 and nothing changed.
 * lpic_splash_frame, once a frame after it: 1 while the splash stays. The picture ends after LPIC_SPLASH_FRAMES calls,
 * at the first key press in the UI ring once every key was seen up (at lpic_splash_begin or in a frame: a key still
 * down from the Browser does not skip, nor its press), or at a mouse button (port 0xFADF bit 0 or 1 low); every code
 * of the ring is dropped. Then the screen is black (lpic_hide), and the splash stays while a key is down (kbd_st,
 * rows 0 to 9) for LPIC_SPLASH_WAIT frames at most, the frame of the end the first of them, the ring drained each
 * frame: the key that skipped does nothing else. Last kbd_flags as it was, the tilemap on again (TM_ON_80X32) and 0.
 * A key still held after those LPIC_SPLASH_WAIT frames (1 s) reaches TRACKS, the screen after the splash. */
uint8_t lpic_splash_begin(uint8_t choose);
uint8_t lpic_splash_frame(void);

#endif
