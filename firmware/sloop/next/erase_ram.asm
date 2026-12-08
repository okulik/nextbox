; SPDX-License-Identifier: GPL-3.0-only
; erase_ram: the variables of erase.c (its er_t) in the screen bank SB_LAYERS (bank 26, z88dk section BANK_26), not
; in the resident memory: only the code of erase.c reads them, and main maps bank 26 before every call into it
; (screens.h). zsdcc places C data in the resident data and BSS sections only (no bssseg pragma), so the bytes are
; reserved here; they are zeros in the bank image, so zero when the app starts. ERASE_RAM in erase.c is this size,
; and erase.c checks that er_t fits in it. No apostrophes in this file.

    SECTION BANK_26
    PUBLIC _erase_ram

_erase_ram:
    defs 40
