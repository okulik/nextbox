/* SPDX-License-Identifier: MIT */
/* Host test of next/common/bulk.c, the slot copy rule of the bulk pages (proto/slnx.h). */
#include <stdint.h>
#include <string.h>
#define BK_TEST 1
#include "../../pi/tests/t.h"
#include "../common/bulk.c"

static uint8_t slot[SLNX_BULK_HDR + 2044];

static void put(uint8_t seq, uint16_t len, const char *data)
{
    memset(slot, 0, sizeof slot);
    slot[SLNX_SLOT_SEQ] = seq;
    slot[SLNX_SLOT_VER] = 1;
    slot[SLNX_SLOT_LEN] = (uint8_t)len;
    slot[SLNX_SLOT_LEN + 1] = (uint8_t)(len >> 8);
    if (data)
        memcpy(slot + SLNX_BULK_HDR, data, strlen(data));
}

static void tear(void) { slot[SLNX_SLOT_SEQ] = 3; }

static void test_bulk_copy_ok(void)
{
    uint8_t dst[16] = {0}, seq = 9;
    uint16_t len = 0;
    put(2, 5, "ABCDE");
    CHECK(bk_copy(slot, dst, sizeof dst, 0, &seq, &len) == 1);
    CHECK(memcmp(dst, "ABCDE", 5) == 0);
    CHECK(seq == 2);
    CHECK(len == 5);
}

static void test_bulk_copy_same_seq_skipped(void)
{
    uint8_t dst[16], seq = 9;
    uint16_t len = 0;
    put(2, 5, "ABCDE");
    CHECK(bk_copy(slot, dst, sizeof dst, 2, &seq, &len) == 0);
    CHECK(seq == 9);
}

static void test_bulk_copy_odd_skipped(void)
{
    uint8_t dst[16], seq = 9;
    uint16_t len = 0;
    memset(dst, 0x55, sizeof dst);
    put(3, 5, "ABCDE");
    CHECK(bk_copy(slot, dst, sizeof dst, 0, &seq, &len) == 0);
    CHECK(dst[0] == 0x55);
    CHECK(seq == 9);
}

static void test_bulk_copy_torn_retries(void)
{
    uint8_t dst[16], seq = 9;
    uint16_t len = 0;
    put(2, 5, "ABCDE");
    bk_test_mid = tear;
    CHECK(bk_copy(slot, dst, sizeof dst, 0, &seq, &len) == 0);
    CHECK(seq == 9);
    bk_test_mid = 0;
    put(4, 5, "FGHIJ");
    CHECK(bk_copy(slot, dst, sizeof dst, 0, &seq, &len) == 1);
    CHECK(memcmp(dst, "FGHIJ", 5) == 0);
    CHECK(seq == 4);
}

static void test_bulk_copy_too_long(void)
{
    static uint8_t dst[1024];
    uint8_t seq = 9;
    uint16_t len = 0;
    put(2, 1025, "ABCDE");
    CHECK(bk_copy(slot, dst, 1024, 0, &seq, &len) == 0);
    CHECK(seq == 9);
}

static void test_bulk_copy_zero_seq(void)
{
    uint8_t dst[16], seq = 9;
    uint16_t len = 0;
    put(0, 5, "ABCDE");
    CHECK(bk_copy(slot, dst, sizeof dst, 1, &seq, &len) == 0);
    CHECK(seq == 9);
}

int main(void)
{
    RUN(test_bulk_copy_ok);
    RUN(test_bulk_copy_same_seq_skipped);
    RUN(test_bulk_copy_odd_skipped);
    RUN(test_bulk_copy_torn_retries);
    RUN(test_bulk_copy_too_long);
    RUN(test_bulk_copy_zero_seq);
    T_DONE();
}
