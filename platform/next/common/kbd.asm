; SPDX-License-Identifier: MIT
; 1 kHz keyboard scan for the nextbox Next apps: see kbd.h. No apostrophes in this file.
;
; CTC channel 0 interrupts at 28 MHz / 256 / 109 = 1003.4 Hz (measured on the KS3: 1003.4 Hz) in IM 2, pulse mode
; (the vector byte is not defined, so the table is 257 bytes of 0xFD and every vector lands on the JP at 0xFDFD).
; Pulse mode, not hardware IM2 mode (NR 0xC0 bit 0), so the DZRP bridge can still step off a breakpoint: in hardware
; mode the request is held while the Pi has the CPU paused, and every single step enters the ISR (Task 13 report).
; The price: a pulse that comes while interrupts are off is lost. Busy-polling nr_read lost about 5 % of them, so
; main code must keep its DI windows rare (spike.c waits for a tick between raster reads). The ISR:
;   - bumps kbd_ticks;
;   - scans the 8 half-rows of port 0xFE and NR 0xB0/0xB1 into kbd_st (pairs: previous raw scan, debounced);
;     a key changes state when two scans in a row agree on the new value (about 2 ms);
;   - on a change of a piano key (spec 5.4: Z S X D C V G B H N J M, Q 2 W 3 E R 5 T 6 Y 7 U) calls evr_push:
;     note on (0x90, kbd_base + offset, KBD_VEL, tick) or note off (0x80, the note it switched on, 0, tick),
;     track 0; on every note on it also toggles the beeper (port 0xFE bit 4), the reference click of spike 1c.
; Cost without a key change: about 1,300 T-states (46 us at 28 MHz; see the report of Task 13), interrupts off.
;
; evr_push is C (common/evring.c), compiled by zsdcc with the stack calling convention (__sdcccall(0)): the
; caller pushes the arguments right to left, one byte each for uint8_t (push af / inc sp), and removes them;
; the result is in L. It may change AF, BC, DE, HL; it keeps IX; IY is reserved (sdcc_iy).

    SECTION code_user

    PUBLIC _kbd_start, _kbd_stop, _nr_read, _nr_write16
    PUBLIC _kbd_st, _kbd_ticks, _kbd_base, _kbd_fe, _kbd_map
    EXTERN _evr_push

    defc IM2_TABLE = 0xFE00         ; 257 bytes up to 0xFF00, in bank 0 (page 1, MMU slot 7)
    defc IM2_JP    = 0xFDFD         ; JP kbd_isr
    defc CTC0      = 0x183B
    defc CTC_TC    = 109
    defc KBD_VEL   = 100
    defc EV_ON     = 0x90           ; SLNX_EV_ON | track 0
    defc EV_OFF    = 0x80

kbd_isr:
    push af
    push bc
    push de
    push hl
    ld hl, (_kbd_ticks)
    inc hl
    ld (_kbd_ticks), hl
    ld hl, _kbd_st
    ld bc, 0xFEFE                   ; B walks FE FD FB F7 EF DF BF 7F
isr_row:
    in a, (c)
    cpl
    and 0x1F                        ; 1 = held
    ; debounce, inline copy of deb_row
    ld d, a
    xor (hl)                        ; x = raw ^ previous raw (bits still moving)
    ld (hl), d
    inc hl
    cpl
    ld e, a
    ld a, d
    xor (hl)                        ; raw ^ debounced
    and e                           ; changes: differ from the debounced state and stable for 2 scans
    call nz, key_changes
    inc hl
    rlc b
    jr c, isr_row
    ld bc, 0x243B
    ld a, 0xB0
    out (c), a
    inc b
    in a, (c)
    call deb_row
    dec b
    ld a, 0xB1
    out (c), a
    inc b
    in a, (c)
    call deb_row
    pop hl
    pop de
    pop bc
    pop af
    ei
    reti

; A = raw row (1 = held), HL -> its pair in kbd_st. Leaves HL -> the next pair; keeps BC.
deb_row:
    ld d, a
    xor (hl)
    ld (hl), d
    inc hl
    cpl
    ld e, a
    ld a, d
    xor (hl)
    and e
    call nz, key_changes
    inc hl
    ret

; A = changed bits (not 0), HL -> the debounced byte of the row. Updates it and pushes the piano events.
; Keeps BC and HL.
key_changes:
    push bc
    push hl
    ld e, a                         ; E = changes
    xor (hl)
    ld (hl), a
    ld d, a                         ; D = new debounced state
    push de
    ld de, _kbd_st + 1
    or a
    sbc hl, de                      ; L = 2 * row
    pop de
    ld a, l
    cp 2 * 8
    jr nc, kc_done                  ; NR 0xB0/0xB1: no piano keys
    rrca                            ; A = row (L is even)
    ld c, a
    add a, a
    add a, a
    add a, c                        ; row * 5
    ld hl, _kbd_map
    add hl, a
    ld b, 5
kc_bit:
    srl e
    jr nc, kc_next
    ld a, (hl)
    cp 0xFF
    jr z, kc_next                   ; not a piano key
    push bc
    push de
    push hl
    bit 0, d
    jr z, kc_off
    call note_on
    jr kc_pop
kc_off:
    call note_off
kc_pop:
    pop hl
    pop de
    pop bc
kc_next:
    srl d
    inc hl
    djnz kc_bit
kc_done:
    pop hl
    pop bc
    ret

; A = key offset 0..23: note on, remembered in kbd_on for the note off, then the click.
note_on:
    ld e, a
    ld a, (_kbd_base)
    add a, e
    and 0x7F
    ld d, a                         ; D = note
    ld hl, kbd_on
    ld a, e
    add hl, a
    ld (hl), d
    ld a, (_kbd_ticks)
    push af
    inc sp                          ; tick
    ld a, KBD_VEL
    push af
    inc sp                          ; d2
    push de
    inc sp                          ; d1 = D
    ld a, EV_ON
    push af
    inc sp                          ; status
    call _evr_push
    pop af
    pop af                          ; the 4 argument bytes
    ld a, (_kbd_fe)
    xor 0x10
    ld (_kbd_fe), a
    out (0xFE), a
    ret

; A = key offset 0..23: note off for the note its note on used (the octave may have changed since).
note_off:
    ld hl, kbd_on
    add hl, a
    ld d, (hl)
    ld a, (_kbd_ticks)
    push af
    inc sp                          ; tick
    xor a
    push af
    inc sp                          ; d2 = 0
    push de
    inc sp                          ; d1 = D
    ld a, EV_OFF
    push af
    inc sp                          ; status
    call _evr_push
    pop af
    pop af
    ret

_kbd_start:
    di
    ld hl, _kbd_st                  ; nothing held, nothing moving
    ld b, 2 * 10
    xor a
ks_clear:
    ld (hl), a
    inc hl
    djnz ks_clear
    ld hl, IM2_TABLE
    ld de, IM2_TABLE + 1
    ld bc, 256
    ld (hl), IM2_JP & 0xFF
    ldir
    ld a, 0xC3
    ld (IM2_JP), a
    ld hl, kbd_isr
    ld (IM2_JP + 1), hl
    ld a, IM2_TABLE >> 8
    ld i, a
    im 2
    ld bc, 0x243B
    ld a, 0xC0                      ; interrupt control: bit 0 = 0, pulse mode (stackless NMI kept)
    out (c), a
    inc b
    in a, (c)
    and 0x08
    out (c), a
    dec b
    ld a, 0xC4                      ; INT EN 0: ULA (bit 0) and line (bit 1) off, expansion bus kept
    out (c), a
    inc b
    in a, (c)
    and 0xFC
    out (c), a
    dec b
    ld a, 0x68                      ; ULA control bit 4: extended keys only in NR 0xB0/0xB1
    out (c), a
    inc b
    in a, (c)
    or 0x10
    out (c), a
    nextreg 0xC5, 0x01              ; INT EN 1: CTC channel 0 only
    nextreg 0xC8, 0xFF              ; clear the interrupt status bits
    nextreg 0xC9, 0xFF
    ld bc, CTC0
    ld a, 0x03                      ; control word, reset; twice: a channel waiting for a time constant
    out (c), a                      ; ignores the first
    out (c), a
    ld a, 0xA5                      ; interrupt on, timer, prescaler 256, auto trigger, time constant follows
    out (c), a
    ld a, CTC_TC
    out (c), a
    ld a, (_kbd_fe)
    out (0xFE), a
    ei
    ret

_kbd_stop:
    di
    ld bc, CTC0
    ld a, 0x03
    out (c), a
    out (c), a
    nextreg 0xC5, 0x00
    ld bc, 0x243B
    ld a, 0xC4
    out (c), a
    inc b
    in a, (c)
    or 0x01                         ; the ULA interrupt back on
    out (c), a
    im 1
    ret

; uint8_t nr_read(uint8_t reg) __z88dk_fastcall: L = register, returns L. Interrupts off around the port pair,
; then back as they were (LD A,I twice: on an NMOS Z80 the first can read IFF2 = 0 if an interrupt is taken).
_nr_read:
    ld a, i
    jp pe, nr_rd_1
    ld a, i
nr_rd_1:
    push af
    di
    ld bc, 0x243B
    out (c), l
    inc b
    in l, (c)
    pop af
    ret po
    ei
    ret

; void nr_write16(uint16_t reg_val) __z88dk_fastcall: L = register, H = value.
_nr_write16:
    ld a, i
    jp pe, nr_wr_1
    ld a, i
nr_wr_1:
    push af
    di
    ld bc, 0x243B
    out (c), l
    inc b
    out (c), h
    pop af
    ret po
    ei
    ret

    SECTION rodata_user

; offset of each key above kbd_base, 0xFF = not a piano key; 5 bits per half-row, bit 0 first
_kbd_map:
    defb 0xFF, 0, 2, 4, 5           ; FEFE: CAPS Z X C V
    defb 0xFF, 1, 3, 0xFF, 6        ; FDFE: A S D F G
    defb 12, 14, 16, 17, 19         ; FBFE: Q W E R T
    defb 0xFF, 13, 15, 0xFF, 18     ; F7FE: 1 2 3 4 5
    defb 0xFF, 0xFF, 0xFF, 22, 20   ; EFFE: 0 9 8 7 6
    defb 0xFF, 0xFF, 0xFF, 23, 21   ; DFFE: P O I U Y
    defb 0xFF, 0xFF, 0xFF, 10, 8    ; BFFE: ENTER L K J H
    defb 0xFF, 0xFF, 11, 9, 7       ; 7FFE: SPACE SYMBOL M N B

    SECTION data_user

_kbd_base:
    defb 48
_kbd_fe:
    defb 0

    SECTION bss_user

_kbd_st:
    defs 2 * 10
_kbd_ticks:
    defs 2
kbd_on:
    defs 24
