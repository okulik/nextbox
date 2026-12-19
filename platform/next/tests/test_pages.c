/* SPDX-License-Identifier: MIT */
/* Host test of next/common/pages.c, the page rules shared by the mailbox and the dev launcher. */
#include <stdint.h>
#include <string.h>
#include "../../pi/tests/t.h"
#include "../common/pages.c"

static void test_fixed_reserved(void)
{
    static const uint8_t bad[] = {10, 11, 14, 32, 40, 41, 42, 43, 224, 255};
    static const uint8_t good[] = {12, 13, 33, 39, 44, 223};
    unsigned i;
    for (i = 0; i < sizeof bad; i++)
        CHECK(pg_ok(bad[i], 0xFF, NULL) == 0);
    for (i = 0; i < sizeof good; i++)
        CHECK(pg_ok(good[i], 0xFF, NULL) == 1);
}

static void test_dev_page(void)
{
    CHECK(pg_ok(50, 50, NULL) == 0);
    CHECK(pg_ok(50, 0xFF, NULL) == 1);
}

static void test_nex_banks(void)
{
    uint8_t banks[112];
    memset(banks, 0, sizeof banks);
    banks[5] = banks[2] = banks[0] = 1;
    banks[40] = 1;
    CHECK(pg_ok(80, 0xFF, banks) == 0);
    CHECK(pg_ok(81, 0xFF, banks) == 0);
    CHECK(pg_ok(82, 0xFF, banks) == 1);
    CHECK(pg_ok(79, 0xFF, banks) == 1);
    CHECK(pg_ok(10, 0xFF, banks) == 0);
    CHECK(pg_ok(11, 0xFF, banks) == 0);
    CHECK(pg_ok(4, 0xFF, banks) == 0);
    CHECK(pg_ok(5, 0xFF, banks) == 0);
    CHECK(pg_ok(0, 0xFF, banks) == 0);
    CHECK(pg_ok(1, 0xFF, banks) == 0);
    CHECK(pg_ok(2, 0xFF, banks) == 1);
    banks[111] = 1;
    CHECK(pg_ok(222, 0xFF, banks) == 0);
    CHECK(pg_ok(223, 0xFF, banks) == 0);
}

static void test_null_banks(void)
{
    CHECK(pg_ok(80, 0xFF, NULL) == 1);
    CHECK(pg_ok(0, 0xFF, NULL) == 1);
}

static void test_emu_next(void)
{
    uint8_t banks[PG_NEX_BANKS] = {0};
    banks[60] = 1;                                   /* 16K bank 60 = pages 120, 121 */
    CHECK(pg_emu_next(PG_EMU_FIRST, 0xFF, NULL) == 120);
    CHECK(pg_emu_next(PG_EMU_FIRST, 0xFF, banks) == 122);
    CHECK(pg_emu_next(122, 122, banks) == 123);       /* the dev page is refused */
    CHECK(pg_emu_next(223, 0xFF, NULL) == 223);
    CHECK(pg_emu_next(224, 0xFF, NULL) == 0xFF);
    CHECK(pg_emu_next(30, 0xFF, NULL) == 30);
    CHECK(pg_emu_next(32, 0xFF, NULL) == 33);         /* pg_ok refuses 32 */
}

int main(void)
{
    RUN(test_fixed_reserved);
    RUN(test_dev_page);
    RUN(test_nex_banks);
    RUN(test_null_banks);
    RUN(test_emu_next);
    T_DONE();
}
