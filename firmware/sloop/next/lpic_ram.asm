; SPDX-License-Identifier: GPL-3.0-only
; lpic_ram: the line buffer of lpic_copy, the flag lpic_run of lpic_copper and the state of the install screen
; (lpic.c), in their bank SB_LSCREEN (bank 36), not in the resident memory: only the code of lpic.c reads and writes
; them, and main maps bank 36 before every call into it (screens.h).
;
; lpic_copy maps a page of the picture into MMU slot 7, copies a line (256 bytes) here, maps a page of the install
; buffer there and copies the line in. So the buffer must stay in slot 6, the first page of the bank (page 72): it is
; bytes of the section, which mapcheck holds to 8,192 bytes, not a fixed address in the second page as home_ram.asm
; puts its buffers. No start value is needed: lpic_copy fills it before it reads it. lpic_run is 1 while the copper
; runs a list of lpic_copper: 0 in the bank image when the app starts, and lpic_hide clears it.
;
; The state of the install screen (lpic_frame): lpic_n, the lines shown; lpic_last, the phase of the last frame;
; lpic_off, the place of the lead-in pattern; lpic_seed, the xorshift of the data bands; lpic_ok, 1 when the picture
; may use the install buffer. lpic_frame sets them all on the first frame of the screen.
;
; The state of the splash (lpic_splash_begin sets it): lpic_sp_n, the frames counted; lpic_sp_end, 1 once the picture
; ended; lpic_sp_flags, kbd_flags as it was, restored at the end; lpic_sp_arm, 1 once every key was seen up (a press
; may skip from then on).
;
; lpic_cop, the copper list lpic_frame builds each frame (LPIC_COP_MAX instructions, 1,024 bytes), is at a fixed
; address in the second page of the bank (page 73, slot 7), past the section, which mapcheck keeps under 8,192 bytes:
; not on the stack (about 1.8 KB, docs/next-memory.md), and not in the section, where it would take an eighth of it.
; lpic_copy and lpic_clear map other pages into slot 7 only while they run and put page 73 back after it, and the
; list is built and read (lpic_bands, lpic_copper) outside them. No start value is needed: lpic_bands fills it.
; No apostrophes in this file.

    SECTION BANK_36
    PUBLIC _lpic_buf
    PUBLIC _lpic_run
    PUBLIC _lpic_n
    PUBLIC _lpic_last
    PUBLIC _lpic_off
    PUBLIC _lpic_ok
    PUBLIC _lpic_seed
    PUBLIC _lpic_sp_n
    PUBLIC _lpic_sp_end
    PUBLIC _lpic_sp_flags
    PUBLIC _lpic_sp_arm
    PUBLIC _lpic_cop

_lpic_buf:
    defs 256
_lpic_run:
    defs 1
_lpic_n:
    defs 1
_lpic_last:
    defs 1
_lpic_off:
    defs 1
_lpic_ok:
    defs 1
_lpic_seed:
    defs 2
_lpic_sp_n:
    defs 1
_lpic_sp_end:
    defs 1
_lpic_sp_flags:
    defs 1
_lpic_sp_arm:
    defs 1

    defc _lpic_cop = 0xE000
