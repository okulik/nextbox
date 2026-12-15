/* SPDX-License-Identifier: GPL-3.0-only */
/* A song the build converts (tools/song2nxb.py, SONG_NXB): SLOOP's own core takes the file, and makes the same bytes
 * back. The sections it holds are the file's, byte for byte. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "../src/sloop_core.h"
#include "../src/sloop_files.h"

#ifndef SONG_NXB
#define SONG_NXB "build/songs/house-one.nxb"
#endif

static uint8_t buf[NXB_MAX + 1], out[NXB_MAX];

static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static void test_house_one(void)
{
    FILE *f = fopen(SONG_NXB, "rb");
    CHECK(f != NULL);
    if (!f) return;
    size_t n = fread(buf, 1, sizeof buf, f);
    fclose(f);
    CHECK(n > 0 && n <= NXB_MAX);
    if (n == 0 || n > NXB_MAX) return;
    core_init();
    CHECK(nxb_take(buf, (uint16_t)n) == NXB_OK);
    CHECK(nxb_make(out, NXB_MAX) == n);
    CHECK(memcmp(out, buf, n) == 0);
    uint8_t mask = buf[8 + 1];                          /* NXB1: fmt, mask */
    uint32_t off = 8 + rd32(buf + 4);                   /* past NXB1 */
    int found = 0;
    for (; off + 8 <= n; off += 8 + rd32(buf + off + 4)) {
        if (!memcmp(buf + off, "SEC", 3) && buf[off + 3] >= 'A' && buf[off + 3] <= 'D') {
            uint32_t s = (uint32_t)(buf[off + 3] - 'A');
            CHECK((mask >> s) & 1);
            CHECK(rd32(buf + off + 4) == NXB_PROJ_LEN);
            CHECK(memcmp(core_section_bytes(s), buf + off + 8, NXB_PROJ_LEN) == 0);
            found |= 1 << s;
        }
    }
    CHECK(found == (mask & 15));
}

int main(void)
{
    RUN(test_house_one);
    if (!t_fail) printf("songs: house-one.nxb ok\n");
    T_DONE();
}
