/* SPDX-License-Identifier: GPL-3.0-only */
/* screens: the screen window (docs/next-memory.md). Each screen group is a z88dk BANK_n section (org 0xC000,
 * through the codeseg and constseg pragmas of its file), seen in MMU slots 6 and 7 (0xC000-0xFFFF) only while main
 * has mapped it. Main maps the bank of a screen before every call into it (in draw, act, help, point and the
 * status), so no screen code ever runs from a bank that is not mapped.
 *
 * Rules: no code calls from one bank into another; a bank calls resident code (0x8000-0xBFFF) and the shared page
 * (shared.h) only. Data a bank hands to resident code must stay valid while that bank is mapped, which it is for
 * the whole call. Resident (in this file, never in a bank): it is what maps the banks. Portable C: on the host
 * screen_bank and shared_map do nothing. No apostrophes in this file (z88dk pragma pre-pass). */
#ifndef SLOOP_SCREENS_H
#define SLOOP_SCREENS_H
#include <stdint.h>

#define SB_TRACKS 24      /* tracks.c (TRACKS) and rec.c (REC READY, COUNT-IN, FREE TAKE) */
#define SB_CARDS  25      /* cards.c (GLO, PRESETS), later the NOTES and PATTERN cards */
#define SB_LAYERS 26      /* the SEQ layer and the ERASE layer (later) */
#define SB_DRUMS  27      /* DRUMS (later) */
#define SB_MODEL  27      /* model.c (sl_decode, sl_diff): main maps it to read the state (plan 3 T11) */

/* Maps 16 KB bank into the window: NR 0x56 = 2 bank, NR 0x57 = 2 bank + 1 (nextreg instructions, so the ISR may
 * run at any point) */
void screen_bank(uint8_t bank) __z88dk_fastcall;

#endif
