/* SPDX-License-Identifier: MIT */
/* NBNX mailbox v5, Next side (proto/nbnx.h). No apostrophes in this file (z88dk pragma pre-pass). */
#ifndef MAILBOX_H
#define MAILBOX_H
#include <stdint.h>

/* The MMU slot of the mailbox page and its address: slot 3 (0x6000) unless the app builds every file that includes
 * this header with -DMB_SLOT=n (a single digit; MB follows it, or -DMB as well). An app that needs all of bank 5 at
 * 0x4000-0x7FFF moves the mailbox. Slots 0 and 1 hide the ROM, so mb_open then returns with interrupts off (the
 * ROM IM1 handler must not run), and kbd_start turns them on. */
#ifndef MB_SLOT
#define MB_SLOT 3
#endif
#ifndef MB
#define MB ((volatile uint8_t *)((uint16_t)(MB_SLOT) << 13))   /* the mailbox page, mapped at MB_SLOT by mb_open */
#endif

/* One 8 KB page from NextZXOS, mapped at MB; header written (version 5, a nonzero session id, fwid, the two bulk pages, magic last), the event ring, command
 * ring and state reader pointed at it, Pi SPI slave and Pi I2S on, the page in NR 0x7F. fwid is the firmware id
 * (NULL for a generic app; at most 8 chars, NUL padded). It avoids the pages of pages.h, including the banks of
 * the NEX the app was loaded from. Returns the page, or 0xFF if NextZXOS has none to give. Call it before kbd_start.
 * The session id (mb_session) is the low bytes of the video line (NR 0x1E/0x1F) mixed with the Z80 R register and
 * the page number, retried while zero. Two more pages, under the same rules, go to BULK0 and BULK1 (mb_bulk; 0xFF
 * if NextZXOS has none: the app still runs); the slot headers in them are cleared. mb_open sets kbd_tick_out. In the
 * emulator mode of a dev build every page here comes from pg_emu_next (pages.h), not NextZXOS (mailbox.c mb_alloc). */
uint8_t mb_open(const char *fwid);
/* One more 8 KB page under the same rules as the mailbox page, 0xFF if none. Only after a successful mb_open and
 * before kbd_start. With MB_SLOT below 2 it maps the ROM back into that slot for the NextZXOS call, then the mailbox
 * page again, and returns with interrupts off, as mb_open does. */
uint8_t mb_alloc_page(void);
extern uint8_t  mb_bulk[2];    /* the two bulk pages (0xFF = none) */
/* The mailbox also allocates three file pages under the same rules, into FILE0-FILE2 (mb_file; 0xFF if NextZXOS has
 * none: the app still runs, and its files say NO MEMORY). mb_open clears the file block (F_SEQ 0, F_WHO none) before
 * the magic. */
extern uint8_t  mb_file[3];    /* the three file pages (0xFF = none) */
extern uint16_t mb_session;    /* the session id in the header */
/* The bank table of the NEX the app was loaded from (PG_NEX_BANKS bytes), when it read it from its own file (a
 * release, nbboot.h nbb_probe): set before mb_open, which then avoids those banks and treats NR 0x7F as no dev page
 * (no launcher page holds a header). NULL by default: the table comes from the dev page of NR 0x7F. */
extern const uint8_t *mb_nex_banks;
/* Clears the magic and NR 0x7F (nextboxd detaches: "magic"). The page stays allocated: callers reset next. */
void    mb_close(void);

#endif
