; SPDX-License-Identifier: MIT
; bank5test screen: the ULA screen image stored in NEX bank 5 (offset 0 = 0x4000).
; Bitmap: vertical stripes (0xAA). Attributes: row r has paper r%8, ink (r+4)%8,
; BRIGHT on odd rows. If nxdev push routes bank 5 to the ULA BRAM, this is what
; the Next shows after the push (the program itself never touches the screen).

SECTION BANK_5
PUBLIC _bank5_screen
_bank5_screen:
    defs 6144, $AA
    defs 32, $04        ; row 0
    defs 32, $4D        ; row 1
    defs 32, $16        ; row 2
    defs 32, $5F        ; row 3
    defs 32, $20        ; row 4
    defs 32, $69        ; row 5
    defs 32, $32        ; row 6
    defs 32, $7B        ; row 7
    defs 32, $04        ; row 8
    defs 32, $4D        ; row 9
    defs 32, $16        ; row 10
    defs 32, $5F        ; row 11
    defs 32, $20        ; row 12
    defs 32, $69        ; row 13
    defs 32, $32        ; row 14
    defs 32, $7B        ; row 15
    defs 32, $04        ; row 16
    defs 32, $4D        ; row 17
    defs 32, $16        ; row 18
    defs 32, $5F        ; row 19
    defs 32, $20        ; row 20
    defs 32, $69        ; row 21
    defs 32, $32        ; row 22
    defs 32, $7B        ; row 23
