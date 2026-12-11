; SPDX-License-Identifier: GPL-3.0-only
; pages_ram: the variables and buffers of pages.c, in its screen bank SB_PAGES (bank 33), not in the resident memory:
; only the code of pages.c reads them, and main maps bank 33 (both its pages, slots 6 and 7) before every call into it
; (screens.h).
;
; - pages_ram (its pg_t) is in the section BANK_33, so zero when the app starts (the bank image): zsdcc places C data
;   in the resident data and BSS sections only, so the bytes are reserved here, as open_ram.asm does. PAGES_RAM in
;   pages.c is its size, and pages.c checks that pg_t fits in it.
; - The buffers are at fixed addresses in the second page of the bank (page 67, slot 7), past the section, which
;   mapcheck keeps within the first 8 KB (the canned build: under PG_RAM, mapcheck --limit): pages_img (SLG_MAX, where
;   pg_fetch copies bulk slot 4 with the bulk page in slot 6), pages_old (the image drawn), pages_line (80
;   cells of tile and style), pages_gcol (80 heights, 80 styles, 80 flags of the graph columns),
;   pages_tall (96) and pages_pair (26: the tall glyph cache) and pages_seq (the seq of pg_fetch, which also reads
;   and writes it with the bulk page in slot 6). They need no start value: pages.c fills each before it reads it
;   (pages_open zeroes pages_seq, the first full draw the cache). 0xF500 + 2,571 = 0xFF0B.
; No apostrophes in this file.

    SECTION BANK_33
    PUBLIC _pages_ram
    PUBLIC _pages_img
    PUBLIC _pages_old
    PUBLIC _pages_line
    PUBLIC _pages_gcol
    PUBLIC _pages_tall
    PUBLIC _pages_pair
    PUBLIC _pages_seq

_pages_ram:
    defs 48

    defc PG_RAM = 0xF500
    defc _pages_img = PG_RAM
    defc _pages_old = PG_RAM + 1024
    defc _pages_line = PG_RAM + 2048
    defc _pages_gcol = PG_RAM + 2208
    defc _pages_tall = PG_RAM + 2448
    defc _pages_pair = PG_RAM + 2544
    defc _pages_seq = PG_RAM + 2570
