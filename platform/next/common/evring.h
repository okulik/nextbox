/* SPDX-License-Identifier: MIT */
/* SLNX event ring, Z80 side (proto/slnx.h): portable C, built by z88dk for the Next app and by cc for the host
 * test (next/tests/test_evring.c). One producer only: the keyboard ISR (next/common/kbd.asm), or code that runs
 * with interrupts off. No apostrophes in this file: the z88dk pragma pre-pass chokes on them. */
#ifndef EVRING_H
#define EVRING_H
#include <stdint.h>

/* page: the mailbox page as mapped into Z80 space. Sets EV_HEAD and EV_DROP to 0 (the Z80 fields); EV_TAIL
 * belongs to the Pi and is left alone (mb_open zeroes the whole header before it publishes the magic). */
void    evr_init(uint8_t *page);

/* Writes the 4-byte entry at [head], then advances head (the publish: head is the last store).
 * Returns 1, or 0 when the ring is full ((uint8_t)(head + 1) == tail): then EV_DROP is incremented (it wraps). */
uint8_t evr_push(uint8_t status, uint8_t d1, uint8_t d2, uint8_t tick);

#endif
