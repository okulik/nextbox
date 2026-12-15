; SPDX-License-Identifier: GPL-3.0-only
; lfiles_ram: the buffer of the files step (lfiles.c, nbfiles.h NBF_BUF), in its bank SB_LFILES (bank 25), not in the
; resident memory or bank 5: only the code of lfiles.c (with nbfiles.c and nbfiles_next.c) reads and writes it, and
; main maps bank 25 (both its pages, slots 6 and 7) before every call into it; the esxDOS calls of the step keep
; slots 6 and 7 (esx.h), so the buffer is in reach during them.
;
; It is at a fixed address in the second page of the bank (page 51, slot 7), past the section, which mapcheck keeps
; under LF_RAM (15,872 bytes), as home_ram.asm does: a plain 16-bit address, as nbfiles.c takes the high byte of the
; buffer address (zsdcc writes that as the address / 256, which z80asm refuses for a bank address). 512 bytes
; (NBF_CHUNK: the reads and writes of a file, and the .TMP name between them), 0xFE00-0xFFFF; no start value is
; needed: nbfiles.c fills it before it reads it, and nothing else in the bank uses those bytes.
; No apostrophes in this file.

    SECTION BANK_25
    PUBLIC _lfiles_buf

    defc LF_RAM = 0xFE00
    defc _lfiles_buf = LF_RAM
