/* SPDX-License-Identifier: MIT */
/* Host test of next/common/stread.c, the Z80 side of the NBNX state block reader. ST_AFTER_COPY lets the test
 * play the Pi: it counts copies and can change the seq while a copy is in progress. */
#include <stdint.h>
#include <string.h>
#include "../../pi/tests/t.h"
#include "../../proto/nbnx.h"

static uint8_t page[0x2000];
static unsigned copies, bump_from, bump_to;   /* bump the seq on copies bump_from..bump_to (1-based) */
#define ST_TEST_HOOK 1
#define ST_AFTER_COPY() do { copies++; \
    if (copies >= bump_from && copies <= bump_to) page[NBNX_OFF_STATE_SEQ] += 2; } while (0)
#include "../common/stread.c"

static void fresh(uint8_t seq, uint16_t len, uint8_t ver)
{
    memset(page, 0, sizeof page);
    page[NBNX_OFF_STATE_SEQ] = seq;
    page[NBNX_OFF_STATE_LEN] = (uint8_t)len;
    page[NBNX_OFF_STATE_LEN + 1] = (uint8_t)(len >> 8);
    page[NBNX_OFF_STATE_VER] = ver;
    memcpy(page + NBNX_OFF_STATE, "ABCDEFGH", 8);
    copies = 0;
    bump_from = 1;
    bump_to = 0;
    st_init(page);
}

static void test_state_reads_once(void)
{
    uint8_t d[16], ver = 0;
    fresh(2, 5, 1);
    CHECK(st_read(d, sizeof d, &ver) == 5);
    CHECK(ver == 1);
    CHECK(memcmp(d, "ABCDE", 5) == 0);
    CHECK(st_read(d, sizeof d, &ver) == 0);
}

static void test_state_odd_waits(void)
{
    uint8_t d[16], ver = 0;
    fresh(3, 5, 1);
    CHECK(st_read(d, sizeof d, &ver) == 0);
    CHECK(copies == 0);
}

static void test_state_torn_read_retries(void)
{
    uint8_t d[16], ver = 0;
    fresh(2, 5, 1);
    bump_from = bump_to = 1;
    CHECK(st_read(d, sizeof d, &ver) == 5);
    CHECK(copies == 2);
    CHECK(page[NBNX_OFF_STATE_SEQ] == 4);
    CHECK(memcmp(d, "ABCDE", 5) == 0);
}

static void test_state_gives_up_after_4(void)
{
    uint8_t d[16], ver = 0;
    fresh(2, 5, 1);
    bump_to = 1000;
    CHECK(st_read(d, sizeof d, &ver) == 0);
    CHECK(copies == 4);
}

static void test_state_len_clamped(void)
{
    static uint8_t d[4096];
    uint8_t ver = 0;
    fresh(2, 3000, 1);
    memset(d, 0, sizeof d);
    CHECK(st_read(d, 128, &ver) == 128);
    CHECK(d[127 + 0] == 0 && d[0] == 'A');
    CHECK(d[128] == 0);                      /* nothing past max */
    fresh(4, 3000, 1);
    CHECK(st_read(d, sizeof d, &ver) == NBNX_STATE_MAX);
}

static void test_forget(void)
{
    uint8_t d[16], ver = 0;
    fresh(2, 5, 1);
    CHECK(st_read(d, sizeof d, &ver) == 5);
    CHECK(st_read(d, sizeof d, &ver) == 0);
    st_forget();
    CHECK(st_read(d, sizeof d, &ver) == 5);
}

int main(void)
{
    RUN(test_state_reads_once);
    RUN(test_state_odd_waits);
    RUN(test_state_torn_read_retries);
    RUN(test_state_gives_up_after_4);
    RUN(test_state_len_clamped);
    RUN(test_forget);
    T_DONE();
}
