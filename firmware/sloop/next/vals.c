/* SPDX-License-Identifier: GPL-3.0-only */
/* vals: see vals.h. No apostrophes in this file (z88dk pragma pre-pass). */
#include <stdint.h>
#include <string.h>
#include "../proto/sloop_cmd.h"
#include "vals.h"

/* The shared page (shared.h): main and every screen bank may call it */
#ifdef __SDCC
#pragma codeseg PAGE_56
#pragma constseg PAGE_56
#endif

/* Each call works on a static copy of *v (in, then out): sdcc reaches a static struct in far fewer bytes than one
 * through a pointer. Resident BSS, as every BSS of the page. */
static vals_t w;
#define IN(v)  memcpy(&w, (v), sizeof w)
#define OUT(v) memcpy((v), &w, sizeof w)

void vals_set(vals_t *v, const val_t *tab, uint8_t n)
{
    IN(v);
    w.tab = tab;
    w.n = n;
    w.sel = 0;
    OUT(v);
}

void vals_walk(vals_t *v, int8_t dir)
{
    uint8_t s;

    IN(v);
    s = (uint8_t)(w.sel + dir);
    if (s == 0xFF)
        s = w.n - 1;
    else if (s >= w.n)
        s = 0;
    w.sel = s;
    OUT(v);
}

uint8_t vals_step(vals_t *v, int8_t n, uint8_t track, vals_send_t send)
{
    const val_t *t;

    IN(v);
    t = w.tab + w.sel;
    if (t->kind == VK_LOCAL)
        return 0;
    if (w.pend && (t->kind != w.pkind || t->id != w.pid)) {
        if (!vals_flush(v, track, send))
            return 1;                 /* the ring is full: the sum made on the other value stays */
        w.pend = 0;                   /* (vals_flush took its own copy: w is still *v as it was) */
    }
    w.pkind = t->kind;
    w.pid = t->id;
    w.pend += n;
    OUT(v);
    return 1;
}

uint8_t vals_flush(vals_t *v, uint8_t track, vals_send_t send)
{
    uint8_t a[5], op = SLC_EDIT, *p = a + 2;

    if (!v->pend)
        return 0;
    IN(v);
    a[0] = w.pid;
    a[1] = SLC_MODE_ADD;
    a[4] = 0;
    if (w.pkind == VK_GLOBAL) {
        op = SLC_GLOBAL;
    } else if (w.pkind == VK_SOUND) {
        op = SLC_SOUND;
        a[0] = track;
    } else if (w.pkind == VK_PARAM) {
        op = SLC_PARAM;
        a[0] = track;
        a[1] = w.pid;
        a[2] = SLC_MODE_ADD;
        p = a + 3;
    }
    p[0] = (uint8_t)w.pend;
    p[1] = (uint8_t)((uint16_t)w.pend >> 8);
    if (!send(op, a))
        return 0;
    v->pend = 0;
    return 1;
}
