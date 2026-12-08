/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of applink.c: the link logic that was in main.c, driven frame by frame with the mailbox reads passed
 * in (PI_HB, a new state or not) and a fake send that records the ops; and the pattern copies out of a fake bulk
 * page into PAT(k) (shared.h: a host array here). */
#include <stdint.h>
#include <string.h>
#include "t.h"
#include "bulk.h"
#include "../applink.h"
#include "../shared.h"
#include "../../proto/sloop_cmd.h"
#include "../../proto/sloop_pattern.h"
#include "../../../../platform/proto/slnx.h"

static uint8_t ops[256];
static uint8_t args[256][5];
static int n_ops;
static uint8_t refuse;            /* the ring is full: send refuses */

static uint8_t fake_send(uint8_t op, const uint8_t *a5)
{
    if (refuse)
        return 0;
    if (n_ops < 256) {
        ops[n_ops] = op;
        memcpy(args[n_ops], a5, 5);
        n_ops++;
    }
    return 1;
}

static int count_op(uint8_t op)
{
    int i, n = 0;

    for (i = 0; i < n_ops; i++)
        n += ops[i] == op;
    return n;
}

static void fresh(al_t *s)
{
    memset(s, 0, sizeof *s);
    s->send = fake_send;
    n_ops = 0;
    refuse = 0;
}

/* n frames with PI_HB moving each frame from *hb (nextboxd attached), a state on each when st */
static void live(al_t *s, uint16_t *hb, int n, uint8_t st)
{
    while (n--)
        al_frame(s, ++*hb, st);
}

/* n frames with PI_HB standing still (a stall) */
static void still(al_t *s, uint16_t hb, int n)
{
    while (n--)
        al_frame(s, hb, 0);
}

static void test_no_new_on_attach(void)
{
    al_t s;
    uint16_t hb = 0;

    fresh(&s);
    still(&s, 0, 10);                         /* no nextboxd yet: nothing goes */
    CHECK(n_ops == 0);
    live(&s, &hb, 20, 1);                     /* the first attach */
    CHECK(s.linked && s.pi_ok);
    CHECK(count_op(SLC_NEW) == 0);
    CHECK(count_op(SLC_VIEW) == 1);           /* the screen shown, so its values mean something */
    still(&s, hb, 200);                       /* a stall of 4 s */
    CHECK(!s.pi_ok);
    live(&s, &hb, 20, 1);                     /* the re-attach */
    CHECK(s.pi_ok);
    CHECK(count_op(SLC_NEW) == 0);
    CHECK(count_op(SLC_SELECT) == 0);         /* the track is the engine one: nothing forced */
    CHECK(count_op(SLC_VIEW) == 2);
}

static void test_nopi_after_3s(void)
{
    al_t s;
    uint16_t hb = 0;

    fresh(&s);
    still(&s, 0, AL_NOPI_FRAMES - 1);         /* no nextboxd from the start */
    CHECK(!s.nopi);
    still(&s, 0, 1);
    CHECK(s.nopi);
    live(&s, &hb, 1, 0);                      /* attached, but no state yet */
    CHECK(!s.nopi);
    live(&s, &hb, AL_NOPI_FRAMES, 0);         /* still no state after 3 s */
    CHECK(s.nopi);
    live(&s, &hb, 1, 1);
    CHECK(!s.nopi && s.have);
    still(&s, hb, AL_NOPI_FRAMES - 1);        /* a stall: NO PI at 3 s exactly */
    CHECK(!s.nopi && s.pi_ok);
    still(&s, hb, 1);
    CHECK(s.nopi && !s.pi_ok);
    still(&s, hb, 1000);                      /* the count saturates */
    CHECK(s.nopi);
    live(&s, &hb, 1, 0);
    CHECK(!s.nopi && s.pi_ok);
}

static void test_reattach_keeps_view(void)
{
    al_t s;
    uint16_t hb = 0;

    fresh(&s);
    al_view(&s, SLV_CARDS, 0);
    live(&s, &hb, 5, 1);
    CHECK(s.have);
    CHECK(n_ops == 1 && ops[0] == SLC_VIEW && args[0][0] == SLV_CARDS);
    still(&s, hb, 200);
    CHECK(s.nopi);
    al_frame(&s, ++hb, 0);                    /* re-attached, before the next state */
    CHECK(s.attached);
    CHECK(s.have);                            /* the state is kept: no full redraw, no NO PI */
    CHECK(!s.nopi);
    al_frame(&s, ++hb, 0);
    CHECK(!s.attached);
    CHECK(s.have && !s.nopi);
    CHECK(s.view == SLV_CARDS);
    CHECK(n_ops == 2 && ops[1] == SLC_VIEW && args[1][0] == SLV_CARDS);
}

/* The commands of a stall wait in the ring (the same session keeps them); only before the first attach does
 * nothing go. SLC_VIEW waits while the ring is full. */
static void test_view_switch_and_full_ring(void)
{
    al_t s;
    uint16_t hb = 0;

    fresh(&s);
    al_view(&s, SLV_NOTES, 0);
    still(&s, 0, 5);
    CHECK(n_ops == 0);
    refuse = 1;
    live(&s, &hb, 3, 1);
    CHECK(n_ops == 0 && s.view_pend);
    refuse = 0;
    live(&s, &hb, 1, 1);
    CHECK(n_ops == 1 && args[0][0] == SLV_NOTES && !s.view_pend);
    al_view(&s, SLV_DRUMS, SLV_D_KIT);
    al_view(&s, SLV_DRUMS, SLV_D_KIT);        /* the same again: one command */
    still(&s, hb, 200);                       /* sent though PI_HB stands still: it waits in the ring */
    CHECK(n_ops == 2 && ops[1] == SLC_VIEW && args[1][0] == SLV_DRUMS && args[1][1] == SLV_D_KIT);
}

/* T11 review: SLC_VIEW goes at the switch, not with the next al_frame, so an edit sent after the switch key in
 * the same frame reaches the engine on the new view (SLS_VALS and the view-gated edits follow SLS_VIEW) */
static void test_view_sent_at_switch(void)
{
    al_t s;
    uint16_t hb = 0;
    uint8_t a[5] = { SLE_REC_LEN, SLC_MODE_ADD, 1, 0, 0 };

    fresh(&s);
    live(&s, &hb, 3, 1);                      /* attached: SLC_VIEW TRACKS went */
    n_ops = 0;
    al_view(&s, SLV_REC, 0);                  /* the switch: the view goes at once */
    s.send(SLC_EDIT, a);                      /* a key after it, in the same frame */
    CHECK(n_ops == 2 && ops[0] == SLC_VIEW && args[0][0] == SLV_REC && ops[1] == SLC_EDIT);
    CHECK(!s.view_pend);
    live(&s, &hb, 2, 1);                      /* and not again */
    CHECK(n_ops == 2);
    refuse = 1;                               /* the ring full: it goes with a later frame */
    al_view(&s, SLV_TRACKS, 0);
    CHECK(s.view_pend);
    refuse = 0;
    live(&s, &hb, 1, 1);
    CHECK(n_ops == 3 && ops[2] == SLC_VIEW && args[2][0] == SLV_TRACKS && !s.view_pend);
    fresh(&s);                                /* before the first attach: nothing goes, it waits */
    al_view(&s, SLV_REC, 0);
    CHECK(n_ops == 0 && s.view_pend);
}

/* ---- the pattern copies ---- */

static uint8_t bulk[4 * SLNX_BULK_SLOT];

static void put_slot(uint8_t k, uint8_t seq, uint16_t len, uint8_t fill)
{
    uint8_t *p = bulk + k * SLNX_BULK_SLOT;

    p[SLNX_SLOT_SEQ] = seq;
    p[SLNX_SLOT_VER] = SLP_VER;
    p[SLNX_SLOT_LEN] = (uint8_t)len;
    p[SLNX_SLOT_LEN + 1] = (uint8_t)(len >> 8);
    memset(p + SLNX_BULK_HDR, fill, len);
}

static void test_slots_copied_once(void)
{
    al_t s;

    fresh(&s);
    memset(bulk, 0, sizeof bulk);             /* mb_open cleared the slot headers: seq 0, nothing yet */
    memset(PAT(1), 0, SLP_IMAGE_MAX);
    CHECK(al_slots(&s, bulk) == 0);
    put_slot(1, 2, SLP_IMAGE_LEN, 0x11);
    CHECK(al_slots(&s, bulk) == 0x02);
    CHECK(PAT(1)[0] == 0x11 && PAT(1)[SLP_IMAGE_LEN - 1] == 0x11 && PAT(1)[SLP_IMAGE_LEN] == 0);
    CHECK(al_slots(&s, bulk) == 0);           /* the same seq: not again */
    CHECK(al_slots(&s, bulk) == 0);
    put_slot(1, 4, SLP_IMAGE_LEN, 0x22);
    CHECK(al_slots(&s, bulk) == 0x02);
    CHECK(PAT(1)[5] == 0x22);
    put_slot(0, 8, 16, 0x33);
    put_slot(3, 6, 16, 0x44);
    CHECK(al_slots(&s, bulk) == 0x09);
    CHECK(PAT(0)[15] == 0x33 && PAT(3)[0] == 0x44);
    CHECK(al_slots(&s, bulk) == 0);
}

static void test_slot_odd_not_copied(void)
{
    al_t s;

    fresh(&s);
    memset(bulk, 0, sizeof bulk);
    memset(PAT(2), 0, SLP_IMAGE_MAX);
    put_slot(2, 3, SLP_IMAGE_LEN, 0x55);      /* the Pi is writing it */
    CHECK(al_slots(&s, bulk) == 0);
    CHECK(al_slots(&s, bulk) == 0);
    bulk[2 * SLNX_BULK_SLOT + SLNX_SLOT_SEQ] = 4;   /* done: taken on the next frame */
    CHECK(al_slots(&s, bulk) == 0x04);
    CHECK(PAT(2)[100] == 0x55);
    put_slot(2, 5, SLP_IMAGE_LEN, 0x66);      /* written again */
    CHECK(al_slots(&s, bulk) == 0);
    put_slot(2, 6, SLP_IMAGE_MAX + 1, 0x77);  /* longer than a copy holds: never taken */
    CHECK(al_slots(&s, bulk) == 0);
}

/* T13 ruling: PAT(k) is drawn only after a good copy. bk_copy writes into PAT(k) only for a slot it takes (seq
 * even, nonzero, not the one copied last); a copy torn by the Pi writing meanwhile leaves PAT(k) mixed, so pat_ok
 * bit k goes until a later copy is whole. A slot it does not take (the same seq, odd) leaves the bit as it was. */
static uint8_t tear_k;

static void tear(void)
{
    bulk[tear_k * SLNX_BULK_SLOT + SLNX_SLOT_SEQ] |= 1;   /* the Pi started writing it again */
}

static void test_slot_torn_clears_ok(void)
{
    al_t s;

    fresh(&s);
    memset(bulk, 0, sizeof bulk);
    CHECK(al_slots(&s, bulk) == 0 && s.pat_ok == 0);         /* nothing copied yet: nothing to draw */
    put_slot(1, 2, SLP_IMAGE_LEN, 0x11);
    put_slot(2, 2, SLP_IMAGE_LEN, 0x22);
    CHECK(al_slots(&s, bulk) == 0x06 && s.pat_ok == 0x06);
    put_slot(1, 3, SLP_IMAGE_LEN, 0x33);                     /* the Pi writing: nothing taken, still whole */
    CHECK(al_slots(&s, bulk) == 0 && s.pat_ok == 0x06);
    put_slot(1, 4, SLP_IMAGE_LEN, 0x44);                     /* done, but it tears during the copy */
    tear_k = 1;
    bk_test_mid = tear;
    CHECK(al_slots(&s, bulk) == 0 && s.pat_ok == 0x04);
    bk_test_mid = 0;
    CHECK(al_slots(&s, bulk) == 0 && s.pat_ok == 0x04);      /* odd now: waits */
    put_slot(1, 6, SLP_IMAGE_LEN, 0x55);
    CHECK(al_slots(&s, bulk) == 0x02 && s.pat_ok == 0x06 && PAT(1)[0] == 0x55);
    CHECK(al_slots(&s, bulk) == 0 && s.pat_ok == 0x06);      /* the same seq: still whole */
}

/* DELETE tapped in the SEQ layer with a step held (held: the Pi's SLS_HELD_N, main.c switched) sends SLE_H_CLEAR
 * when it is let go before 0.7 s, once, and never SLC_UNDO (final review, Critical 1: the Pi has one undo session
 * per STEPS opening, so an undo there took back every step edit since it opened); without a step held nothing
 * (DELETE held still clears the track at 2 s) */
static void test_delete_tap_steps(void)
{
    al_t s;
    uint16_t hb = 0, t;

    fresh(&s);
    live(&s, &hb, 2, 1);
    al_view(&s, SLV_STEPS, 0);
    n_ops = 0;
    al_delete(&s, 1, 0, 1);
    al_delete(&s, 0, 50, 1);
    CHECK(n_ops == 0);
    s.held = 1;
    al_delete(&s, 1, 100, 1);                 /* the press: nothing yet */
    CHECK(n_ops == 0);
    al_delete(&s, 1, 120, 1);
    al_delete(&s, 0, 300, 1);                 /* let go: a tap, the clear */
    CHECK(n_ops == 1 && ops[0] == SLC_EDIT && args[0][0] == SLE_H_CLEAR);
    al_delete(&s, 0, 320, 1);
    CHECK(n_ops == 1);
    n_ops = 0;
    for (t = 1000; t <= 1800; t += 20)        /* held past 0.7 s: no longer a tap, nothing goes; a frame each */
        al_delete(&s, 1, t, 1);               /* 20 ms, one event a call (hold.h) */
    al_delete(&s, 0, 1900, 1);                /* let go before 2 s: nothing */
    CHECK(n_ops == 0 && count_op(SLC_UNDO) == 0);
    al_view(&s, SLV_TRACKS, 0);               /* off the layer: nothing */
    n_ops = 0;
    al_delete(&s, 1, 3000, 1);
    al_delete(&s, 0, 3050, 1);
    CHECK(n_ops == 0);
}

int main(void)
{
    RUN(test_no_new_on_attach);
    RUN(test_nopi_after_3s);
    RUN(test_reattach_keeps_view);
    RUN(test_view_switch_and_full_ring);
    RUN(test_view_sent_at_switch);
    RUN(test_slots_copied_once);
    RUN(test_slot_odd_not_copied);
    RUN(test_slot_torn_clears_ok);
    RUN(test_delete_tap_steps);
    T_DONE();
}
