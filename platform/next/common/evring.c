/* SPDX-License-Identifier: MIT */
/* NBNX event ring, Z80 side: see evring.h. Portable C (z88dk for the Next, cc for the host test).
 * Every store goes through EVR_WR so the host test can log the publish order; the Pi reads [tail, head), so the
 * entry must be complete before head moves. No apostrophes in this file (z88dk pragma pre-pass). */
#include "evring.h"
#include "../../proto/nbnx.h"

#ifndef EVR_WR
#define EVR_WR(p, v) (*(volatile uint8_t *)(p) = (uint8_t)(v))
#endif

static uint8_t *evr_page;

void evr_init(uint8_t *page)
{
    evr_page = page;
    EVR_WR(page + NBNX_OFF_EV_HEAD, 0);
    EVR_WR(page + NBNX_OFF_EV_DROP, 0);
}

uint8_t evr_push(uint8_t status, uint8_t d1, uint8_t d2, uint8_t tick)
{
    volatile uint8_t *pg = evr_page;
    uint8_t head = pg[NBNX_OFF_EV_HEAD];
    uint8_t *e;

    if ((uint8_t)(head + 1) == pg[NBNX_OFF_EV_TAIL]) {
        EVR_WR(evr_page + NBNX_OFF_EV_DROP, pg[NBNX_OFF_EV_DROP] + 1);
        return 0;
    }
    e = evr_page + NBNX_OFF_EVRING + 4 * (unsigned)head;
    EVR_WR(e + 0, status);
    EVR_WR(e + 1, d1);
    EVR_WR(e + 2, d2);
    EVR_WR(e + 3, tick);
    EVR_WR(evr_page + NBNX_OFF_EV_HEAD, head + 1);    /* last: publishes the entry */
    return 1;
}
