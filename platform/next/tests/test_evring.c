/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of next/common/evring.c, the Z80 side of the SLNX event ring. Every store the ring makes goes
 * through EVR_WR, which this test logs, so the publish order (entry first, head last) is checked. */
#include <stdint.h>
#include <string.h>
#include "../../pi/tests/t.h"
#include "../../proto/slnx.h"

static uint8_t page[0x2000];
static unsigned wlog[64], wlog_n;
#define EVR_WR(p, v) do { if (wlog_n < 64) wlog[wlog_n++] = (unsigned)((uint8_t *)(p) - page); \
                          *(volatile uint8_t *)(p) = (v); } while (0)
#include "../common/evring.c"

static void fresh(void)
{
    memset(page, 0, sizeof page);
    evr_init(page);
    wlog_n = 0;
}

static void push_then_fields(void)
{
    fresh();
    page[SLNX_OFF_EV_HEAD] = 7;          /* as if 7 events were already pushed and read */
    page[SLNX_OFF_EV_TAIL] = 7;
    CHECK(evr_push(SLNX_EV_ON | 0, 60, 100, 0x2A) == 1);
    CHECK(page[0x100 + 4 * 7 + 0] == (SLNX_EV_ON | 0));
    CHECK(page[0x100 + 4 * 7 + 1] == 60);
    CHECK(page[0x100 + 4 * 7 + 2] == 100);
    CHECK(page[0x100 + 4 * 7 + 3] == 0x2A);
    CHECK(page[SLNX_OFF_EV_HEAD] == 8);
    CHECK(page[SLNX_OFF_EV_TAIL] == 7);  /* the Pi field is never written */
    CHECK(page[SLNX_OFF_EV_DROP] == 0);
}

static void head_written_last(void)
{
    fresh();
    page[SLNX_OFF_EV_HEAD] = 255;        /* the wrap: entry 255, then head 0 */
    page[SLNX_OFF_EV_TAIL] = 200;
    CHECK(evr_push(SLNX_EV_OFF | 1, 61, 0, 3) == 1);
    CHECK(wlog_n == 5);
    for (unsigned i = 0; i + 1 < wlog_n && i < 4; i++)
        CHECK(wlog[i] >= SLNX_OFF_EVRING + 4 * 255 && wlog[i] < SLNX_OFF_EVRING + 4 * 256);
    CHECK(wlog[wlog_n - 1] == SLNX_OFF_EV_HEAD);
    CHECK(page[SLNX_OFF_EV_HEAD] == 0);
    CHECK(page[0x100 + 4 * 255 + 1] == 61);
}

static void full_ring_drops_and_counts(void)
{
    fresh();
    for (int i = 0; i < 255; i++)
        CHECK(evr_push(SLNX_EV_ON, (uint8_t)i, 100, (uint8_t)i) == 1);
    CHECK(page[SLNX_OFF_EV_HEAD] == 255);
    wlog_n = 0;
    CHECK(evr_push(SLNX_EV_ON, 1, 100, 0) == 0);
    CHECK(page[SLNX_OFF_EV_DROP] == 1);
    CHECK(page[SLNX_OFF_EV_HEAD] == 255);
    CHECK(wlog_n == 1 && wlog[0] == SLNX_OFF_EV_DROP);   /* nothing else touched */
    CHECK(page[0x100 + 4 * 255] == 0);
}

static void note_off_after_overflow(void)
{
    fresh();
    for (int i = 0; i < 255; i++)
        evr_push(SLNX_EV_ON, 60, 100, 0);
    CHECK(evr_push(SLNX_EV_OFF, 60, 0, 0) == 0);
    page[SLNX_OFF_EV_TAIL] = 1;          /* the Pi has read one entry */
    CHECK(evr_push(SLNX_EV_OFF, 60, 0, 9) == 1);
    CHECK(page[0x100 + 4 * 255 + 0] == SLNX_EV_OFF);
    CHECK(page[0x100 + 4 * 255 + 3] == 9);
    CHECK(page[SLNX_OFF_EV_HEAD] == 0);
    CHECK(page[SLNX_OFF_EV_DROP] == 1);
    CHECK(evr_push(SLNX_EV_ON, 62, 100, 0) == 0);        /* full again: head + 1 == tail */
    CHECK(page[SLNX_OFF_EV_DROP] == 2);
}

int main(void)
{
    RUN(push_then_fields);
    RUN(head_written_last);
    RUN(full_ring_drops_and_counts);
    RUN(note_off_after_overflow);
    T_DONE();
}
