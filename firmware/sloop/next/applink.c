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
