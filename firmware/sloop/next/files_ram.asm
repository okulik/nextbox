; SPDX-License-Identifier: GPL-3.0-only
; files_ram: the variables of files.c (its fs_t: the registers of an esxDOS call, the job and its steps, the song
; name in full and the path) in the bank SB_FILES (bank 31, z88dk section BANK_31), not in the resident memory: only
; the code of files.c reads them, and main maps bank 31 before every call into it (screens.h). zsdcc places C data in
; the resident data and BSS sections only, so the bytes are reserved here, as song_ram.asm does; they are zeros in the
; bank image (files_start clears them anyway). FILES_RAM in files.c is the size of files_ram, and files.c checks that
; it is the size of fs_t. The registers are at 0x4000 or above, as esx_call needs. No apostrophes in this file.

    SECTION BANK_31
    PUBLIC _files_ram, _files_tm

_files_ram:
    defs 602

; files_tm (files.h files_tm_t): the timing of the file job, read by pidbg (tools/filesmoke.py); FILES_TM in files.c
_files_tm:
    defs 34
