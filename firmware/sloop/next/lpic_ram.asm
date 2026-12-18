; SPDX-License-Identifier: GPL-3.0-only
; lpic_ram: the line buffer of lpic_copy (lpic.c), in its bank SB_LSCREEN (bank 36), not in the resident memory: only
; the code of lpic.c reads and writes it, and main maps bank 36 before every call into it (screens.h).
;
; lpic_copy maps a page of the picture into MMU slot 7, copies a line (256 bytes) here, maps a page of the install
; buffer there and copies the line in. So the buffer must stay in slot 6, the first page of the bank (page 72): it is
; bytes of the section, which mapcheck holds to 8,192 bytes, not a fixed address in the second page as home_ram.asm
; puts its buffers. No start value is needed: lpic_copy fills it before it reads it.
; No apostrophes in this file.

    SECTION BANK_36
    PUBLIC _lpic_buf

_lpic_buf:
    defs 256
