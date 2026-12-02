/* SPDX-License-Identifier: GPL-3.0-only */
/* The C debug client must send the same frames as tools/nxdev/pidbg.py (Task 6). The expected bytes are
 * copied from tools/nxdev/tests/test_pidbg.py (test_frames_exact) and pidbg.py's chunking (SRAM_CHUNK). */
#include <string.h>
#include "t.h"
#include "../src/pidbg.h"

#define MAXF 8
typedef struct {
    int n;                      /* frames recorded */
    size_t len[MAXF];
    uint8_t tx[MAXF][4096];
    uint8_t reply[4096];        /* every transfer answers with these bytes (as many as asked) */
    int fail;                   /* return this from xfer when non-zero */
} rec_t;

static int rec_xfer(void *ctx, const uint8_t *tx, uint8_t *rx, size_t n)
{
    rec_t *r = ctx;
    if (r->fail) return r->fail;
    if (r->n < MAXF) { memcpy(r->tx[r->n], tx, n); r->len[r->n] = n; }
    r->n++;
    memcpy(rx, r->reply, n);
    return 0;
}

static int frame_is(const rec_t *r, int i, const uint8_t *want, size_t n)
{
    return i < r->n && r->len[i] == n && memcmp(r->tx[i], want, n) == 0;
}

static void frames_match_python(void)
{
    static rec_t r; memset(&r, 0, sizeof r);
    pidbg_t d = { rec_xfer, &r };
    uint8_t st, hk, v, buf[2];

    CHECK(pidbg_status(&d, &st, &hk) == 0);
    static const uint8_t f_status[] = { 0xA2, 0x00, 0x00, 0x00 };
    CHECK(frame_is(&r, 0, f_status, sizeof f_status));

    CHECK(pidbg_nr_read(&d, 0xA0, &v) == 0);
    static const uint8_t f_nr[] = { 0xAB, 0xA0, 0x00, 0x00 };
    CHECK(frame_is(&r, 1, f_nr, sizeof f_nr));

    CHECK(pidbg_sram_read(&d, 0x123456, buf, 2) == 0);
    static const uint8_t f_rd[] = { 0xA7, 0x12, 0x34, 0x56, 0x00, 0x02, 0x00, 0x00, 0x00 };
    CHECK(frame_is(&r, 2, f_rd, sizeof f_rd));

    static const uint8_t data[] = { 0xAA, 0xBB };
    CHECK(pidbg_sram_write(&d, 0x000010, data, 2) == 0);
    static const uint8_t f_wr[] = { 0xA8, 0x00, 0x00, 0x10, 0x00, 0x02, 0xAA, 0xBB };
    CHECK(frame_is(&r, 3, f_wr, sizeof f_wr));
    CHECK(r.n == 4);
}

static void decodes_replies(void)
{
    static rec_t r; memset(&r, 0, sizeof r);
    pidbg_t d = { rec_xfer, &r };
    for (int i = 0; i < 16; i++) r.reply[i] = (uint8_t)(0x90 + i);
    uint8_t st = 0, hk = 0, v = 0, buf[3];
    CHECK(pidbg_status(&d, &st, &hk) == 0);
    CHECK(st == 0x92 && hk == 0x93);                     /* rx[2], rx[3] */
    CHECK(pidbg_nr_read(&d, 0x7F, &v) == 0);
    CHECK(v == 0x93);                                    /* rx[3] */
    CHECK(pidbg_sram_read(&d, 0x100, buf, 3) == 0);
    CHECK(buf[0] == 0x97 && buf[1] == 0x98 && buf[2] == 0x99);   /* after the 6 header bytes and 1 junk */
}

static void sram_chunks_like_python(void)
{
    static rec_t r; memset(&r, 0, sizeof r);
    pidbg_t d = { rec_xfer, &r };
    static uint8_t buf[5000];
    CHECK(pidbg_sram_read(&d, 0x040000, buf, 5000) == 0);
    CHECK(r.n == 2);
    CHECK(r.len[0] == 7 + PIDBG_SRAM_CHUNK && r.len[1] == 7 + (5000 - PIDBG_SRAM_CHUNK));
    CHECK(PIDBG_SRAM_CHUNK == 4089);                     /* pidbg.py: MAX_XFER - 7 */
    uint32_t a1 = 0x040000 + PIDBG_SRAM_CHUNK;
    CHECK(r.tx[1][1] == (a1 >> 16) && r.tx[1][2] == (uint8_t)(a1 >> 8) && r.tx[1][3] == (uint8_t)a1);

    memset(&r, 0, sizeof r);
    static uint8_t big[5000];
    for (int i = 0; i < 5000; i++) big[i] = (uint8_t)i;
    CHECK(pidbg_sram_write(&d, 0x040000, big, 5000) == 0);
    CHECK(r.n == 2);
    CHECK(r.len[0] == 6 + PIDBG_SRAM_CHUNK && r.len[1] == 6 + (5000 - PIDBG_SRAM_CHUNK));
    CHECK(r.tx[1][6] == (uint8_t)PIDBG_SRAM_CHUNK);      /* the second chunk starts where the first ended */
}

static void refuses_out_of_range(void)
{
    static rec_t r; memset(&r, 0, sizeof r);
    pidbg_t d = { rec_xfer, &r };
    uint8_t buf[4];
    CHECK(pidbg_sram_read(&d, 0x1FFFFE, buf, 4) < 0);
    CHECK(pidbg_sram_write(&d, 0x200000, buf, 1) < 0);
    CHECK(r.n == 0);                                     /* nothing sent */
}

static void xfer_error_propagates(void)
{
    static rec_t r; memset(&r, 0, sizeof r);
    r.fail = -5;
    pidbg_t d = { rec_xfer, &r };
    uint8_t st, hk, buf[2];
    CHECK(pidbg_status(&d, &st, &hk) == -5);
    CHECK(pidbg_sram_read(&d, 0x40000, buf, 2) == -5);
}

int main(void)
{
    RUN(frames_match_python);
    RUN(decodes_replies);
    RUN(sram_chunks_like_python);
    RUN(refuses_out_of_range);
    RUN(xfer_error_propagates);
    T_DONE();
}
