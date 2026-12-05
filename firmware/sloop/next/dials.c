/* SPDX-License-Identifier: GPL-3.0-only */
/* dials: see dials.h. No apostrophes in this file (z88dk pragma pre-pass). */
#include <stdint.h>
#define SL_IDS_NO_NAMES                /* the ids only */
#define SL_IDS_NO_LANES
#include "sloop_ids.h"
#include "../proto/sloop_cmd.h"
#include "dials.h"

/* The SLOOP id of each TRACKS dial (dial 0 global, the others per track) */
static const uint8_t dial_id[DIAL_N] = { SL_G_SWING, SL_P_LEVEL, SL_P_SLEN, SL_P_PAN };

void dials_step(dials_t *d, int8_t delta)
{
    d->pend[d->sel & (DIAL_N - 1)] += delta;
}

void dials_select(dials_t *d, int8_t dir)
{
    d->sel = (uint8_t)(d->sel + dir) & (DIAL_N - 1);
}

/* i: 0..3 the dials, 4 the sound, 5 the tempo. Sends the delta *p as its add command; clears it if it went. */
static uint8_t send_one(uint8_t i, int16_t *p, uint8_t track, dials_send_t send)
{
    uint8_t a[5], op, *v;

    a[0] = track;
    a[1] = SLC_MODE_ADD;
    a[4] = 0;
    v = a + 2;
    if (i == DIAL_SWING || i == 5) {
        op = SLC_GLOBAL;
        a[0] = i ? SL_G_BPM : SL_G_SWING;
    } else if (i == 4) {
        op = SLC_SOUND;
    } else {
        op = SLC_PARAM;
        a[1] = dial_id[i];
        a[2] = SLC_MODE_ADD;
        v = a + 3;
    }
    v[0] = (uint8_t)*p;
    v[1] = (uint8_t)((uint16_t)*p >> 8);
    if (!send(op, a))
        return 0;
    *p = 0;
    return 1;
}

static int16_t *pend_of(dials_t *d, uint8_t i)
{
    return i < DIAL_N ? &d->pend[i] : i == 4 ? &d->snd_pend : &d->bpm_pend;
}

uint8_t dials_flush(dials_t *d, uint8_t track, dials_send_t send)
{
    uint8_t i, n = 0;
    int16_t *p;

    for (i = 0; i < 6; i++) {
        p = pend_of(d, i);
        if (*p == 0)
            continue;
        if (!send_one(i, p, track, send))
            break;
        n++;
    }
    return n;
}

void dials_track_change(dials_t *d, uint8_t old, dials_send_t send)
{
    uint8_t i;
    int16_t *p;

    for (i = DIAL_LEVEL; i <= 4; i++) {
        p = pend_of(d, i);
        if (*p && !send_one(i, p, old, send))
            *p = 0;                    /* the ring is full: dropped rather than sent for the new track */
    }
}
