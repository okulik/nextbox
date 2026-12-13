/* SPDX-License-Identifier: MIT */
/* Host test of next/common/cmdring.c, the Z80 side of the NBNX command ring. Every store goes through CR_WR,
 * which this test logs, so the publish order (entry first, head last) is checked. */
#include <stdint.h>
#include <string.h>
#include "../../pi/tests/t.h"
#include "../../proto/nbnx.h"

static uint8_t page[0x2000];
static unsigned wlog[64], wlog_n;
static int torn_hook;
#define CR_TEST_HOOK 1
#define CR_WR(p, v) do { if (wlog_n < 64) wlog[wlog_n++] = (unsigned)((uint8_t *)(p) - page); \
                         *(volatile uint8_t *)(p) = (v); } while (0)
#define CR_BETWEEN() do { if (torn_hook) page[NBNX_OFF_REPLY_SEQ] ^= 1; } while (0)
#include "../common/cmdring.c"

static void fresh(void)
{
    memset(page, 0, sizeof page);
    cr_init(page);
    wlog_n = 0;
    torn_hook = 0;
}

static void test_send_layout(void)
{
    static const uint8_t a[5] = {1, 2, 3, 4, 5};
    fresh();
    CHECK(cr_send(0x12, a) == 1);
    CHECK(page[0x500] == 1);
    CHECK(page[0x501] == 0x12);
    for (int i = 0; i < 5; i++)
        CHECK(page[0x502 + i] == i + 1);
    CHECK(page[0x507] == ((0x5A + 1 + 0x12 + 1 + 2 + 3 + 4 + 5) & 0xFF));
    CHECK(page[NBNX_OFF_CMD_HEAD] == 1);
    CHECK(page[NBNX_OFF_CMD_TAIL] == 0);
}

static void test_head_written_last(void)
{
    static const uint8_t a[5] = {0};
    fresh();
    CHECK(cr_send(NBNX_OP_PING, a) == 1);
    CHECK(wlog_n == 9);
    CHECK(wlog[wlog_n - 1] == NBNX_OFF_CMD_HEAD);
    for (unsigned i = 0; i + 1 < wlog_n; i++)
        CHECK(wlog[i] >= NBNX_OFF_CMDRING && wlog[i] < NBNX_OFF_CMDRING + NBNX_CMD_LEN);
}

static void test_seq_skips_zero(void)
{
    static const uint8_t a[5] = {0};
    fresh();
    for (int i = 1; i <= 255; i++) {
        CHECK(cr_send(1, a) == i);
        page[NBNX_OFF_CMD_TAIL] = page[NBNX_OFF_CMD_HEAD];
    }
    CHECK(cr_send(1, a) == 1);
}

static void test_full_returns_0(void)
{
    static const uint8_t a[5] = {0};
    fresh();
    CHECK(cr_free() == 63);
    for (int i = 0; i < 63; i++)
        CHECK(cr_send(1, a) != 0);
    CHECK(page[NBNX_OFF_CMD_HEAD] == 63);
    CHECK(cr_free() == 0);
    CHECK(cr_send(1, a) == 0);
    CHECK(page[NBNX_OFF_CMD_HEAD] == 63);
    page[NBNX_OFF_CMD_TAIL] = 1;
    CHECK(cr_free() == 1);
    CHECK(cr_send(1, a) != 0);
    CHECK(page[NBNX_OFF_CMD_HEAD] == 0);
}

static void test_done_modular(void)
{
    uint8_t st = 0xEE;
    fresh();
    page[NBNX_OFF_REPLY_SEQ] = 3;
    page[NBNX_OFF_REPLY_ST] = NBNX_RS_BADARG;
    CHECK(cr_done(2, &st) == 1);
    CHECK(st == NBNX_RS_BADARG);
    CHECK(cr_done(3, &st) == 1);
    CHECK(cr_done(4, &st) == 0);
    page[NBNX_OFF_REPLY_SEQ] = 2;
    CHECK(cr_done(250, &st) == 1);
}

static void test_done_torn(void)
{
    uint8_t st = 0;
    fresh();
    page[NBNX_OFF_REPLY_SEQ] = 4;
    torn_hook = 1;
    CHECK(cr_done(2, &st) == 0);
}

int main(void)
{
    RUN(test_send_layout);
    RUN(test_head_written_last);
    RUN(test_seq_skips_zero);
    RUN(test_full_returns_0);
    RUN(test_done_modular);
    RUN(test_done_torn);
    T_DONE();
}
