/* SPDX-License-Identifier: MIT */
/* SLNX command ring, Z80 side (proto/slnx.h): portable C, built by z88dk and by cc for the host test
 * (next/tests/test_cmdring.c). One producer only. No apostrophes in this file (z88dk pragma pre-pass). */
#ifndef CMDRING_H
#define CMDRING_H
#include <stdint.h>

/* page: the mailbox page as mapped into Z80 space. Zeroes CMD_HEAD and the seq counter. */
void    cr_init(uint8_t *page);

/* Writes the entry at [head] (seq, op, a5[0..4], sum), then advances head (the publish).
 * Returns the seq of the command (1..255, never 0), or 0 when the ring is full. */
uint8_t cr_send(uint8_t op, const uint8_t *a5);

/* Returns 1 once REPLY_SEQ has reached seq (8-bit modular order) and sets *status; 0 if not yet, or if
 * REPLY_SEQ changed while it was read. The reply area holds only the latest reply, so *status is reliable
 * only when at most one command is outstanding: with several in flight it may belong to a later command
 * (the Pi writes REPLY_ST for n+1 before REPLY_SEQ, and a read in between pairs the old seq with the new
 * status). Apps must not block on replies. */
uint8_t cr_done(uint8_t seq, uint8_t *status);

/* The number of free entries. */
uint8_t cr_free(void);

#endif
