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

/* The IM2 table page (257 bytes from KBD_IM2_I << 8); an app moves it with BOTH zcc flags -DKBD_IM2_I=n -Ca-DKBD_IM2_I=n (the C flag alone leaves the asm at 0xFE with no error). */
#ifndef KBD_IM2_I
#define KBD_IM2_I 0xFE
#endif
#define KBD_ROWS 10
#define KBD_ROW_B0 8
#define KBD_ROW_B1 9
extern volatile uint8_t kbd_st[2 * KBD_ROWS];
#define kbd_held(r) (kbd_st[2 * (r) + 1])

extern volatile uint16_t kbd_ticks;   /* +1 per interrupt (about 1003 Hz); in the emulator mode +20 per 50 Hz frame
                                         interrupt (kbd.asm) */
/* When nonzero, the ISR writes kbd_ticks there each tick, low byte then high byte (mb_open points it at the
 * NBNX_OFF_TICK field of the header). */
extern volatile uint8_t *kbd_tick_out;
extern uint8_t kbd_fe;                /* port 0xFE as the ISR writes it: border in bits 0-2, beeper bit 4 */

/* Notes. A key going down sends a note on (status 0x90 | kbd_track, note, data2) only when KBD_F_NOTES is set,
 * it is not a hold key, its kbd_keymap entry is not 0xFF, and neither Caps Shift (row 0 bit 0) nor Symbol Shift
 * (row 7 bit 1) is held. The note is kbd_base + the entry (7 bits), or the entry itself with KBD_F_FIXED (all 8
 * bits: an app may send its own codes with bit 7 set, any but 0xFF). Each of the 40
 * keys remembers the status and note it sent; its release sends that note off (0x80 | the same part, the same
 * note, data2), whatever kbd_track, kbd_base, kbd_keymap or kbd_flags became since. Main code may change these
 * between interrupts.
 *
 * data2 of every event is the flags byte: kbd_ev_d2, owned by the app, with KBD_EV_H0 set while hold key 0 is down
 * and KBD_EV_H1 while hold key 1 is down. A hold key is a key of any row 0..9, kbd_hold[2 * i] its row and
 * kbd_hold[2 * i + 1] its bit (one bit; 0 = no hold key i). It never sends a note; while KBD_F_NOTES is set, each
 * change of it sends NBNX_EV_CTL | kbd_track, 0, data2 (data2 with its new state). Its UI code is pushed as for
 * any key. The interrupt follows each hold key from its own changes: change kbd_hold only while its keys are up
 * (best: before kbd_start, which starts with every key up). */
#define KBD_VEL     100               /* the start value of kbd_ev_d2 (kbd.asm has the same value) */
#define KBD_EV_H0   0x08              /* data2: hold key 0 is down (kbd.asm has the same value) */
#define KBD_EV_H1   0x10              /* data2: hold key 1 is down */
extern uint8_t kbd_ev_d2;             /* data2 of every key event, the hold bits added (KBD_VEL) */
extern uint8_t kbd_hold[4];           /* hold key 0 row, bit, hold key 1 row, bit (0, 0, 0, 0: none) */
#define KBD_F_NOTES 0x01              /* notes on (off while a layer is open) */
#define KBD_F_CLICK 0x02              /* each note on toggles the beeper (the reference click of spike 1c) */
#define KBD_F_FIXED 0x04              /* kbd_keymap entries are absolute notes, kbd_base is ignored (drum pads) */
extern uint8_t kbd_track;             /* the part for notes, 0..3 (0) */
extern uint8_t kbd_base;              /* note number of keymap entry 0: Z, the lowest piano key (48) */
extern uint8_t kbd_flags;             /* KBD_F_* (KBD_F_NOTES | KBD_F_CLICK) */
extern const uint8_t *kbd_keymap;     /* 40 bytes like kbd_map (kbd_map) */
extern const uint8_t kbd_map[8 * 5];  /* the piano: rows 0..7, bits 0..4: semitones above kbd_base, 0xFF = none */

/* The UI key ring: every debounced change of any key, rows 0..9, as the code row << 3 | bit, with 0x80 set on
 * release. 32 entries; when it is full the newest change is dropped and kbd_ui_drop incremented (it wraps).
 * kbd_ui_pop returns the oldest code, or 0xFF when the ring is empty. One consumer: main code. */
extern uint8_t kbd_ui_drop;
uint8_t kbd_ui_pop(void);

/* The decode: compares the debounced rows in kbd_st with the rows it saw last time and, for each key that changed,
 * pushes its UI code, then its hold key event, or its note on or note off (rows 0..7). The ISR calls it after a
 * scan that changed a row. With the CTC stopped (before kbd_start or after kbd_stop), main code may write rows into kbd_st and call it
 * itself (kbdtest does). */
void kbd_decode(void);

/* IM2 table at KBD_IM2_I << 8 (default 0xFE: 0xFE00; the jump at (KBD_IM2_I - 1) * 0x101, 0xFDFD), pulse mode, ULA and line interrupts off, CTC 0 at
 * 28 MHz / 256 / 109 = 1003.4 Hz, NR 0x68 bit 4 (extended keys only in NR 0xB0/0xB1). Ends with interrupts on.
 * Call it after the last NextZXOS call (mb_open): its handler and table live outside what NextZXOS expects. */
void kbd_start(void);
/* CTC 0 stopped, its interrupt and IM 1 back, the ULA interrupt back on; returns with interrupts OFF. */
void kbd_stop(void);

uint8_t nr_read(uint8_t reg) __z88dk_fastcall;
void    nr_write16(uint16_t reg_val) __z88dk_fastcall;     /* low byte: register, high byte: value */
#define nr_write(r, v) nr_write16((uint16_t)(v) << 8 | (uint8_t)(r))

#endif
