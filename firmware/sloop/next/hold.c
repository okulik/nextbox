/* SPDX-License-Identifier: GPL-3.0-only */
/* hold: see hold.h. Resident: the shared page has no room for it, and only main and applink call it. No
 * apostrophes in this file (z88dk pragma pre-pass). */
#include <stdint.h>
#include <string.h>
#include "hold.h"

#define CH_1    49
#define CH_FULL 61                /* = */
#define CH_TOGO 45                /* - */
#define TXT_TRK 13                /* the digit of TRACK n */
#define TXT_BAR 31                /* the first fill cell */
static const char TXT[HOLD_TEXT_LEN + 1] = "CLEAR  TRACK 1  KEEP HOLDING  [-------------]";

uint8_t hold_tick(hold_t *h, uint8_t down, uint16_t now)
{
    uint16_t dt = (uint16_t)(now - h->t0);
    uint8_t n;

    if (!h->stage) {
        if (!down)
            return HOLD_NONE;
        h->stage = 1;
        h->t0 = now;
        return HOLD_TAP;
    }
    if (!down) {
        n = h->stage;
        h->stage = 0;
        return n == 2 ? HOLD_CANCEL : HOLD_NONE;
    }
    if (h->stage == 1) {
        if (dt < HOLD_RING_MS)
            return HOLD_NONE;
        h->stage = 2;
        h->fill = 0;
        return HOLD_RING;
    }
    if (h->stage == 2) {
        if (dt >= HOLD_DONE_MS) {
            h->stage = 3;
            return HOLD_DONE;
        }
        n = (uint8_t)((dt - HOLD_RING_MS) / HOLD_STEP_MS);
        if (n != h->fill) {
            h->fill = n;
            return (uint8_t)HOLD_FILL(n);
        }
    }
    return HOLD_NONE;
}

char *hold_text(char *b, uint8_t track, uint8_t n)
{
    uint8_t i;

    memcpy(b, TXT, sizeof TXT);
    b[TXT_TRK] = (char)(CH_1 + track);
    for (i = 0; i < n && i < HOLD_STEPS; i++)
        b[TXT_BAR + i] = CH_FULL;
    return b;
}
