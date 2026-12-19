/* SPDX-License-Identifier: MIT */
/* Which 8 KB pages the app may take from NextZXOS for a mailbox, staging or bulk page. Portable C, built by z88dk
 * and by cc for the host test (next/tests/test_pages.c). No apostrophes in this file (z88dk pragma pre-pass). */
#ifndef PAGES_H
#define PAGES_H
#include <stdint.h>
#include <stddef.h>

#define PG_NEX_BANKS 112   /* the NEX header bank table: one byte per 16 KB bank, at header offset 18 */

/* 1 if page p may be used, 0 for: 10, 11, 14 (the ULA BRAM: the Pi sees an SRAM copy the CPU does not use);
 * 32 and 40-43 (AlpineNext: doorbell, .xspi staging); dev (the launcher page, 0xFF = none); 224 and up (past the
 * end of the 2 MB SRAM); and either page 2b, 2b+1 of a bank b with banks[b] != 0 (the NEX the app was loaded
 * from). banks is the 112-byte table, or NULL when unknown. */
uint8_t pg_ok(uint8_t p, uint8_t dev, const uint8_t *banks);

/* The emulator mode of a dev build (NB_EMU, mailbox.c mb_alloc): pages handed out from PG_EMU_FIRST upward,
 * without NextZXOS. pg_emu_next is the first page p >= from with pg_ok(p, dev, banks), or 0xFF when none is below
 * 224. Built for the Next only with NB_EMU (the host test always has it). */
#define PG_EMU_FIRST 120
uint8_t pg_emu_next(uint8_t from, uint8_t dev, const uint8_t *banks);

#ifdef __SDCC
/* (pages_next.c) The bank table of the app NEX, from the launcher copy of its header (offset 0x200 of the dev page, which must
 * start with the bytes N e x t); copied to a static buffer. NULL when dev is 0xFF or the header is not there. MMU slot 3 is
 * mapped briefly and put back. Use nr_read, not ZXN_READ_REG (see kbd.h). */
const uint8_t *pg_dev_banks(uint8_t dev);
/* (pages_next.c) The buffer pg_dev_banks fills. A release fills it from its own NEX header instead (nbboot.h
 * nbb_probe) and points mb_nex_banks (mailbox.h) at it. */
extern uint8_t pg_banks[PG_NEX_BANKS];
#endif

#endif
