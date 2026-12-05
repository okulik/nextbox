/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of dials.c: steps become "add" commands as the engine reads them (proto/sloop_cmd.h), and steps made
 * while the command ring is full add up into one command. */
#include <stdint.h>
#include <string.h>
#include "t.h"
#include "sloop_ids.h"
#include "../../proto/sloop_cmd.h"
#include "../dials.h"

/* A command ring double: records what went out, refuses while full > 0 (counting down) */
static struct { uint8_t op, a[5]; } sent[16];
static int nsent, full, cap = -1;   /* full: refusals to come; cap: commands it takes in all (-1 any) */

static uint8_t fake_send(uint8_t op, const uint8_t *a5)
{
    if (full > 0) {
        full--;
        return 0;
    }
    if (cap >= 0 && nsent >= cap)
        return 0;
    sent[nsent].op = op;
    memcpy(sent[nsent].a, a5, 5);
    nsent++;
    return (uint8_t)nsent;
}

static void reset(dials_t *d)
{
    memset(d, 0, sizeof *d);
    memset(sent, 0, sizeof sent);
    nsent = full = 0;
    cap = -1;
}

static int16_t i16(const uint8_t *b)
{
    return (int16_t)(uint16_t)(b[0] | b[1] << 8);
}

static void test_flush_sends_add(void)
{
    dials_t d;

    reset(&d);
    d.sel = DIAL_SWING;
    dials_step(&d, 1);
    dials_step(&d, 1);
    dials_step(&d, 1);
    CHECK(dials_flush(&d, 1, fake_send) == 1);
    CHECK(nsent == 1);
    CHECK(sent[0].op == SLC_GLOBAL);
    CHECK(sent[0].a[0] == SL_G_SWING && sent[0].a[1] == SLC_MODE_ADD && sent[0].a[2] == 3 && sent[0].a[3] == 0);
    CHECK(d.pend[DIAL_SWING] == 0);
    CHECK(dials_flush(&d, 1, fake_send) == 0);            /* nothing left */
    CHECK(nsent == 1);
}

static void test_coalesce_when_full(void)
{
    dials_t d;

    reset(&d);
    d.sel = DIAL_SWING;
    full = 2;
    dials_step(&d, 1);
    CHECK(dials_flush(&d, 0, fake_send) == 0);
    dials_step(&d, 1);
    CHECK(dials_flush(&d, 0, fake_send) == 0);
    dials_step(&d, 1);
    CHECK(dials_flush(&d, 0, fake_send) == 1);
    CHECK(nsent == 1);
    CHECK(sent[0].op == SLC_GLOBAL && sent[0].a[0] == SL_G_SWING && i16(sent[0].a + 2) == 3);
}

static void test_param_uses_track(void)
{
    dials_t d;

    reset(&d);
    d.sel = DIAL_LEVEL;
    dials_step(&d, 1);
    CHECK(dials_flush(&d, 2, fake_send) == 1);
    CHECK(sent[0].op == SLC_PARAM);
    CHECK(sent[0].a[0] == 2 && sent[0].a[1] == SL_P_LEVEL && sent[0].a[2] == SLC_MODE_ADD);
    CHECK(i16(sent[0].a + 3) == 1);

    /* STEPS and PAN, negative and big: i16 little-endian */
    reset(&d);
    d.sel = DIAL_STEPS;
    dials_step(&d, -10);
    d.sel = DIAL_PAN;
    dials_step(&d, -1);
    dials_step(&d, -10);
    CHECK(dials_flush(&d, 3, fake_send) == 2);
    CHECK(sent[0].op == SLC_PARAM && sent[0].a[0] == 3 && sent[0].a[1] == SL_P_SLEN && i16(sent[0].a + 3) == -10);
    CHECK(sent[0].a[3] == 0xF6 && sent[0].a[4] == 0xFF);
    CHECK(sent[1].op == SLC_PARAM && sent[1].a[0] == 3 && sent[1].a[1] == SL_P_PAN && i16(sent[1].a + 3) == -11);
}

static void test_sound_and_tempo(void)
{
    dials_t d;

    reset(&d);
    d.snd_pend += 1;
    d.snd_pend += 1;
    d.bpm_pend += -10;
    d.bpm_pend += 1;
    CHECK(dials_flush(&d, 1, fake_send) == 2);
    CHECK(sent[0].op == SLC_SOUND && sent[0].a[0] == 1 && sent[0].a[1] == SLC_MODE_ADD && i16(sent[0].a + 2) == 2);
    CHECK(sent[1].op == SLC_GLOBAL && sent[1].a[0] == SL_G_BPM && sent[1].a[1] == SLC_MODE_ADD);
    CHECK(i16(sent[1].a + 2) == -9);
    CHECK(d.snd_pend == 0 && d.bpm_pend == 0);

    /* all three in order: the dial, the sound, the tempo */
    reset(&d);
    d.sel = DIAL_PAN;
    dials_step(&d, 1);
    d.snd_pend = -1;
    d.bpm_pend = 1;
    CHECK(dials_flush(&d, 0, fake_send) == 3);
    CHECK(sent[0].op == SLC_PARAM && sent[1].op == SLC_SOUND && sent[2].op == SLC_GLOBAL);
}

static void test_partial_flush(void)
{
    dials_t d;

    /* a ring with room for one: the first delta goes, the rest stays for the next flush */
    reset(&d);
    d.sel = DIAL_LEVEL;
    dials_step(&d, 5);
    d.bpm_pend = 2;
    cap = 1;
    CHECK(dials_flush(&d, 0, fake_send) == 1);
    CHECK(nsent == 1 && sent[0].op == SLC_PARAM);
    CHECK(d.pend[DIAL_LEVEL] == 0 && d.bpm_pend == 2);
    cap = -1;
    CHECK(dials_flush(&d, 0, fake_send) == 1);
    CHECK(nsent == 2 && sent[1].op == SLC_GLOBAL && sent[1].a[0] == SL_G_BPM && i16(sent[1].a + 2) == 2);

    /* the first try refused: nothing goes, nothing is lost */
    reset(&d);
    d.sel = DIAL_LEVEL;
    dials_step(&d, 5);
    d.bpm_pend = 2;
    full = 1;
    CHECK(dials_flush(&d, 0, fake_send) == 0);
    CHECK(d.pend[DIAL_LEVEL] == 5 && d.bpm_pend == 2);
    CHECK(dials_flush(&d, 0, fake_send) == 2);
    CHECK(d.pend[DIAL_LEVEL] == 0 && d.bpm_pend == 0);
}

static void test_select_wraps(void)
{
    dials_t d;

    reset(&d);
    dials_select(&d, 1);
    CHECK(d.sel == DIAL_LEVEL);
    dials_select(&d, 1);
    dials_select(&d, 1);
    CHECK(d.sel == DIAL_PAN);
    dials_select(&d, 1);
    CHECK(d.sel == DIAL_SWING);
    dials_select(&d, -1);
    CHECK(d.sel == DIAL_PAN);
    /* a step goes to the selected dial only */
    dials_step(&d, 10);
    CHECK(d.pend[DIAL_PAN] == 10 && d.pend[DIAL_SWING] == 0 && d.pend[DIAL_LEVEL] == 0 && d.pend[DIAL_STEPS] == 0);
}

static void test_track_change(void)
{
    dials_t d;

    /* what is pending for the old track goes out for it */
    reset(&d);
    d.sel = DIAL_LEVEL;
    dials_step(&d, 3);
    d.snd_pend = 1;
    dials_track_change(&d, 0, fake_send);
    CHECK(nsent == 2);
    CHECK(sent[0].op == SLC_PARAM && sent[0].a[0] == 0 && sent[0].a[1] == SL_P_LEVEL && i16(sent[0].a + 3) == 3);
    CHECK(sent[1].op == SLC_SOUND && sent[1].a[0] == 0);
    CHECK(d.pend[DIAL_LEVEL] == 0 && d.snd_pend == 0);

    /* with the ring full, the track deltas are dropped (never sent for the new track); SWING and BPM stay */
    reset(&d);
    d.pend[DIAL_SWING] = 4;
    d.pend[DIAL_STEPS] = 2;
    d.pend[DIAL_PAN] = -3;
    d.snd_pend = -1;
    d.bpm_pend = 5;
    full = 100;
    dials_track_change(&d, 1, fake_send);
    CHECK(nsent == 0);
    CHECK(d.pend[DIAL_SWING] == 4 && d.bpm_pend == 5);
    CHECK(d.pend[DIAL_LEVEL] == 0 && d.pend[DIAL_STEPS] == 0 && d.pend[DIAL_PAN] == 0 && d.snd_pend == 0);
    full = 0;
    CHECK(dials_flush(&d, 2, fake_send) == 2);
    CHECK(sent[0].op == SLC_GLOBAL && sent[0].a[0] == SL_G_SWING && i16(sent[0].a + 2) == 4);
    CHECK(sent[1].op == SLC_GLOBAL && sent[1].a[0] == SL_G_BPM && i16(sent[1].a + 2) == 5);
}

int main(void)
{
    RUN(test_flush_sends_add);
    RUN(test_coalesce_when_full);
    RUN(test_param_uses_track);
    RUN(test_sound_and_tempo);
    RUN(test_partial_flush);
    RUN(test_select_wraps);
    RUN(test_track_change);
    T_DONE();
}
