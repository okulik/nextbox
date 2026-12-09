/* SPDX-License-Identifier: MIT */
/* The file area of the SLNX file block, Next side (proto/slnx.h): three 8 KB pages the Pi and the Next hand file
 * images across, and the sequence rules of the block. Portable C: built by z88dk and by cc for the host test
 * (next/tests/test_farea.c). No apostrophes in this file (z88dk pragma pre-pass). */
#ifndef FAREA_H
#define FAREA_H
#include <stdint.h>

/* Maps file page i (0..2) into MMU slot 7 (0xE000-0xFFFF). Callers put slot 7 back with screen_bank afterwards. */
void fa_map(uint8_t i);
/* Maps the page that holds image offset off (0..SLNX_FILE_MAX - 1) and returns its address in slot 7. */
uint8_t *fa_ptr(uint16_t off);
/* Starts a write: F_SEQ goes odd (from its current value), F_WHO to none. A write the Next never ends with fa_end
 * is allowed: the chunks it adds after a Pi image before saving it, a load that fails, a file read only to check it.
 * F_SEQ then stays odd with F_WHO none until the next write of either side, which both read as no image ready: the
 * Pi reads the area only for a take (F_WHO Next, F_SEQ even), and starts its own write from whatever F_SEQ holds. */
void fa_begin(void);
/* Ends a write: LEN, CRC, KIND, F_WHO = Next, then F_SEQ even, last. */
void fa_end(uint16_t len, uint32_t crc, uint8_t kind);
/* 1 when the Pi wrote the image (F_WHO = Pi, F_SEQ even and nonzero), with LEN, CRC and KIND; F_SEQ is read again
 * after the fields and has to be the same, else 0. */
uint8_t fa_ready(uint16_t *len, uint32_t *crc, uint8_t *kind);

#ifdef FA_TEST
extern void (*fa_test_mid)(void);   /* host test hook: runs between the field reads and the second F_SEQ read */
#endif

#endif
