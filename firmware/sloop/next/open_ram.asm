; SPDX-License-Identifier: GPL-3.0-only
; open_ram: the variables of open.c (its op_t: the registers of an esxDOS call, the key-help line, the listing and
; its cursor, the AGAIN asked, and a buffer for a folder entry, a path or a header) in the screen bank SB_OPEN (bank
; 32, z88dk section BANK_32), not in the resident memory: only the code of open.c reads them, and main maps bank 32
; before every call into it (screens.h). zsdcc places C data in the resident data and BSS sections only, so the bytes
; are reserved here, as files_ram.asm does; they are zeros in the bank image, so zero when the app starts. OPEN_RAM in
; open.c is the size of open_ram, and open.c checks that op_t fits in it. The registers and the buffer are at 0x4000
; or above, as esx_call needs. saveas_ram: the variables of saveas.c (its sa_t, SAVEAS_RAM in saveas.c), the same way.
; No apostrophes in this file.

    SECTION BANK_32
    PUBLIC _open_ram
    PUBLIC _saveas_ram

_open_ram:
    defs 324

_saveas_ram:
    defs 13
