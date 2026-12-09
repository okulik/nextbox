; SPDX-License-Identifier: GPL-3.0-only
; tracks_ram: ring_at of tracks.c (the first ring pixel at each pseudo-angle, ARC + 2 = 194 bytes) in the screen
; bank SB_TRACKS (bank 24, z88dk section BANK_24), not in the resident memory (plan 4 T9: 194 resident bytes
; back). Only the code of tracks.c reads it, with bank 24 mapped; ring_init fills it once, on the first full draw
; of TRACKS. zsdcc places C data in the resident data and BSS sections only (no bssseg pragma), so the bytes are
; reserved here, as erase_ram.asm does. No apostrophes in this file.

    SECTION BANK_24
    PUBLIC _ring_at

_ring_at:
    defs 194                    ; ARC + 2 in tracks.c (TRACKS_RAM there checks it)
