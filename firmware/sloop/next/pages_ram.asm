; SPDX-License-Identifier: GPL-3.0-only
; pages_ram: the page image and the variables of pages.c (its pg_t) in the screen bank SB_PAGES (bank 33, z88dk
; section BANK_33), not in the resident memory: only the code of pages.c reads them, and main maps bank 33 before every
; call into it (screens.h). zsdcc places C data in the resident data and BSS sections only, so the bytes are reserved
; here, as open_ram.asm does; they are zeros in the bank image, so zero when the app starts. The image (SLG_MAX bytes,
; proto/sloop_page.h) is where pg_fetch copies bulk slot 4: in slot 6 (bank 33 holds at most 8 KB, mapcheck), since
; pg_fetch maps the second bulk page into slot 7 for the copy. PAGES_RAM in pages.c is the size of pages_ram, and
; pages.c checks that pg_t fits in it. No apostrophes in this file.

    SECTION BANK_33
    PUBLIC _pages_img
    PUBLIC _pages_ram

_pages_img:
    defs 1024

_pages_ram:
    defs 32
