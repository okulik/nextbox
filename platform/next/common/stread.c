/* SPDX-License-Identifier: MIT */
/* SLNX state block reader, Z80 side: see stread.h. ST_AFTER_COPY runs after each copy (test hook only).
 * No apostrophes in this file (z88dk pragma pre-pass). */
#include "stread.h"
#include "../../proto/slnx.h"

#ifndef ST_AFTER_COPY
#define ST_AFTER_COPY()
#endif

static uint8_t *st_page;
static uint8_t st_last;
static uint8_t st_have;

void st_init(uint8_t *page)
{
    st_page = page;
    st_have = 0;
}

void st_forget(void)
{
    st_have = 0;
}

uint16_t st_read(uint8_t *dst, uint16_t max, uint8_t *ver)
{
    volatile uint8_t *pg = st_page;
    uint8_t tries, s1, v;
    uint16_t len, i;

    for (tries = 0; tries < 4; tries++) {
        s1 = pg[SLNX_OFF_STATE_SEQ];
        if (s1 & 1)
            continue;
        if (st_have && s1 == st_last)
            return 0;
        len = (uint16_t)(pg[SLNX_OFF_STATE_LEN] | ((uint16_t)pg[SLNX_OFF_STATE_LEN + 1] << 8));
        v = pg[SLNX_OFF_STATE_VER];
        if (len > SLNX_STATE_MAX)
            len = SLNX_STATE_MAX;
        if (len > max)
            len = max;
        for (i = 0; i < len; i++)
            dst[i] = pg[SLNX_OFF_STATE + i];
        ST_AFTER_COPY();
        if (pg[SLNX_OFF_STATE_SEQ] != s1)
            continue;
        *ver = v;
        st_last = s1;
        st_have = 1;
        return len;
    }
    return 0;
}
