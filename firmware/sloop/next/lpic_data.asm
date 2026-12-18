; SPDX-License-Identifier: GPL-3.0-only
; lpic_data: the header picture (tools/gen_pic.py, module.mk NB_PIC_GEN) as banks 37, 38 and 39 of the NEX, 64 lines
; of 256 bytes each, one byte a pixel (lpic.h LPIC_BANK): the lines lpic_copy copies into the install buffer, and the
; banks the splash shows as they are. In a build with the picture only (next/app.mk PICTURE): mapcheck checks the
; three sections. z80asm finds the files in the dir of the generated headers: the PICTURE block of next/app.mk gives
; the assembler -Ca-I$(ZGEN) (zcc does not pass its C -I on to z80asm).
; No apostrophes in this file.

    SECTION BANK_37
    BINARY "nextbox_pic0.bin"

    SECTION BANK_38
    BINARY "nextbox_pic1.bin"

    SECTION BANK_39
    BINARY "nextbox_pic2.bin"
