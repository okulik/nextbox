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
;   - after a scan that changed a debounced row, calls kbd_decode (see kbd.h): for each changed key the UI key
;     ring entry, then on rows 0..7 the note on (0x90 | kbd_track, note, KBD_VEL, tick) or the note off that
;     the per-key memory holds (0x80 | part, note, KBD_VEL, tick), through evr_push; with KBD_F_CLICK each note
;     on also toggles the beeper (port 0xFE bit 4), the reference click of spike 1c.
; Cost without a key change: about 1,300 T-states (46 us at 28 MHz; see the report of Task 13), interrupts off.
;
; evr_push is C (common/evring.c), compiled by zsdcc with the stack calling convention (__sdcccall(0)): the
; caller pushes the arguments right to left, one byte each for uint8_t (push af / inc sp), and removes them;
; the result is in L. It may change AF, BC, DE, HL; it keeps IX; IY is reserved (sdcc_iy).

    SECTION code_user

    PUBLIC _kbd_tick_out, _kbd_start, _kbd_stop, _nr_read, _nr_write16, _kbd_decode, _kbd_ui_pop
    PUBLIC _kbd_st, _kbd_ticks, _kbd_base, _kbd_fe, _kbd_map, _kbd_track, _kbd_flags, _kbd_keymap, _kbd_ui_drop
    PUBLIC kbd_ui_head, kbd_ui_tail, kbd_ui_buf  ; for the map: a tool on the Pi types keys into the ring
    EXTERN _evr_push

IFNDEF KBD_IM2_I
    defc KBD_IM2_I = 0xFE           ; kbd.h KBD_IM2_I (zcc -DKBD_IM2_I=n -Ca-DKBD_IM2_I=n moves the table: the assembler needs its own flag)
ENDIF
    defc IM2_TABLE = KBD_IM2_I * 256    ; 257 bytes, default 0xFE00 up to 0xFF00 (bank 0, MMU slot 7)
    defc IM2_JP    = (KBD_IM2_I - 1) * 0x101   ; JP kbd_isr, default 0xFDFD
    defc CTC0      = 0x183B
    defc CTC_TC    = 109
    defc KBD_VEL   = 100            ; kbd.h KBD_VEL
    defc EV_ON     = 0x90           ; SLNX_EV_ON | part
    defc EV_OFF    = 0x80           ; SLNX_EV_OFF | part
    defc F_NOTES   = 0x01           ; kbd.h KBD_F_*
    defc F_CLICK   = 0x02
    defc F_FIXED   = 0x04
    defc UI_N      = 32             ; UI key ring entries (a power of 2)
    defc KBD_CLR   = 2 * 10 + 10 + 2 * 40 + 3   ; kbd_st up to kbd_ui_drop, cleared by kbd_start

kbd_isr:
    push af
    push bc
    push de
    push hl
    ld hl, (_kbd_ticks)
    inc hl
    ld (_kbd_ticks), hl
    ld de, (_kbd_tick_out)
    ld a, d
    or e
    jr z, isr_nt
    ex de, hl                       ; HL -> the tick field in the mailbox header, DE = the tick
    ld (hl), e
    inc hl
    ld (hl), d
isr_nt:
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
    call nz, deb_apply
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
    ld a, (kd_dirty)
    or a
    jr z, isr_out
    xor a
    ld (kd_dirty), a
    call _kbd_decode
isr_out:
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
    call nz, deb_apply
    inc hl
    ret

; A = changed bits (not 0), HL -> the debounced byte of the row: applies them and marks the scan for kbd_decode.
deb_apply:
    xor (hl)
    ld (hl), a
    ld a, 1
    ld (kd_dirty), a
    ret

; void kbd_decode(void): see kbd.h. Changes AF, BC, DE, HL (and what evr_push changes); keeps IX and IY.
; Not reentrant: the ISR, or main code while the CTC is stopped.
_kbd_decode:
    ld hl, _kbd_st + 1
    ld de, kbd_dec
    ld c, 0                         ; C = row
kd_loop:
    ld a, (de)
    xor (hl)                        ; the bits that changed since the last decode
    jr z, kd_next
    ld (kd_chg), a
    ld a, (hl)
    ld (de), a
    ld (kd_new), a
    push bc
    push de
    push hl
    ld a, c
    call kd_bits
    pop hl
    pop de
    pop bc
kd_next:
    inc hl
    inc hl
    inc de
    inc c
    ld a, c
    cp 10
    jr c, kd_loop
    ret

; A = row, kd_chg = its changed bits, kd_new = its new state: each changed bit, lowest first.
kd_bits:
    ld (kd_row), a
    ld c, a
    add a, a
    add a, a
    add a, a
    ld (kd_code), a                 ; row << 3, the UI code of bit 0
    ld a, c
    add a, a
    add a, a
    add a, c
    ld (kd_key), a                  ; row * 5, the key of bit 0 (rows 0..7)
kb_loop:
    ld hl, kd_chg
    ld a, (hl)
    or a
    ret z                           ; no changed bit left
    srl (hl)                        ; carry = this bit changed
    ld hl, kd_new
    jr nc, kb_same
    srl (hl)                        ; carry = this bit is down now
    jr nc, kb_up
    ld a, (kd_code)
    call ui_push
    ld a, (kd_row)
    cp 8
    call c, key_down
    jr kb_adv
kb_up:
    ld a, (kd_code)
    or 0x80
    call ui_push
    ld a, (kd_row)
    cp 8
    call c, key_up
    jr kb_adv
kb_same:
    srl (hl)
kb_adv:
    ld hl, kd_code
    inc (hl)
    ld hl, kd_key
    inc (hl)
    jr kb_loop

; A = UI code: into the ring, or counted in kbd_ui_drop when it is full.
ui_push:
    ld c, a
    ld hl, kbd_ui_tail
    ld a, (kbd_ui_head)
    ld b, a
    sub (hl)
    cp UI_N
    jr nc, ui_full
    ld a, b
    and UI_N - 1
    ld hl, kbd_ui_buf
    add hl, a
    ld (hl), c
    ld a, b
    inc a
    ld (kbd_ui_head), a             ; last: publishes the entry
    ret
ui_full:
    ld hl, _kbd_ui_drop
    inc (hl)
    ret

; uint8_t kbd_ui_pop(void): returns L, the oldest UI code or 0xFF. Main code, interrupts on: the ISR only moves
; the head, after its entry is written.
_kbd_ui_pop:
    ld a, (kbd_ui_tail)
    ld hl, kbd_ui_head
    cp (hl)
    ld l, 0xFF
    ret z
    and UI_N - 1
    ld hl, kbd_ui_buf
    add hl, a
    ld a, (hl)
    ld hl, kbd_ui_tail
    inc (hl)                        ; after the read: the slot is free again
    ld l, a
    ret

; kd_key went down: the note on, if the flags, the keymap and the shift keys allow it; remembered for the note off.
key_down:
    ld a, (_kbd_flags)
    and F_NOTES
    ret z
    ld a, (_kbd_st + 1)             ; row 0, debounced
    and 0x01                        ; Caps Shift
    ret nz
    ld a, (_kbd_st + 2 * 7 + 1)     ; row 7, debounced
    and 0x02                        ; Symbol Shift
    ret nz
    ld hl, (_kbd_keymap)
    ld a, (kd_key)
    add hl, a
    ld a, (hl)
    cp 0xFF
    ret z                           ; not a note key
    ld e, a
    ld a, (_kbd_flags)
    and F_FIXED
    ld a, e
    jr nz, kdn_note                 ; an absolute note
    ld a, (_kbd_base)
    add a, e
kdn_note:
    and 0x7F
    ld d, a                         ; D = note
    ld a, (_kbd_track)
    and 0x03
    or EV_ON
    ld e, a                         ; E = status
    ld hl, kbd_mem
    ld a, (kd_key)
    add a, a
    add hl, a
    ld (hl), e
    inc hl
    ld (hl), d
    call ev_push
    ld a, (_kbd_flags)
    and F_CLICK
    ret z
    ld a, (_kbd_fe)
    xor 0x10
    ld (_kbd_fe), a
    out (0xFE), a
    ret

; kd_key went up: the note off for the note its key down started, if any (the context may have changed since).
key_up:
    ld hl, kbd_mem
    ld a, (kd_key)
    add a, a
    add hl, a
    ld a, (hl)
    or a
    ret z                           ; its key down sent no note
    ld (hl), 0
    inc hl
    ld d, (hl)                      ; D = note
    and 0x03
    or EV_OFF
    ld e, a                         ; E = status
    ; fall through

; E = status, D = note: evr_push(status, note, KBD_VEL, tick).
ev_push:
    ld a, (_kbd_ticks)
    push af
    inc sp                          ; tick
    ld a, KBD_VEL
    push af
    inc sp                          ; d2
    push de
    inc sp                          ; d1 = D
    ld a, e
    push af
    inc sp                          ; status
    call _evr_push
    pop af
    pop af                          ; the 4 argument bytes
    ret

_kbd_start:
    di
    ld hl, _kbd_st                  ; nothing held, nothing moving, no notes on, the UI ring empty
    ld b, KBD_CLR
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
    ld a, KBD_IM2_I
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
_kbd_track:
    defb 0
_kbd_flags:
    defb F_NOTES | F_CLICK
_kbd_keymap:
    defw _kbd_map
_kbd_tick_out:
    defw 0

    SECTION bss_user

; from _kbd_st to _kbd_ui_drop: KBD_CLR bytes, in this order, cleared by kbd_start
_kbd_st:
    defs 2 * 10
kbd_dec:
    defs 10                         ; the debounced rows as kbd_decode last saw them
kbd_mem:
    defs 2 * 40                     ; per key: the status and note its note on sent (status 0 = none)
kbd_ui_head:
    defs 1                          ; written by the producer (kbd_decode) only
kbd_ui_tail:
    defs 1                          ; written by kbd_ui_pop only
_kbd_ui_drop:
    defs 1
kbd_ui_buf:
    defs UI_N
_kbd_ticks:
    defs 2
kd_dirty:
    defs 1                          ; the scan changed a debounced row
kd_row:
    defs 1                          ; kbd_decode working state
kd_chg:
    defs 1
kd_new:
    defs 1
kd_code:
    defs 1
kd_key:
    defs 1
