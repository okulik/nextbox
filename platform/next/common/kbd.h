/* SPDX-License-Identifier: MIT */
/* 1 kHz keyboard scan on CTC channel 0 (kbd.asm). No apostrophes in this file (z88dk pragma pre-pass).
 *
 * Rows 0..7 are the port 0xFE half-rows in the order 0xFEFE, 0xFDFE, .. 0x7FFE (bits 0..4, 1 = held); row 8 is
 * NR 0xB0 and row 9 NR 0xB1 (the extended keys, 1 = held). kbd_st holds a pair per row: the previous raw scan,
 * then the debounced state (a bit changes when two scans in a row agree on its new value).
 *
 * The ISR reads NR 0xB0/0xB1 through ports 0x243B/0x253B, so once kbd_start has run, main code must never use
 * that port pair with interrupts on: use nr_read and nr_write (they hold interrupts off around the pair), or a
 * NEXTREG instruction (ZXN_WRITE_MMUn). Not ZXN_READ_REG or ZXN_WRITE_REG, and not common/frame.h.
 * In pulse mode a CTC interrupt that comes while interrupts are off is lost, so do not call nr_read in a tight
 * loop (wait for kbd_ticks to move between reads, as spike.c does). */
#ifndef KBD_H
#define KBD_H
#include <stdint.h>

#define KBD_ROWS 10
#define KBD_ROW_B0 8
#define KBD_ROW_B1 9
extern volatile uint8_t kbd_st[2 * KBD_ROWS];
#define kbd_held(r) (kbd_st[2 * (r) + 1])

extern volatile uint16_t kbd_ticks;   /* +1 per interrupt (about 1003 Hz) */
extern uint8_t kbd_base;              /* note number of Z, the lowest piano key (48) */
extern uint8_t kbd_fe;                /* port 0xFE as the ISR writes it: border in bits 0-2, beeper bit 4 */
extern const uint8_t kbd_map[8 * 5];  /* rows 0..7, bits 0..4: semitones above kbd_base, 0xFF = not a piano key */

/* IM2 table at 0xFE00 (vector 0xFDFD), pulse mode, ULA and line interrupts off, CTC 0 at
 * 28 MHz / 256 / 109 = 1003.4 Hz, NR 0x68 bit 4 (extended keys only in NR 0xB0/0xB1). Ends with interrupts on.
 * Call it after the last NextZXOS call (mb_open): its handler and table live outside what NextZXOS expects. */
void kbd_start(void);
/* CTC 0 stopped, its interrupt and IM 1 back, the ULA interrupt back on; returns with interrupts OFF. */
void kbd_stop(void);

uint8_t nr_read(uint8_t reg) __z88dk_fastcall;
void    nr_write16(uint16_t reg_val) __z88dk_fastcall;     /* low byte: register, high byte: value */
#define nr_write(r, v) nr_write16((uint16_t)(v) << 8 | (uint8_t)(r))

#endif
