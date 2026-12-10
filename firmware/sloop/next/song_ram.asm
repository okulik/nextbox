; SPDX-License-Identifier: GPL-3.0-only
; song_ram: the variables of savel.c (its sv_t: the key-help line of the bank, the screen the SAVE layer came from,
; the AGAIN: NEW SONG timer), of song.c (the dial framed as drawn) and of the layers of plan 5a (lpunch.c lay_t: the
; help message and its timer, the dial framed as drawn; keybed.c kb_t: what ROLL and KEY drew) in the screen bank
; SB_SONG (bank 30, z88dk section BANK_30), not in the resident memory: only the code of bank 30 reads them, and main
; maps bank 30 before every call into it (screens.h). zsdcc places C data in the resident data and BSS sections only (no bssseg
; pragma), so the bytes are reserved here, as erase_ram.asm does; they are zeros in the bank image, so zero when the
; app starts. SONG_RAM in savel.c is the size of song_ram, and savel.c checks that sv_t fits in it; LAY_RAM in
; lpunch.c is the size of lay_ram, checked the same way, and KB_RAM in keybed.c the size of kb_ram. No apostrophes
; in this file.

    SECTION BANK_30
    PUBLIC _song_ram
    PUBLIC _song_fsel
    PUBLIC _lay_ram
    PUBLIC _kb_ram

_song_ram:
    defs 16
_song_fsel:
    defs 1
_lay_ram:
    defs 5
_kb_ram:
    defs 17
