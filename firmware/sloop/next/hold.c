/* SPDX-License-Identifier: GPL-3.0-only */
/* hold: see hold.h. Resident: the shared page has no room for it, and only main and applink call it. No
 * apostrophes in this file (z88dk pragma pre-pass). */
#include <stdint.h>
#include <string.h>
#include "hold.h"

#define CH_1    49
#define TXT_TRK 13                /* the digit of TRACK n */
#define TXT_BAR 31                /* the first fill cell */
static const char TXT[HOLD_TEXT_LEN + 1] = "CLEAR  TRACK 1  KEEP HOLDING  [-------------]";
/* Let go in stage s (hold_t: only ever 0..3): up or done nothing, down a tap, held a cancel */
static const uint8_t UP[4] = { HOLD_NONE, HOLD_TAP_UP, HOLD_CANCEL, HOLD_NONE };

uint8_t hold_tick(hold_t *h, uint8_t down, uint16_t now)
{
    uint8_t s = h->stage, n;
    uint16_t dt;

    if (!down) {
        h->stage = 0;
        return UP[s];
    }
    if (!s) {
        h->stage = 1;
        h->fill = 0;
        h->t0 = now;
        return HOLD_TAP;
    }
    if (s == 3)
        return HOLD_NONE;
    dt = (uint16_t)(now - h->t0);
    if ((s == 1 && dt >= HOLD_HELD_MS) || dt >= HOLD_DONE_MS) {
        h->stage = ++s;           /* 2 HOLD_HELD, then 3 HOLD_DONE: held first, so the undo of a tap goes before
                                   * the clear */
        return s;
    }
    n = (uint8_t)(dt / HOLD_STEP_MS);
    if (n != h->fill) {
        h->fill = n;
        return (uint8_t)HOLD_FILL(n);
    }
    return HOLD_NONE;
}

char *hold_text(char *b, uint8_t track, uint8_t n)
{
    uint8_t i;

    memcpy(b, TXT, sizeof TXT);
    b[TXT_TRK] = (char)(CH_1 + track);
    for (i = 0; i < n && i < HOLD_STEPS; i++)
        b[TXT_BAR + i] = HOLD_CH_FULL;
    return b;
}

uint8_t hold_line(char *b, uint8_t e, uint8_t track)
{
    if (e == HOLD_CANCEL || e == HOLD_TAP_UP)
        return HOLD_LINE_OFF;
    if (e < HOLD_FILL(0))         /* HOLD_TAP and HOLD_FILL(n) show, with the fill e & 15 */
        return HOLD_LINE_KEEP;
    hold_text(b, track, e & 15);
    return HOLD_LINE_SHOW;
}
