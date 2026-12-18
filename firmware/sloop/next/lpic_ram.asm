; SPDX-License-Identifier: GPL-3.0-only
; lpic_ram: the line buffer of lpic_copy and the flag lpic_run of lpic_copper (lpic.c), in their bank SB_LSCREEN
; (bank 36), not in the resident memory: only the code of lpic.c reads and writes them, and main maps bank 36 before
; every call into it (screens.h).
;
; lpic_copy maps a page of the picture into MMU slot 7, copies a line (256 bytes) here, maps a page of the install
; buffer there and copies the line in. So the buffer must stay in slot 6, the first page of the bank (page 72): it is
; bytes of the section, which mapcheck holds to 8,192 bytes, not a fixed address in the second page as home_ram.asm
; puts its buffers. No start value is needed: lpic_copy fills it before it reads it. lpic_run is 1 while the copper
; runs a list of lpic_copper: 0 in the bank image when the app starts, and lpic_hide clears it.
; No apostrophes in this file.

    SECTION BANK_36
    PUBLIC _lpic_buf
    PUBLIC _lpic_run

_lpic_buf:
    defs 256
_lpic_run:
    defs 1
