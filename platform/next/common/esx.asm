; SPDX-License-Identifier: MIT
; One esxDOS call from a running app: see esx.h. No apostrophes in this file.
;
; uint8_t esx_call(uint8_t fn, esx_regs_t *r), z88dk sdcccall(0): on entry (SP) = return address, (SP+2) = fn,
; (SP+3) = r; the caller removes the arguments; the result goes in L. esx_regs_t is packed: a +0, bc +1, de +3,
; hl +5, ix +7.
; The function code is the byte after RST 0x08, so esx_call writes fn there first (this code is in RAM, at 0x4000
; or above, like everything esxDOS sees during the call).

    SECTION code_user

    PUBLIC _esx_call, _esx_mmu0, _esx_mmu1, _esx_flags

    defc ESX_FBUSY_BIT = 1          ; esx.h ESX_FBUSY = 0x02

_esx_call:
    ld hl, 2
    add hl, sp
    ld a, (hl)
    ld (esx_fn), a                  ; the byte after RST 0x08
    inc hl
    ld e, (hl)
    inc hl
    ld d, (hl)
    ld (esx_r), de
    push ix
    push iy
    ; 1. FILE BUSY
    ld hl, (_esx_flags)
    ld a, h
    or l
    jr z, ec_nobusy
    set ESX_FBUSY_BIT, (hl)
ec_nobusy:
    ; 2. interrupts off (IFF2 kept on the stack: LD A,I twice, as nr_read does), the CTC interrupts masked
    ld a, i
    jp pe, ec_iff
    ld a, i
ec_iff:
    push af
    di
    ld bc, 0x243B
    ld a, 0xC5
    out (c), a
    inc b
    in a, (c)
    ld (esx_c5), a
    nextreg 0xC5, 0x00
    ; 3. ROM 3 selected and the ROM into slots 0 and 1. NR 0x8E (nextreg.txt): bits 1-0 the ROM, bit 2 the paging
    ;    mode (0 = normal), bit 3 on a write: 0 = the RAM bank (mmu6, mmu7, ports 0x7FFD, 0xDFFD) unchanged. A
    ;    write acts as a paging port write, which also sets mmu0 = mmu1 = 0xFF (ports.txt), so the app pages go
    ;    back after the restore.
    dec b
    ld a, 0x8E
    out (c), a
    inc b
    in a, (c)
    ld (esx_8e), a
    nextreg 0x8E, 0x03              ; normal paging, ROM 3, bank unchanged
    nextreg 0x50, 0xFF
    nextreg 0x51, 0xFF
    ; 4. the registers from *r (SP walks the struct: interrupts are off), the call, the registers back into *r
    ld (esx_sp), sp
    ld hl, (esx_r)
    ld a, (hl)                      ; A
    inc hl
    ld sp, hl
    pop bc
    pop de
    pop hl
    pop ix
    ld sp, (esx_sp)
    rst 0x08
esx_fn:
    defb 0x00
    ld (esx_hl), hl
    push af
    pop hl
    ld (esx_af), hl                 ; L = F, H = A
    ld hl, (esx_r)
    ld a, (esx_af + 1)
    ld (hl), a                      ; r->a
    ld a, 9
    add hl, a                       ; the end of *r (ADD HL,A: Z80N)
    ld sp, hl
    push ix                         ; r->ix, r->hl, r->de, r->bc, downwards
    ld hl, (esx_hl)
    push hl
    push de
    push bc
    ld sp, (esx_sp)
    ; 5. the ROM selection back (bit 3 clear: the bank unchanged), the app pages, NR 0xC5, interrupts as they were
    ld a, (esx_8e)
    and 0xF7
    nextreg 0x8E, a
    ld a, (_esx_mmu0)
    nextreg 0x50, a
    ld a, (_esx_mmu1)
    nextreg 0x51, a
    ld a, (esx_c5)
    nextreg 0xC5, a
    pop af
    jp po, ec_di
    ei
ec_di:
    ; 6. FILE BUSY off
    ld hl, (_esx_flags)
    ld a, h
    or l
    jr z, ec_result
    res ESX_FBUSY_BIT, (hl)
ec_result:
    ld l, 0
    ld a, (esx_af)
    rra                             ; carry: the error
    jr nc, ec_out
    ld a, (esx_af + 1)
    ld l, a
    or a
    jr nz, ec_out
    ld l, 0xFF                      ; carry with A = 0
ec_out:
    pop iy
    pop ix
    ret

    SECTION data_user

_esx_mmu0:
    defb 0xFF
_esx_mmu1:
    defb 0xFF
_esx_flags:
    defw 0

    SECTION bss_user

esx_r:
    defs 2
esx_af:
    defs 2
esx_hl:
    defs 2
esx_sp:
    defs 2
esx_c5:
    defs 1
esx_8e:
    defs 1
