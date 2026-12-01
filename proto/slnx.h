/* SPDX-License-Identifier: GPL-3.0-only */
/* SLNX mailbox v1: the page the Next app shares with sloopd (spec 5.3). Plain C99 macros, no apostrophes and
 * no includes, so both z88dk (the Next app) and gcc (sloopd) can include it.
 *
 * The app writes the header (magic last), then puts the page number in NR 0x7F. Offsets are from the start of
 * the 8 KB page; multi-byte fields are little-endian.
 *
 * Event ring: the Z80 writes entry [head] and then advances head; the Pi reads [tail, head) and then advances
 * tail. Empty when head == tail; full when (uint8_t)(head + 1) == tail (one entry stays unused). */
#ifndef SLNX_H
#define SLNX_H

#define SLNX_MAGIC0 'S'  /* ..'L','N','X' at offset 0 */
#define SLNX_MAGIC1 'L'
#define SLNX_MAGIC2 'N'
#define SLNX_MAGIC3 'X'
#define SLNX_VERSION     1
#define SLNX_OFF_VERSION 0x04   /* u8 */
#define SLNX_OFF_FLAGS   0x05   /* u8: bit0 = dev build (skip upload) */
#define SLNX_OFF_APP_HB  0x06   /* u16 LE, Z80 increments every frame */
#define SLNX_OFF_PI_HB   0x08   /* u16 LE, Pi increments every 10 ms (every 10th poll) */
#define SLNX_OFF_EV_HEAD 0x10   /* u8, written by Z80 only */
#define SLNX_OFF_EV_TAIL 0x11   /* u8, written by Pi only */
#define SLNX_OFF_EV_DROP 0x12   /* u8, Z80 overflow counter (wraps) */
#define SLNX_OFF_EVRING  0x100  /* 256 entries x 4 bytes: status, data1, data2, tick */
#define SLNX_EV_ON  0x90        /* | track (0..3) */
#define SLNX_EV_OFF 0x80        /* | track */
/* Plan 2 adds the command ring, reply and state block after 0x500 and pages 1-2 (bulk). */

#define SLNX_HDR_LEN     8      /* magic, version, flags, APP_HB: what sloopd checks */
#define SLNX_FLAG_DEV    0x01

#endif
