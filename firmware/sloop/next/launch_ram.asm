; SPDX-License-Identifier: GPL-3.0-only
; launch_ram: where nbb is, the state of the launch (platform/next/common/nbboot.h nbb_t, NBB_RAM bytes): bank 5 at
; NBB_ADDR (launch.h, 0x5480), right after the launch block LV (0x5400) and up to 0x5610, under the IM2 jump at 0x5757
; (docs/next-memory.md). Not in bank 35 (SB_LAUNCH), whose code reads it: bank 35 holds its code to 8,192 bytes only
; (mapcheck: slot 7 is the window of nbboot_next.c onto the boot and ring pages), and its code and nbb do not both
; fit; and zsdcc splits the address of nbb into bytes, which z80asm refuses for a bank address. A fixed 16-bit address
; in bank 5 is always mapped, outside slot 7, and at 0x4000 or above, as esx_call wants for the registers (nbb.r) and
; the buffers. It is not zero at the start (the NEX loader leaves bank 5 as it was): launch_mode clears it.
; No apostrophes in this file.

    PUBLIC _nbb

    defc _nbb = 0x5480
