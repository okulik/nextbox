; SPDX-License-Identifier: GPL-3.0-only
; home_ram: the variables and buffers of home.c, in its screen bank SB_HOME (bank 34), not in the resident memory:
; only the code of home.c reads them, and main maps bank 34 (both its pages, slots 6 and 7) before every call into it
; (screens.h).
;
; - home_ram (its hm_t) is in the section BANK_34, so zero when the app starts (the bank image): zsdcc places C data
;   in the resident data and BSS sections only, so the bytes are reserved here, as pages_ram.asm does. HOME_RAM in
;   home.c is its size, and home.c checks that hm_t fits in it.
; - The buffers are at fixed addresses in the second page of the bank (page 69, slot 7), past the section, which
;   mapcheck keeps under HM_RAM (15,360 bytes; pg_fetch maps the bulk page into slot 6): home_img (600 bytes, where
;   pg_fetch copies bulk slot 4: the image of HOME is 8 + 4 x 144 = 584), home_line (80 cells of tile and style) and
;   home_seq (the seq of pg_fetch, which also reads and writes it with the bulk page in slot 6) and home_ring (the
;   ring of the DEV MODE hold, 60 bytes). They need no start value: home.c fills each before it reads it (home_open
;   zeroes home_seq). 0xFC00 + 821 = 0xFF35.
; No apostrophes in this file.

    SECTION BANK_34
    PUBLIC _home_ram
    PUBLIC _home_img
    PUBLIC _home_line
    PUBLIC _home_seq
    PUBLIC _home_ring

_home_ram:
    defs 42

    defc HM_RAM = 0xFC00
    defc _home_img = HM_RAM
    defc _home_line = HM_RAM + 600
    defc _home_seq = HM_RAM + 760
    defc _home_ring = HM_RAM + 761
