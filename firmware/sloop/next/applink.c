/* SPDX-License-Identifier: GPL-3.0-only */
/* applink: see applink.h. No apostrophes in this file (z88dk pragma pre-pass). */
#include <stdint.h>
#include <string.h>
#include "bulk.h"
#include "../../../platform/proto/slnx.h"
#include "../proto/sloop_cmd.h"
#include "../proto/sloop_pattern.h"
#include "applink.h"
#include "shared.h"
#ifdef __SDCC
#include "mailbox.h"              /* mb_bulk, and screens.h screen_cur: pg_fetch */
#include "screens.h"
#endif

/* The shared page (shared.h): not a bank, since al_slots runs with the bulk pages in the screen window */
#ifdef __SDCC
#pragma codeseg PAGE_56
#pragma constseg PAGE_56
#endif

/* Each call works on a static copy of *s (in, then out): sdcc reaches a static struct in far fewer bytes than one
 * through a pointer (about 160 bytes less here). Resident BSS, as every BSS of the page. */
static al_t w;
#define IN(s)  memcpy(&w, (s), sizeof w)
#define OUT(s) memcpy((s), &w, sizeof w)

/* SLC_VIEW of w, if it is due and nextboxd has attached once */
static void send_view(void)
{
    uint8_t a[5] = { 0, 0, 0, 0, 0 };

    if (w.view_pend && w.linked) {
        a[0] = w.view;
        a[1] = w.vgroup;
        if (w.send(SLC_VIEW, a))
            w.view_pend = 0;
    }
}

void al_frame(al_t *s, uint16_t pi_hb, uint8_t state_new)
{
    IN(s);
    w.attached = 0;
    if (pi_hb != w.hb) {
        w.hb = pi_hb;
        w.quiet = 0;
        if (!w.pi_ok) {              /* (re-)attached: the state and the copies stay, the view goes again */
            w.pi_ok = w.linked = w.attached = w.view_pend = 1;
            w.nostate = 0;           /* 3 s from now for a first state */
        }
    } else if (w.quiet < 255 && ++w.quiet >= AL_NOPI_FRAMES) {
        w.pi_ok = 0;
    }
    if (state_new)
        w.have = 1;
    else if (!w.have && w.nostate < 255)
        w.nostate++;
    w.nopi = w.quiet >= AL_NOPI_FRAMES || (!w.have && w.nostate >= AL_NOPI_FRAMES);
    send_view();
    OUT(s);
}

void al_view(al_t *s, uint8_t view, uint8_t group)
{
    IN(s);
    if (view != w.view || group != w.vgroup) {
        w.view = view;
        w.vgroup = group;
        w.view_pend = 1;
    }
    send_view();                  /* at once: the keys after the switch reach the engine on this view */
    OUT(s);
}

uint8_t al_slots(al_t *s, const volatile uint8_t *bulk)
{
    uint8_t k, b, bits = 0, seq;
    uint16_t len;

    IN(s);
    for (k = 0, b = 1; k < 4; k++, b <<= 1, bulk += SLNX_BULK_SLOT) {
        seq = bulk[SLNX_SLOT_SEQ];
        if (!seq || (seq & 1) || seq == w.seq[k])
            continue;                 /* bk_copy would not take it: PAT(k) stays as it is */
        w.pat_ok &= (uint8_t)~b;      /* it may write PAT(k) now: whole again only if the copy is */
        if (bk_copy(bulk, PAT(k), SLP_IMAGE_MAX, w.seq[k], &seq, &len)) {
            w.seq[k] = seq;
            w.pat_ok |= b;
            bits |= b;
        }
    }
    OUT(s);
    return bits;
}

uint8_t al_delete(al_t *s, uint8_t down, uint16_t now, uint8_t track)
{
    uint8_t e, a[5] = { 0, 0, 0, 0, 0 };

    IN(s);
    e = hold_tick(&w.del, down, now);
    if (e == HOLD_TAP) {
        w.del_trk = track;
        w.del_undo = 0;
        /* NOTES: the note under edit at the press. The undo at HELD only if the edit went: else it would undo
         * something else */
        if (w.view == SLV_NOTES) {
            a[0] = SLE_N_DELETE;
            w.del_undo = w.send(SLC_EDIT, a) != 0;
        }
    } else if (e == HOLD_TAP_UP) {
        /* STEPS with a step held: its nudge, locks and fill, at the release of a tap and never undone (the Pi has
         * one undo session per STEPS opening: an undo would take back every step edit since it opened) */
        if (w.view == SLV_STEPS && w.held) {
            a[0] = SLE_H_CLEAR;
            w.send(SLC_EDIT, a);
        }
    } else if (e == HOLD_HELD && w.del_undo) {
        w.send(SLC_UNDO, a);              /* a0 0: undo */
    } else if (e == HOLD_DONE) {
        a[0] = w.del_trk;
        w.send(SLC_CLEAR, a);
    }
    OUT(s);
    return e;
}

/* The page image, bulk slot SLG_SLOT (4): the start of the second bulk page, mapped into slot 6 while it copies, as
 * dst is in slot 7 (the second page of bank 33, pages_ram.asm) and so the code that called is not run meanwhile. In
 * assembly on the Next: zsdcc made 141 bytes of it, with 80 free in the shared page. The arguments of bk_copy are
 * pushed from the last, as zsdcc does (a char as one byte); its len_out is the stack slot of dst and its seq_out the
 * slot of max, which the caller drops after the call: *seq may be in slot 6, so it is read before the copy and
 * written after it, the screen bank mapped again. */
#ifdef __SDCC
uint8_t pg_fetch(uint8_t *dst, uint16_t max, uint8_t *seq) __naked
{
    (void)dst;
    (void)max;
    (void)seq;
    __asm
    ld a, (_mb_bulk + 1)
    inc a
    ld l, a
    ret z                     ; no second bulk page: 0
    ld hl, 6
    add hl, sp
    ld a, (hl)
    inc hl
    ld h, (hl)
    ld l, a
    push hl                   ; seq, kept to the end
    ld a, (hl)                ; *seq
    ld hl, 4
    add hl, sp
    push hl                   ; len_out: the slot of dst
    ld e, (hl)
    inc hl
    ld d, (hl)                ; de = dst
    inc hl
    ld c, (hl)
    inc hl
    ld b, (hl)                ; bc = max
    dec hl
    push hl                   ; seq_out: the slot of max
    push af
    inc sp                    ; last_seq
    push bc
    push de
    ld hl, 0xC000
    push hl                   ; the slot
    ld a, (_mb_bulk + 1)
    nextreg 0x56, a
    call _bk_copy
    ld a, (_screen_cur)       ; the first page of the screen bank again
    add a, a
    nextreg 0x56, a
    ld c, l
    ld hl, 11
    add hl, sp
    ld sp, hl
    pop de                    ; seq
    ld a, c
    or a
    jr z, pgf_out             ; not taken: *seq as it was
    ld hl, 4
    add hl, sp
    ld a, (hl)                ; the new seq, from the slot of max
    ld (de), a
pgf_out:
    ld l, c
    ret
    __endasm;
}
#else
extern uint8_t host_bulk1[];

uint8_t pg_fetch(uint8_t *dst, uint16_t max, uint8_t *seq)
{
    uint16_t len;

    return bk_copy(host_bulk1, dst, max, *seq, seq, &len);
}
#endif
