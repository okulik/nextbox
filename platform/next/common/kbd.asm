; SPDX-License-Identifier: MIT
; 1 kHz keyboard scan for the nextbox Next apps: see kbd.h. No apostrophes in this file.
;
; CTC channel 0 interrupts at 28 MHz / 256 / 109 = 1003.4 Hz (measured on the KS3: 1003.4 Hz) in IM 2, pulse mode
; (the vector byte is not defined, so the table is 257 bytes of 0xFD and every vector lands on the JP at 0xFDFD).
; Pulse mode, not hardware IM2 mode (NR 0xC0 bit 0), so the DZRP bridge can still step off a breakpoint: in hardware
; mode the request is held while the Pi has the CPU paused, and every single step enters the ISR (Task 13 report).
; The price: a pulse that comes while interrupts are off is lost. Busy-polling nr_read lost about 5 % of them, so
; main code must keep its DI windows rare (spike.c waits for a tick between raster reads). The ISR:
;   - bumps kbd_ticks (by kbd_step in the emulator mode, below);
;   - scans the 8 half-rows of port 0xFE and NR 0xB0/0xB1 into kbd_st (pairs: previous raw scan, debounced);
;     a key changes state when two scans in a row agree on the new value (about 2 ms);
;   - after a scan that changed a debounced row, calls kbd_decode (see kbd.h): for each changed key the UI key
;     ring entry, then for a hold key (kbd_hold, any row) its bit in kd_hb and the hold key event (0xB0 |
;     kbd_track, 0, data2, tick), or on rows 0..7 the note on (0x90 | kbd_track, note, data2, tick) or the note
;     off that the per-key memory holds (0x80 | part, note, data2, tick), through evr_push, where data2 =
;     kbd_ev_d2 | kd_hb; with KBD_F_CLICK each note on also toggles the beeper (port 0xFE bit 4), the reference
;     click of spike 1c.
; Cost without a key change: about 1,300 T-states (46 us at 28 MHz; see the report of Task 13), interrupts off.
;
; evr_push is C (common/evring.c), compiled by zsdcc with the stack calling convention (__sdcccall(0)): the
; caller pushes the arguments right to left, one byte each for uint8_t (ev_push pushes two at a time: HL = tick,
; data2, then DE = data1, status), and removes them; the result is in L. It may change AF, BC, DE, HL; it keeps
; IX; IY is reserved (sdcc_iy).
;
; The emulator mode of a dev build (NB_EMU: zcc -DNB_EMU -Ca-DNB_EMU, platform/mk/next.mk), when NR 0x00 reads
; NB_MACHINE_EMU (nextreg.h: CSpect): CTC 0 interrupts were seen to stop there after about 0.6 s, whichever order the
; channel and NR 0xC5 are set up in, with a DZRP client attached (which leaves interrupts off, so the cause is not
; established); kbd_start leaves the CTC interrupt off and the ULA frame interrupt on (50 Hz), and the ISR
; adds kbd_step = 20 to kbd_ticks: the ticks still count milliseconds, 20 a frame. The debounce counts ISR runs, so it
; takes 20 to 40 ms there. On a Next kbd_step is 1 and nothing else changes.

    SECTION code_user

    PUBLIC _kbd_tick_out, _kbd_start, _kbd_stop, _nr_read, _nr_write16, _kbd_decode, _kbd_ui_pop
    PUBLIC _kbd_st, _kbd_ticks, _kbd_base, _kbd_fe, _kbd_map, _kbd_track, _kbd_flags, _kbd_keymap, _kbd_ui_drop
    PUBLIC _kbd_ev_d2, _kbd_hold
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
    defc EV_H0     = 0x08           ; kbd.h KBD_EV_H0, KBD_EV_H1
    defc EV_H1     = 0x10
    defc EV_ON     = 0x90           ; NBNX_EV_ON | part
    defc EV_OFF    = 0x80           ; NBNX_EV_OFF | part
    defc EV_CTL    = 0xB0           ; NBNX_EV_CTL | part
    defc F_NOTES   = 0x01           ; kbd.h KBD_F_*
    defc F_CLICK   = 0x02
    defc F_FIXED   = 0x04
    defc UI_N      = 32             ; UI key ring entries (a power of 2)
    defc MACHINE_EMU = 0x08         ; nextreg.h NB_MACHINE_EMU
    defc EMU_STEP  = 20             ; the ms of one 50 Hz ULA frame interrupt
    defc KBD_CLR   = 2 * 10 + 10 + 2 * 40 + 3 + 1   ; kbd_st up to kd_hb, cleared by kbd_start

kbd_isr:
    push af
    push bc
    push de
    push hl
    ld hl, (_kbd_ticks)
IFDEF NB_EMU
    ld a, (kbd_step)
    add hl, a
ELSE
    inc hl
ENDIF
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
    ld hl, kd_row                   ; then each changed bit of row C, lowest first
    ld (hl), c                      ; kd_row
    inc hl
    ld (hl), 1                      ; kd_bit, the bit of the key
    inc hl
    ld a, c
    add a, a
    add a, a
    add a, c
    ld (hl), a                      ; kd_key = row * 5, the key of bit 0 (rows 0..7)
    inc hl
    ld a, c
    add a, a
    add a, a
    add a, a
    ld (hl), a                      ; kd_code = row << 3, the UI code of bit 0
kb_loop:
    ld hl, kd_new
    srl (hl)                        ; carry = this bit is down now
    ld a, (kd_code)
    jr c, kb_down
    or 0x80                         ; up
kb_down:
    dec hl
    srl (hl)                        ; kd_chg: carry = this bit changed
    call c, kb_key
    ld hl, kd_code
    inc (hl)
    dec hl
    inc (hl)                        ; kd_key
    dec hl
    sla (hl)                        ; kd_bit
    ld a, (kd_chg)
    or a
    jr nz, kb_loop                  ; a changed bit left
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

; A = the UI code of the key that changed (0x80 set: up), kd_row, kd_bit and kd_key name it: the UI code, then the
; hold key event if a kbd_hold pair is its row and bit (a pair with bit 0 is no key), else on rows 0..7 its note.
kb_key:
    call ui_push                    ; keeps C = the UI code
    ld de, (kd_row)                 ; E = row, D = bit, as a kbd_hold pair
    ld hl, (_kbd_hold)
    or a
    sbc hl, de
    ld b, EV_H0
    jr z, kk_hold
    ld hl, (_kbd_hold + 2)
    or a
    sbc hl, de
    ld b, EV_H1
    jr z, kk_hold
    ld a, e
    cp 8
    ret nc                          ; rows 8, 9: no notes
    bit 7, c
    jr nz, key_up
    ; fall through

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
    jr nz, kdn_note                 ; an absolute entry: all 8 bits (an app may send its own codes with bit 7)
    ld a, (_kbd_base)
    add a, e
    and 0x7F
kdn_note:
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
    jr ev_push

; B = the bit (EV_H0, EV_H1) of the hold key that changed, C = its UI code: kd_hb follows the key, then, while the
; notes are on, the hold key event.
kk_hold:
    ld hl, kd_hb
    ld a, (hl)
    or b
    bit 7, c
    jr z, kh_down
    xor b                           ; up
kh_down:
    ld (hl), a
    ld a, (_kbd_flags)
    and F_NOTES
    ret z
    ld a, (_kbd_track)
    and 0x03
    or EV_CTL
    ld e, a                         ; E = status
    ld d, 0                         ; D = data1
    ; fall through

; E = status, D = data1: evr_push(status, data1, kbd_ev_d2 | kd_hb, tick).
ev_push:
    ld hl, (kd_hb)                  ; L = kd_hb, H = the tick (kbd_ticks low byte, the next byte)
    ld a, (_kbd_ev_d2)
    or l
    ld l, a                         ; L = data2
    push hl
    push de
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
IFDEF NB_EMU
    xor a                           ; NR 0x00, the machine ID
    out (c), a
    inc b
    in a, (c)
    dec b
    ld de, 0x0001                   ; a Next: D = 0 (no ULA interrupt), E = kbd_step 1
    cp MACHINE_EMU
    jr nz, ks_step
    ld de, 0x0100 | EMU_STEP        ; the emulator: the ULA interrupt, a frame of ticks each
ks_step:
    ld a, e
    ld (kbd_step), a
ENDIF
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
IFDEF NB_EMU
    or d                            ; the emulator: the ULA interrupt on
ENDIF
    out (c), a
    dec b
    ld a, 0x68                      ; ULA control bit 4: extended keys only in NR 0xB0/0xB1
    out (c), a
    inc b
    in a, (c)
    or 0x10
    out (c), a
IFDEF NB_EMU
    ld a, d
    xor 0x01
    nextreg 0xC5, a                 ; INT EN 1: CTC channel 0 only on a Next, none in the emulator
ELSE
    nextreg 0xC5, 0x01              ; INT EN 1: CTC channel 0 only
ENDIF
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
_kbd_ev_d2:
    defb KBD_VEL
_kbd_hold:
    defb 0, 0, 0, 0                 ; hold key 0 row, bit, hold key 1 row, bit (bit 0: none)

    SECTION bss_user

; from _kbd_st to kd_hb: KBD_CLR bytes, in this order, cleared by kbd_start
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
; EV_H0, EV_H1: the hold keys down, as their own changes said. Just before kbd_ticks: ev_push reads both at once.
kd_hb:
    defs 1
_kbd_ticks:
    defs 2
kbd_ui_buf:
    defs UI_N
kd_dirty:
    defs 1                          ; the scan changed a debounced row
kd_chg:
    defs 1                          ; kbd_decode working state, in this order (kb_loop and kb_key walk it)
kd_new:
    defs 1
kd_row:
    defs 1
kd_bit:
    defs 1
kd_key:
    defs 1
kd_code:
    defs 1
IFDEF NB_EMU
kbd_step:
    defs 1                          ; added to kbd_ticks by the ISR: 1, or EMU_STEP in the emulator (kbd_start)
ENDIF
