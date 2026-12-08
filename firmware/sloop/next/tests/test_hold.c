/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of hold.c (the DELETE hold and its ring timing, spec 10.10) and of what the app sends for it
 * (applink.c al_delete), through a fake send that records the ops. */
#include <stdint.h>
#include <string.h>
#include "t.h"
#include "../hold.h"
#include "../applink.h"
#include "../scr.h"
#include "../../proto/sloop_cmd.h"

/* The events of one key held from t = 0 to up (ms; 0xFFFF: never released), sampled every 20 ms as the app
 * frames do, with the press and the release at their own times */
static int n_tap, n_held, n_done, n_cancel, n_tapup, n_fill, last_fill;

static void count(uint8_t e)
{
    if (e == HOLD_TAP)
        n_tap++;
    else if (e == HOLD_HELD)
        n_held++;
    else if (e == HOLD_DONE)
        n_done++;
    else if (e == HOLD_CANCEL)
        n_cancel++;
    else if (e == HOLD_TAP_UP)
        n_tapup++;
    else if (HOLD_IS_FILL(e)) {
        n_fill++;
        last_fill = e - HOLD_FILL(0);
    }
}

static void run(hold_t *h, uint16_t up, uint16_t end)
{
    uint16_t t;

    n_tap = n_held = n_done = n_cancel = n_tapup = n_fill = 0;
    last_fill = -1;
    memset(h, 0, sizeof *h);
    for (t = 0; t <= end; t += 20)
        count(hold_tick(h, t < up, (uint16_t)(1000 + t)));   /* a tick count that does not start at 0 */
}

/* A tap: the press at once, and the ring goes again when it is let go (owner O1: the ring from the press); let go
 * before 0.7 s is its own event, HOLD_TAP_UP (final review: the STEPS tap acts there) */
static void test_hold_tap(void)
{
    hold_t h;

    memset(&h, 0, sizeof h);
    CHECK(hold_tick(&h, 0, 5) == HOLD_NONE);
    CHECK(hold_tick(&h, 1, 10) == HOLD_TAP);          /* at the press, at once */
    CHECK(hold_tick(&h, 1, 100) == HOLD_NONE);
    CHECK(hold_tick(&h, 0, 310) == HOLD_TAP_UP);      /* released at 300 ms: a tap, the ring goes */
    CHECK(hold_tick(&h, 0, 2500) == HOLD_NONE);
    run(&h, 300, 3000);
    CHECK(n_tap == 1 && n_held == 0 && n_done == 0 && n_cancel == 0 && n_tapup == 1 && n_fill == 1);
    memset(&h, 0, sizeof h);
    CHECK(hold_tick(&h, 1, 0) == HOLD_TAP);
    CHECK(hold_tick(&h, 1, 699) == HOLD_FILL(4));
    CHECK(hold_tick(&h, 0, 719) == HOLD_TAP_UP);      /* the last frame down was before 0.7 s: still a tap */
    CHECK(hold_tick(&h, 1, 1000) == HOLD_TAP);
    CHECK(hold_tick(&h, 1, 1700) == HOLD_HELD);
    CHECK(hold_tick(&h, 0, 1720) == HOLD_CANCEL);     /* past 0.7 s: not a tap */
}

static void test_hold_released_early(void)
{
    hold_t h;

    run(&h, 1500, 3000);
    CHECK(n_tap == 1);
    CHECK(n_held == 1);
    CHECK(n_cancel == 1 && n_tapup == 0);
    CHECK(n_done == 0);
    CHECK(n_fill == 10 && last_fill == 10);           /* 1480 ms: 10 cells; the bar never full */
}

static void test_hold_clears_once(void)
{
    hold_t h;

    run(&h, 0xFFFF, 4000);
    CHECK(n_tap == 1 && n_held == 1 && n_done == 1 && n_cancel == 0);
    CHECK(n_fill == 13 && last_fill == 13);           /* the fill climbs to 13, full, before DONE */
    /* the timing: one step each 143 ms (2000 / 14, rounded up), so the 13th, the full bar, lands at 1859 ms,
     * 141 ms before DONE at 2.0 s, and a 14th (2002 ms) never comes; held at 0.7 s (owner O1: the bar must be seen
     * full before the clear) */
    CHECK(HOLD_STEP_MS == 143);
    CHECK(HOLD_STEPS * HOLD_STEP_MS + 100 <= HOLD_DONE_MS);       /* full at least 100 ms before the clear */
    CHECK((HOLD_STEPS + 1) * HOLD_STEP_MS >= HOLD_DONE_MS);       /* no fill past 13 */
    memset(&h, 0, sizeof h);
    CHECK(hold_tick(&h, 1, 0) == HOLD_TAP);
    CHECK(hold_tick(&h, 1, 142) == HOLD_NONE);
    CHECK(hold_tick(&h, 1, 143) == HOLD_FILL(1));
    CHECK(hold_tick(&h, 1, 699) == HOLD_FILL(4));
    CHECK(hold_tick(&h, 1, 700) == HOLD_HELD);
    CHECK(hold_tick(&h, 1, 714) == HOLD_NONE);
    CHECK(hold_tick(&h, 1, 715) == HOLD_FILL(5));
    CHECK(hold_tick(&h, 1, 1715) == HOLD_FILL(11));
    CHECK(hold_tick(&h, 1, 1716) == HOLD_FILL(12));
    CHECK(hold_tick(&h, 1, 1858) == HOLD_NONE);
    CHECK(hold_tick(&h, 1, 1859) == HOLD_FILL(13));   /* full */
    CHECK(hold_tick(&h, 1, 1999) == HOLD_NONE);       /* no 14th */
    CHECK(hold_tick(&h, 1, 2000) == HOLD_DONE);
    CHECK(hold_tick(&h, 1, 2100) == HOLD_NONE);
    CHECK(hold_tick(&h, 0, 2200) == HOLD_NONE);       /* released after DONE: no cancel */
    CHECK(hold_tick(&h, 1, 3000) == HOLD_TAP);        /* a new press starts again */
    CHECK(hold_tick(&h, 1, 3100) == HOLD_NONE);       /* its fill from 0 */
    CHECK(hold_tick(&h, 1, 3143) == HOLD_FILL(1));
    /* a late frame: held then done, in that order (the undo of a NOTES tap before the clear) */
    memset(&h, 0, sizeof h);
    CHECK(hold_tick(&h, 1, 65000) == HOLD_TAP);       /* the tick wraps */
    CHECK(hold_tick(&h, 1, 1500) == HOLD_HELD);
    CHECK(hold_tick(&h, 1, 1520) == HOLD_DONE);
}

/* The ring as text: SLOOP words, the track, the fill in solid squares (owner O1: not =) */
static void test_hold_text(void)
{
    static const uint8_t square[8] = { 0, 0x7E, 0x7E, 0x7E, 0x7E, 0x7E, 0x7E, 0 };  /* U+25A0 of unscii, 6 x 6 */
    char b[HOLD_TEXT_LEN + 1];

    memset(b, 0x55, sizeof b);
    CHECK(strcmp(hold_text(b, 0, 0), "CLEAR  TRACK 1  KEEP HOLDING  [-------------]") == 0);
    CHECK(strlen(b) == HOLD_TEXT_LEN);
    CHECK(strcmp(hold_text(b, 1, 5), "CLEAR  TRACK 2  KEEP HOLDING  [\x7F\x7F\x7F\x7F\x7F--------]") == 0);
    CHECK(strcmp(hold_text(b, 3, 12), "CLEAR  TRACK 4  KEEP HOLDING  "
                                      "[\x7F\x7F\x7F\x7F\x7F\x7F\x7F\x7F\x7F\x7F\x7F\x7F-]") == 0);
    CHECK(strcmp(hold_text(b, 3, 13), "CLEAR  TRACK 4  KEEP HOLDING  "
                                      "[\x7F\x7F\x7F\x7F\x7F\x7F\x7F\x7F\x7F\x7F\x7F\x7F\x7F]") == 0);
    CHECK(strcmp(hold_text(b, 3, 200), "CLEAR  TRACK 4  KEEP HOLDING  "
                                       "[\x7F\x7F\x7F\x7F\x7F\x7F\x7F\x7F\x7F\x7F\x7F\x7F\x7F]") == 0);
    CHECK(HOLD_CH_FULL == 0x7F);
    CHECK(memcmp(scr_font8(HOLD_CH_FULL), square, 8) == 0);  /* the glyph of the fill, on every screen */
}

/* What each event shows (main.c del): the ring at the press, its fill, gone when let go early, kept at DONE */
static void test_hold_line(void)
{
    char b[HOLD_TEXT_LEN + 1];

    memset(b, 0, sizeof b);
    CHECK(hold_line(b, HOLD_TAP, 2) == HOLD_LINE_SHOW);
    CHECK(strcmp(b, "CLEAR  TRACK 3  KEEP HOLDING  [-------------]") == 0);
    CHECK(hold_line(b, HOLD_FILL(3), 2) == HOLD_LINE_SHOW);
    CHECK(strcmp(b, "CLEAR  TRACK 3  KEEP HOLDING  [\x7F\x7F\x7F----------]") == 0);
    CHECK(hold_line(b, HOLD_FILL(13), 2) == HOLD_LINE_SHOW);
    CHECK(strcmp(b, "CLEAR  TRACK 3  KEEP HOLDING  [\x7F\x7F\x7F\x7F\x7F\x7F\x7F\x7F\x7F\x7F\x7F\x7F\x7F]") == 0);
    CHECK(hold_line(b, HOLD_HELD, 2) == HOLD_LINE_KEEP);
    CHECK(hold_line(b, HOLD_DONE, 2) == HOLD_LINE_KEEP);
    CHECK(hold_line(b, HOLD_NONE, 2) == HOLD_LINE_KEEP);
    CHECK(HOLD_IS_FILL(HOLD_FILL(13)) && !HOLD_IS_FILL(HOLD_TAP) && !HOLD_IS_FILL(HOLD_DONE));
    CHECK(hold_line(b, HOLD_CANCEL, 2) == HOLD_LINE_OFF);
    CHECK(hold_line(b, HOLD_TAP_UP, 2) == HOLD_LINE_OFF);  /* a tap let go: the line goes too */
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
    CHECK(ops[1][0] == SLC_UNDO && ops[1][1] == 0);                 /* held 0.7 s: the note comes back */
    CHECK(at_ring == 700);
    CHECK(ops[2][0] == SLC_CLEAR && ops[2][1] == 1);                /* then the track */
}

/* On TRACKS the tap does nothing, the hold sends no undo, the clear goes to the track of the press */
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

/* Let go between 0.7 s and the clear: the tap only, and on NOTES its undo; no clear */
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

/* The delete did not go (the command ring full at the tap): no undo at 0.7 s, it would undo the edit before */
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

/* As main.c del: al_delete then hold_line, every 20 ms, the line as the screen would show it. The key is down
 * from 0 to up; shown[t / 20] is the number of filled cells at t, -1 for no line; sent[t / 20] the ops sent by
 * then. */
static char line[HOLD_TEXT_LEN + 1];
static int shown[160], sent[160];

static int squares(const char *b)
{
    int n = 0;

    while (*b)
        n += *b++ == (char)HOLD_CH_FULL;
    return n;
}

static void frames(al_t *s, uint16_t up, uint16_t end)
{
    char b[HOLD_TEXT_LEN + 1];
    uint16_t t;
    uint8_t r;

    line[0] = 0;
    for (t = 0; t <= end; t += 20) {
        r = hold_line(b, al_delete(s, t < up, t, 1), s->del_trk);
        if (r == HOLD_LINE_SHOW)
            strcpy(line, b);
        else if (r == HOLD_LINE_OFF)
            line[0] = 0;
        shown[t / 20] = line[0] ? squares(line) : -1;
        sent[t / 20] = n_ops;
    }
}

/* Held to the end: the ring from the press (no wait of 0.7 s), filling over the whole hold, all 13 cells on screen
 * from 1860 ms, seven frames before the clear at 2.0 s (owner O1: the bar never showed full, and read as late);
 * let go at 1.5 s: the line goes, nothing cleared */
static void test_hold_screen(void)
{
    al_t s = linked(SLV_TRACKS);
    uint16_t t;

    frames(&s, 0xFFFF, 2100);
    CHECK(shown[0] == 0);                             /* the press: the empty ring at once */
    CHECK(strcmp(line, "CLEAR  TRACK 2  KEEP HOLDING  "
                       "[\x7F\x7F\x7F\x7F\x7F\x7F\x7F\x7F\x7F\x7F\x7F\x7F\x7F]") == 0);
    CHECK(shown[160 / 20] == 1 && shown[700 / 20] == 4 && shown[1000 / 20] == 6);
    for (t = 20; t <= 2100; t += 20)                  /* steady: never back, never more than a cell a frame */
        CHECK(shown[t / 20] >= shown[t / 20 - 1] && shown[t / 20] <= shown[t / 20 - 1] + 1);
    CHECK(shown[1840 / 20] == 12);
    for (t = 1860; t <= 2100; t += 20)                /* full, and kept full through the clear */
        CHECK(shown[t / 20] == HOLD_STEPS);
    CHECK(sent[1980 / 20] == 0 && sent[2000 / 20] == 1);             /* the clear at 2.0 s, not before */
    CHECK(n_ops == 1 && ops[0][0] == SLC_CLEAR && ops[0][1] == 1);
    s = linked(SLV_TRACKS);
    frames(&s, 1500, 3000);
    CHECK(shown[1480 / 20] == 10 && shown[1500 / 20] == -1 && shown[3000 / 20] == -1);
    CHECK(n_ops == 0);
}

/* NOTES: a tap under 0.7 s deletes the note and sends no undo; the line shows while it is down, then goes */
static void test_hold_notes_tap_no_undo(void)
{
    al_t s = linked(SLV_NOTES);

    frames(&s, 680, 3000);
    CHECK(n_ops == 1 && ops[0][0] == SLC_EDIT && ops[0][1] == SLE_N_DELETE);
    CHECK(shown[0] == 0 && shown[660 / 20] == 4 && shown[680 / 20] == -1);
    s = linked(SLV_NOTES);                            /* held to 0.72 s: past a tap, the undo goes */
    frames(&s, 720, 3000);
    CHECK(n_ops == 2 && ops[1][0] == SLC_UNDO && ops[1][1] == 0);
    CHECK(shown[720 / 20] == -1);
}

/* STEPS with a step held (final review, Critical 1): the tap acts when DELETE is let go before 0.7 s, one
 * SLE_H_CLEAR at the release and never an undo (the Pi keeps one undo session for the whole STEPS opening, so an
 * undo would take back every step edit since it opened); the ring from the press all the same (owner O1) */
static void test_hold_steps_tap_at_release(void)
{
    al_t s = linked(SLV_STEPS);

    s.held = 1;
    frames(&s, 680, 3000);
    CHECK(n_ops == 1 && ops[0][0] == SLC_EDIT && ops[0][1] == SLE_H_CLEAR);
    CHECK(sent[0] == 0 && sent[660 / 20] == 0 && sent[680 / 20] == 1);  /* at the release, not at the press */
    CHECK(shown[0] == 0 && shown[660 / 20] == 4 && shown[680 / 20] == -1);
    s = linked(SLV_STEPS);                            /* a short tap, 60 ms */
    s.held = 1;
    frames(&s, 60, 1000);
    CHECK(n_ops == 1 && ops[0][0] == SLC_EDIT && ops[0][1] == SLE_H_CLEAR && sent[60 / 20] == 1);
}

/* STEPS with a step held, let go between 0.7 s and 2 s: nothing at all (no clear of the step, no undo) */
static void test_hold_steps_held_sends_nothing(void)
{
    al_t s = linked(SLV_STEPS);

    s.held = 1;
    frames(&s, 720, 3000);
    CHECK(n_ops == 0);
    CHECK(shown[700 / 20] == 4 && shown[720 / 20] == -1);
    s = linked(SLV_STEPS);
    s.held = 1;
    frames(&s, 1980, 3000);
    CHECK(n_ops == 0 && shown[1960 / 20] == HOLD_STEPS && shown[1980 / 20] == -1);
}

/* STEPS with a step held, held to 2 s: the clear of the track only, at 2.0 s, once */
static void test_hold_steps_clear_only(void)
{
    al_t s = linked(SLV_STEPS);

    s.held = 1;
    frames(&s, 0xFFFF, 2500);
    CHECK(sent[1980 / 20] == 0 && sent[2000 / 20] == 1);
    al_delete(&s, 0, 2520, 1);
    CHECK(n_ops == 1 && ops[0][0] == SLC_CLEAR && ops[0][1] == 1);
}

/* STEPS with no step held: a tap sends nothing (also let go before 0.7 s), the hold the clear only */
static void test_hold_steps_none_held(void)
{
    al_t s = linked(SLV_STEPS);

    frames(&s, 300, 3000);
    CHECK(n_ops == 0);
    s = linked(SLV_STEPS);
    frames(&s, 1500, 3000);
    CHECK(n_ops == 0);
    s = linked(SLV_STEPS);
    frames(&s, 0xFFFF, 2100);
    CHECK(n_ops == 1 && ops[0][0] == SLC_CLEAR && ops[0][1] == 1);
}

int main(void)
{
    RUN(test_hold_tap);
    RUN(test_hold_released_early);
    RUN(test_hold_clears_once);
    RUN(test_hold_text);
    RUN(test_hold_line);
    RUN(test_hold_screen);
    RUN(test_hold_notes_tap_no_undo);
    RUN(test_hold_notes_undo_first);
    RUN(test_hold_tracks_clear_only);
    RUN(test_hold_cancel_sends_no_clear);
    RUN(test_hold_notes_refused_no_undo);
    RUN(test_hold_steps_tap_at_release);
    RUN(test_hold_steps_held_sends_nothing);
    RUN(test_hold_steps_clear_only);
    RUN(test_hold_steps_none_held);
    T_DONE();
}
