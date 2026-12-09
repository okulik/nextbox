/* SPDX-License-Identifier: MIT */
/* Host test of next/common/farea.c, the file area of the SLNX file block (proto/slnx.h). */
#include <stdint.h>
#include <string.h>
#define FA_TEST 1
#include "../../pi/tests/t.h"
#include "../common/farea.c"

static void setup(uint8_t seq, uint8_t who)
{
    memset((void *)fa_ctl, 0, sizeof fa_ctl);
    fa_test_mid = 0;
    fa_ctl[SLNX_OFF_F_SEQ] = seq;
    fa_ctl[SLNX_OFF_F_WHO] = who;
}

static void fields(uint16_t len, uint32_t crc, uint8_t kind)
{
    fa_ctl[SLNX_OFF_F_LEN] = (uint8_t)len;
    fa_ctl[SLNX_OFF_F_LEN + 1] = (uint8_t)(len >> 8);
    fa_ctl[SLNX_OFF_F_CRC] = (uint8_t)crc;
    fa_ctl[SLNX_OFF_F_CRC + 1] = (uint8_t)(crc >> 8);
    fa_ctl[SLNX_OFF_F_CRC + 2] = (uint8_t)(crc >> 16);
    fa_ctl[SLNX_OFF_F_CRC + 3] = (uint8_t)(crc >> 24);
    fa_ctl[SLNX_OFF_F_KIND] = kind;
}

static void test_begin_end_sequence(void)
{
    setup(4, SLNX_FW_PI);
    fa_begin();
    CHECK(fa_ctl[SLNX_OFF_F_SEQ] == 5);
    CHECK(fa_ctl[SLNX_OFF_F_WHO] == SLNX_FW_NONE);
    fa_end(300, 0x1234, 1);
    CHECK(fa_ctl[SLNX_OFF_F_LEN] == (300 & 0xFF) && fa_ctl[SLNX_OFF_F_LEN + 1] == (300 >> 8));
    CHECK(fa_ctl[SLNX_OFF_F_CRC] == 0x34 && fa_ctl[SLNX_OFF_F_CRC + 1] == 0x12);
    CHECK(fa_ctl[SLNX_OFF_F_CRC + 2] == 0 && fa_ctl[SLNX_OFF_F_CRC + 3] == 0);
    CHECK(fa_ctl[SLNX_OFF_F_KIND] == 1);
    CHECK(fa_ctl[SLNX_OFF_F_WHO] == SLNX_FW_NEXT);
    CHECK(fa_ctl[SLNX_OFF_F_SEQ] == 6);
}

static void test_ready_needs_pi_and_even(void)
{
    uint16_t len = 0;
    uint32_t crc = 0;
    uint8_t kind = 0;

    setup(8, SLNX_FW_NEXT);
    fields(1000, 0xDEADBEEFu, 2);
    CHECK(fa_ready(&len, &crc, &kind) == 0);
    setup(7, SLNX_FW_PI);
    fields(1000, 0xDEADBEEFu, 2);
    CHECK(fa_ready(&len, &crc, &kind) == 0);
    setup(0, SLNX_FW_PI);
    CHECK(fa_ready(&len, &crc, &kind) == 0);
    setup(8, SLNX_FW_PI);
    fields(1000, 0xDEADBEEFu, 2);
    CHECK(fa_ready(&len, &crc, &kind) == 1);
    CHECK(len == 1000 && crc == 0xDEADBEEFu && kind == 2);
}

static void bump(void) { fa_ctl[SLNX_OFF_F_SEQ] += 2; }

static void test_ready_seq_moved(void)
{
    uint16_t len = 0;
    uint32_t crc = 0;
    uint8_t kind = 0;

    setup(8, SLNX_FW_PI);
    fields(1000, 0xDEADBEEFu, 2);
    fa_test_mid = bump;
    CHECK(fa_ready(&len, &crc, &kind) == 0);
}

static void test_ptr_crosses_pages(void)
{
    uint8_t *a = fa_ptr(8191), *b = fa_ptr(8192), *c = fa_ptr(24575);
    CHECK(a == &fa_pages[0][8191]);
    CHECK(b == &fa_pages[1][0]);
    CHECK(c == &fa_pages[2][8191]);
}

int main(void)
{
    RUN(test_begin_end_sequence);
    RUN(test_ready_needs_pi_and_even);
    RUN(test_ready_seq_moved);
    RUN(test_ptr_crosses_pages);
    T_DONE();
}
