/* SPDX-License-Identifier: MIT */
/* SLNX mailbox v2, Next side (proto/slnx.h). No apostrophes in this file (z88dk pragma pre-pass). */
#ifndef MAILBOX_H
#define MAILBOX_H
#include <stdint.h>

#define MB_SLOT 3
#define MB ((volatile uint8_t *)0x6000)    /* the mailbox page, mapped at MMU slot 3 by mb_open */

/* One 8 KB page from NextZXOS, mapped at MB; header written (version 2, fwid, magic last), the event ring, command
 * ring and state reader pointed at it, Pi SPI slave and Pi I2S on, the page in NR 0x7F. fwid is the firmware id
 * (NULL for a generic app; at most 8 chars, NUL padded). It avoids the pages of pages.h, including the banks of
 * the NEX the app was loaded from. Returns the page, or 0xFF if NextZXOS has none to give. Call it before kbd_start. */
uint8_t mb_open(const char *fwid);
/* Clears the magic and NR 0x7F (nextboxd detaches: "magic"). The page stays allocated: callers reset next. */
void    mb_close(void);

#endif
