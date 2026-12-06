/* SPDX-License-Identifier: MIT */
/* SLNX bulk slot reader, Z80 side (proto/slnx.h): portable C, built by z88dk and by cc for the host test
 * (next/tests/test_bulk.c). No apostrophes in this file (z88dk pragma pre-pass). */
#ifndef BULK_H
#define BULK_H
#include <stdint.h>

/* Copies one bulk slot (header and data, see SLNX_BULK_*) into dst, at most max data bytes. Returns 1 and sets
 * *seq_out and *len_out when the slot seq is even, nonzero, differs from last_seq, len <= max, and seq reads the
 * same after the copy (the Pi did not write meanwhile). Otherwise returns 0 and leaves *seq_out and *len_out
 * alone; dst may hold partial data then. A slot the Pi rewrote comes back on a later call. */
uint8_t bk_copy(const volatile uint8_t *slot, uint8_t *dst, uint16_t max, uint8_t last_seq, uint8_t *seq_out,
                uint16_t *len_out);

#ifdef BK_TEST
extern void (*bk_test_mid)(void);   /* host test hook: runs between the data copy and the second seq read */
#endif

#endif
