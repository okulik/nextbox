/* SPDX-License-Identifier: MIT */
/* NBNX mailbox v5: the page the Next app shares with nextboxd (spec 5.3). Plain C99 macros, no apostrophes and
 * no includes, so both z88dk (the Next app) and gcc (nextboxd) can include it.
 *
 * The app writes the header (magic last), then puts the page number in NR 0x7F. Offsets are from the start of
 * the 8 KB page; multi-byte fields are little-endian.
 *
 * Event ring: the Z80 writes entry [head] and then advances head; the Pi reads [tail, head) and then advances
 * tail. Empty when head == tail; full when (uint8_t)(head + 1) == tail (one entry stays unused).
 *
 * Command ring: follows the same rules as the event ring, modulo 64: the Z80 writes entry [head] and then
 * advances head; the Pi reads [tail, head) and then advances tail. Full when ((head + 1) & 63) == tail.
 * Each entry is seq, op, 5 argument bytes, sum. The Pi answers in REPLY_ST and REPLY_SEQ (status first). */
#ifndef NBNX_H
#define NBNX_H

#define NBNX_MAGIC0 'N'  /* ..'B','N','X' at offset 0 */
#define NBNX_MAGIC1 'B'
#define NBNX_MAGIC2 'N'
#define NBNX_MAGIC3 'X'
#define NBNX_VERSION     5
#define NBNX_OFF_VERSION 0x04   /* u8 */
#define NBNX_OFF_FLAGS   0x05   /* u8: bit0 = dev build (skip upload) */
#define NBNX_OFF_APP_HB  0x06   /* u16 LE, Z80 increments every frame */
#define NBNX_OFF_PI_HB   0x08   /* u16 LE, Pi increments every 10 ms (every 10th poll) */
#define NBNX_OFF_SESSION 0x0A   /* u16 LE, nonzero id the app picks at start; 0 = no session (every attach is new) */
#define NBNX_OFF_BULK0   0x0C   /* u8, first bulk page number, 0xFF = none */
#define NBNX_OFF_BULK1   0x0D   /* u8, second bulk page number, 0xFF = none */
#define NBNX_OFF_TICK    0x0E   /* u16 LE, the Z80 1 ms tick, written by the keyboard ISR */
#define NBNX_OFF_EV_HEAD 0x10   /* u8, written by Z80 only */
#define NBNX_OFF_EV_TAIL 0x11   /* u8, written by Pi only */
#define NBNX_OFF_EV_DROP 0x12   /* u8, Z80 overflow counter (wraps) */
#define NBNX_OFF_EVRING  0x100  /* 256 entries x 4 bytes: status, data1, data2, tick */
#define NBNX_EV_ON  0x90        /* | track (0..3) */
#define NBNX_EV_OFF 0x80        /* | track */
#define NBNX_EV_CTL 0xB0        /* | track: a hold key changed; data1 0, data2 the flags byte with the hold bits */
#define NBNX_OFF_CMD_HEAD  0x13 /* u8, written by Z80 only */
#define NBNX_OFF_CMD_TAIL  0x14 /* u8, written by Pi only */
#define NBNX_OFF_REPLY_ST  0x15 /* u8, Pi: status of the last command; written before REPLY_SEQ */
#define NBNX_OFF_REPLY_SEQ 0x16 /* u8, Pi: seq of the last command answered */
#define NBNX_OFF_FWID      0x18 /* firmware id, NBNX_FWID_LEN bytes */
#define NBNX_FWID_LEN      8
#define NBNX_HDR_LEN       0x20 /* header length: what nextboxd reads and checks */

#define NBNX_OFF_CMDRING   0x500 /* 64 entries x 8 bytes: seq, op, a0..a4, sum */
#define NBNX_CMD_N         64
#define NBNX_CMD_LEN       8
#define NBNX_CMD_SUM_SEED  0x5A  /* sum = (seed + every other byte of the entry) & 0xFF */
#define NBNX_OP_PING       0x00  /* the op owned by the platform; modules use 0x10 and up */

#define NBNX_RS_OK         0
#define NBNX_RS_BADOP      1
#define NBNX_RS_BADARG     2
#define NBNX_RS_BADSUM     3
#define NBNX_RS_DROPPED    4     /* written at attach for commands that came before it */

/* State block: the Pi writes it, the Z80 copies it. STATE_SEQ is odd while the Pi writes. */
#define NBNX_OFF_STATE_SEQ 0x700 /* u8 */
#define NBNX_OFF_STATE_LEN 0x701 /* u16 LE */
#define NBNX_OFF_STATE_VER 0x703 /* u8, the module layout version */
#define NBNX_OFF_STATE     0x710
#define NBNX_STATE_MAX     2048

/* Bulk area: the two bulk pages, 16 KB, as 8 slots of NBNX_BULK_SLOT bytes. Slot k is at byte k * 2048: page BULK0
 * for slots 0-3, BULK1 for slots 4-7. Slot header: seq u8 (odd while the Pi writes), ver u8, len u16 LE; the data
 * follows, up to NBNX_BULK_SLOT - NBNX_BULK_HDR bytes. The Pi writes at most NBNX_BULK_CHUNK data bytes per poll. */
#define NBNX_BULK_SLOT   2048
#define NBNX_BULK_HDR    4
#define NBNX_BULK_SLOTS  8
#define NBNX_BULK_CHUNK  128
#define NBNX_SLOT_SEQ    0
#define NBNX_SLOT_VER    1
#define NBNX_SLOT_LEN    2

#define NBNX_FLAG_DEV    0x01
#define NBNX_FLAG_FBUSY  0x02   /* FILE BUSY: the Next is inside an esxDOS call (the heartbeat may stall) */

/* File block (v4), in the control page just after the header: three file pages and the sequence of the file area.
 * The image lies across the pages: byte i is in page FILE[i / 8192] at offset i % 8192. A write, by either side:
 * F_SEQ odd; the image; LEN, CRC, KIND and WHO; then F_SEQ even, in a write of its own, last. */
#define NBNX_OFF_FILE0   0x20   /* u8 page numbers, 0xFF = none */
#define NBNX_OFF_FILE1   0x21
#define NBNX_OFF_FILE2   0x22
#define NBNX_OFF_F_SEQ   0x23   /* u8, odd while a side writes the area or its fields */
#define NBNX_OFF_F_WHO   0x24   /* u8, NBNX_FW_* */
#define NBNX_OFF_F_KIND  0x25   /* u8, the module kind of image */
#define NBNX_OFF_F_LEN   0x26   /* u16 LE */
#define NBNX_OFF_F_CRC   0x28   /* u32 LE, CRC-32 (IEEE 802.3, reflected, init and final xor 0xFFFFFFFF) */
#define NBNX_FW_NONE     0
#define NBNX_FW_PI       1      /* the Pi wrote the image */
#define NBNX_FW_NEXT     2      /* the Next wrote it */
#define NBNX_FILE_PAGES  3
#define NBNX_FILE_PAGE   8192
#define NBNX_FILE_MAX    24576
#define NBNX_FILE_CHUNK  128    /* the most the Pi writes or reads in the file area per poll */

#endif
