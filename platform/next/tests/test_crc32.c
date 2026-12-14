/* SPDX-License-Identifier: MIT */
/* Host test of proto/crc32.c, the CRC-32 of the file images (proto/nbnx.h). */
#include <stdint.h>
#include <string.h>
#include "../../pi/tests/t.h"
#include "../../proto/crc32.c"

static void test_crc32_check_value(void)
{
    const char *s = "123456789";
    CHECK(crc32_final(crc32_update(CRC32_INIT, (const uint8_t *)s, 9)) == 0xCBF43926u);
}

static void test_crc32_in_pieces(void)
{
    const uint8_t *s = (const uint8_t *)"123456789";
    uint32_t c = CRC32_INIT;
    c = crc32_update(c, s, 1);
    c = crc32_update(c, s + 1, 3);
    c = crc32_update(c, s + 4, 5);
    CHECK(crc32_final(c) == 0xCBF43926u);
}

int main(void)
{
    RUN(test_crc32_check_value);
    RUN(test_crc32_in_pieces);
    T_DONE();
}
