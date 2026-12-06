/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of hold.c (the DELETE hold and its ring timing, spec 10.10) and of what the app sends for it
 * (applink.c al_delete), through a fake send that records the ops. */
#include <stdint.h>
#include <string.h>
#include "t.h"
#include "../hold.h"
#include "../applink.h"
#include "../../proto/sloop_cmd.h"

/* The events of one key held from t = 0 to up (ms; 0xFFFF: never released), sampled every 20 ms as the app
 * frames do, with the press and the release at their own times */
static int n_tap, n_ring, n_done, n_cancel, n_fill, last_fill;

static void count(uint8_t e)
{
    if (e == HOLD_TAP)
        n_tap++;
    else if (e == HOLD_RING)
        n_ring++;
    else if (e == HOLD_DONE)
        n_done++;
    else if (e == HOLD_CANCEL)
        n_cancel++;
    else if (HOLD_IS_FILL(e)) {
        n_fill++;
        last_fill = e - HOLD_FILL(0);
    }
}

static void run(hold_t *h, uint16_t up, uint16_t end)
{
    uint16_t t;

    n_tap = n_ring = n_done = n_cancel = n_fill = 0;
    last_fill = -1;
    memset(h, 0, sizeof *h);
    for (t = 0; t <= end; t += 20)
        count(hold_tick(h, t < up, (uint16_t)(1000 + t)));   /* a tick count that does not start at 0 */
}

static void test_hold_tap(void)
{
    hold_t h;

    memset(&h, 0, sizeof h);
    CHECK(hold_tick(&h, 0, 5) == HOLD_NONE);
    CHECK(hold_tick(&h, 1, 10) == HOLD_TAP);          /* at the press, at once */
    CHECK(hold_tick(&h, 1, 200) == HOLD_NONE);
    CHECK(hold_tick(&h, 0, 310) == HOLD_NONE);        /* released at 300 ms: nothing more */
    CHECK(hold_tick(&h, 0, 2500) == HOLD_NONE);
    run(&h, 300, 3000);
    CHECK(n_tap == 1 && n_ring == 0 && n_done == 0 && n_cancel == 0 && n_fill == 0);
}

static void test_hold_released_early(void)
{
    hold_t h;

    run(&h, 1500, 3000);
    CHECK(n_tap == 1);
    CHECK(n_ring == 1);
    CHECK(n_cancel == 1);
    CHECK(n_done == 0);
    CHECK(n_fill > 0 && last_fill < 13);
}

static void test_hold_clears_once(void)
{
    hold_t h;

    run(&h, 0xFFFF, 4000);
    CHECK(n_tap == 1 && n_ring == 1 && n_done == 1 && n_cancel == 0);
    CHECK(last_fill == 12);                           /* the fill climbs to 12, DONE is the 13th */
    /* the timing: the ring at 0.7 s, DONE at 2.0 s */
    memset(&h, 0, sizeof h);
    CHECK(hold_tick(&h, 1, 0) == HOLD_TAP);
    CHECK(hold_tick(&h, 1, 699) == HOLD_NONE);
    CHECK(hold_tick(&h, 1, 700) == HOLD_RING);
    CHECK(hold_tick(&h, 1, 799) == HOLD_NONE);
    CHECK(hold_tick(&h, 1, 800) == HOLD_FILL(1));
    CHECK(hold_tick(&h, 1, 1999) == HOLD_FILL(12));
    CHECK(hold_tick(&h, 1, 2000) == HOLD_DONE);
    CHECK(hold_tick(&h, 1, 2100) == HOLD_NONE);
    CHECK(hold_tick(&h, 0, 2200) == HOLD_NONE);       /* released after DONE: no cancel */
    CHECK(hold_tick(&h, 1, 3000) == HOLD_TAP);        /* a new press starts again */
}

/* The ring as text: SLOOP words, the track, the fill */
static void test_hold_text(void)
{
    char b[HOLD_TEXT_LEN + 1];

    memset(b, 0x55, sizeof b);
    CHECK(strcmp(hold_text(b, 0, 0), "CLEAR  TRACK 1  KEEP HOLDING  [-------------]") == 0);
    CHECK(strlen(b) == HOLD_TEXT_LEN);
    CHECK(strcmp(hold_text(b, 1, 5), "CLEAR  TRACK 2  KEEP HOLDING  [=====--------]") == 0);
    CHECK(strcmp(hold_text(b, 3, 12), "CLEAR  TRACK 4  KEEP HOLDING  [============-]") == 0);
    CHECK(strcmp(hold_text(b, 3, 13), "CLEAR  TRACK 4  KEEP HOLDING  [=============]") == 0);
    CHECK(strcmp(hold_text(b, 3, 200), "CLEAR  TRACK 4  KEEP HOLDING  [=============]") == 0);
}

/* ---- what the app sends: applink.c al_delete with a fake send ---- */

static uint8_t ops[64][6];
static int n_ops;
static uint8_t refuse;            /* the ring is full: send refuses */

static uint8_t fake_send(uint8_t op, const uint8_t *a5)
{
    if (refuse)
        return 0;
    if (n_ops < 64) {
        ops[n_ops][0] = op;
        memcpy(&ops[n_ops][1], a5, 5);
        n_ops++;
    }
    return 1;
}

static al_t linked(uint8_t view)
{
    al_t s;
    uint16_t hb;

    memset(&s, 0, sizeof s);
    s.send = fake_send;
    al_view(&s, view, 0);
    for (hb = 1; hb < 4; hb++)                        /* nextboxd attaches: the view goes */
        al_frame(&s, hb, 1);
    n_ops = 0;
    return s;
}

static void test_hold_notes_undo_first(void)
{
    al_t s = linked(SLV_NOTES);
    uint16_t t;
    int at_ring = -1;

    for (t = 0; t <= 2100; t += 20) {
        al_delete(&s, 1, t, 1);
        if (at_ring < 0 && n_ops == 2)
            at_ring = t;
    }
    al_delete(&s, 0, 2120, 1);
    CHECK(n_ops == 3);
    CHECK(ops[0][0] == SLC_EDIT && ops[0][1] == SLE_N_DELETE);      /* the tap: the note under edit */
    CHECK(ops[1][0] == SLC_UNDO && ops[1][1] == 0);                 /* the ring: the note comes back */
    CHECK(at_ring == 700);
    CHECK(ops[2][0] == SLC_CLEAR && ops[2][1] == 1);                /* then the track */
}

/* On TRACKS the tap does nothing, the ring sends no undo, the clear goes to the track of the press */
static void test_hold_tracks_clear_only(void)
{
    al_t s = linked(SLV_TRACKS);
    uint16_t t;

    for (t = 0; t <= 2500; t += 20)
        al_delete(&s, 1, t, t < 100 ? 2 : 0);
    al_delete(&s, 0, 2520, 0);
    CHECK(n_ops == 1);
    CHECK(ops[0][0] == SLC_CLEAR && ops[0][1] == 2);
}

/* Let go between the ring and the clear: the tap only, and on NOTES its undo; no clear */
static void test_hold_cancel_sends_no_clear(void)
{
    al_t s = linked(SLV_NOTES);
    uint16_t t;
    uint8_t e = HOLD_NONE;

    for (t = 0; t <= 1200; t += 20)
        al_delete(&s, 1, t, 0);
    e = al_delete(&s, 0, 1220, 0);
    CHECK(e == HOLD_CANCEL);
    CHECK(n_ops == 2);
    CHECK(ops[0][0] == SLC_EDIT && ops[1][0] == SLC_UNDO);
    for (t = 1240; t <= 3000; t += 20)
        al_delete(&s, 0, t, 0);
    CHECK(n_ops == 2);
}

/* The delete did not go (the ring full at the tap): no undo at the ring, it would undo the edit before */
static void test_hold_notes_refused_no_undo(void)
{
    al_t s = linked(SLV_NOTES);
    uint16_t t;

    refuse = 1;
    al_delete(&s, 1, 0, 0);
    refuse = 0;
    for (t = 20; t <= 2100; t += 20)
        al_delete(&s, 1, t, 0);
    CHECK(n_ops == 1 && ops[0][0] == SLC_CLEAR);
}

int main(void)
{
    RUN(test_hold_tap);
    RUN(test_hold_released_early);
    RUN(test_hold_clears_once);
    RUN(test_hold_text);
    RUN(test_hold_notes_undo_first);
    RUN(test_hold_tracks_clear_only);
    RUN(test_hold_cancel_sends_no_clear);
    RUN(test_hold_notes_refused_no_undo);
    T_DONE();
}
