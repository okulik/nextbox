; SPDX-License-Identifier: GPL-3.0-only
; model_ram: the two buffers of the state read (main.c read_state) in the bank of model.c (SB_MODEL, bank 27,
; z88dk section BANK_27), not in the resident memory (plan 4 T9: 496 resident bytes back). read_state maps bank
; 27 before it reads the state block into model_buf (st_read), decodes it into model_next (sl_decode) and diffs
; and copies it (sl_diff, then into app_view); nothing else uses them. zsdcc places C data in the resident data
; and BSS sections only (no bssseg pragma), so the bytes are reserved here, as erase_ram.asm does; main.c checks
; that SLS_LEN and sl_view_t fit. No apostrophes in this file.

    SECTION BANK_27
    PUBLIC _model_buf
    PUBLIC _model_next

_model_buf:
    defs 292                    ; MODEL_BUF in main.c: at least SLS_LEN
_model_next:
    defs 204                    ; MODEL_NEXT in main.c: at least sizeof (sl_view_t)
