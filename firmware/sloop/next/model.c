/* SPDX-License-Identifier: GPL-3.0-only */
/* model: see model.h. No apostrophes in this file (z88dk pragma pre-pass). */
#include <string.h>
#include "model.h"

static int16_t get16(const uint8_t *b)
{
    return (int16_t)(uint16_t)(b[0] | (uint16_t)b[1] << 8);
}

uint8_t sl_decode(const uint8_t *buf, uint16_t len, uint8_t ver, sl_view_t *v)
{
    const uint8_t *b;
    sl_track_t *t;
    uint8_t k;

    if (ver != SLS_VER || len < SLS_LEN)
        return 0;
    v->flags = buf[SLS_FLAGS];
    v->sel = buf[SLS_SEL];
    v->solo = buf[SLS_SOLO];
    v->click = buf[SLS_CLICK];
    v->bpm = get16(buf + SLS_BPM);
    v->swing = get16(buf + SLS_SWING);
    v->tune = get16(buf + SLS_TUNE);
    for (k = 0; k < SL_NTRACKS; k++) {
        b = buf + SLS_TRK(k);
        t = &v->trk[k];
        t->engine = b[SLS_T_ENGINE];
        t->flags = b[SLS_T_FLAGS];
        t->sound = (uint16_t)get16(b + SLS_T_SOUND);
        t->level = get16(b + SLS_T_LEVEL);
        t->pan = get16(b + SLS_T_PAN);
        t->slen = get16(b + SLS_T_SLEN);
        t->pos = (int8_t)b[SLS_T_POS];
        memcpy(t->occ, b + SLS_T_OCC, sizeof t->occ);
    }
    return 1;
}

uint16_t sl_diff(const sl_view_t *a, const sl_view_t *b)
{
    const sl_track_t *s, *t;
    uint16_t d = 0;
    uint8_t k;

    if (a->flags != b->flags || a->sel != b->sel || a->solo != b->solo || a->click != b->click ||
        a->bpm != b->bpm || a->swing != b->swing || a->tune != b->tune)
        d |= SLD_HEAD;
    for (k = 0; k < SL_NTRACKS; k++) {
        s = &a->trk[k];
        t = &b->trk[k];
        /* SLS_TF_STEPS follows the occupancy, so it counts as the steps, not the text */
        if (s->engine != t->engine || ((s->flags ^ t->flags) & (uint8_t)~SLS_TF_STEPS) || s->sound != t->sound ||
            s->level != t->level || s->pan != t->pan || s->slen != t->slen)
            d |= SLD_TRK(k);
        if (memcmp(s->occ, t->occ, sizeof s->occ) || ((s->flags ^ t->flags) & SLS_TF_STEPS))
            d |= SLD_STEPS(k);
        if (s->pos != t->pos)
            d |= SLD_POS;
    }
    return d;
}
