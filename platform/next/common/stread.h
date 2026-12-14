/* SPDX-License-Identifier: MIT */
/* NBNX state block reader, Z80 side (proto/nbnx.h): portable C, built by z88dk and by cc for the host test
 * (next/tests/test_stread.c). No apostrophes in this file (z88dk pragma pre-pass). */
#ifndef STREAD_H
#define STREAD_H
#include <stdint.h>

void     st_init(uint8_t *page);

/* Copies the state block into dst (at most max bytes) and returns the copied length, and sets *ver to the
 * module layout version. Returns 0 when the seq is unchanged since the last good read, is odd for four tries,
 * or changed during the copy on all four tries. */
uint16_t st_read(uint8_t *dst, uint16_t max, uint8_t *ver);

/* The next st_read copies even if the seq is unchanged (after a re-attach). */
void     st_forget(void);

#endif
