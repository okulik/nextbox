/* SPDX-License-Identifier: MIT */
/* NBNX command ring, Z80 side: see cmdring.h. Every store goes through CR_WR so the host test can log the
 * publish order (entry first, head last). CR_BETWEEN runs between the reads in cr_done (test hook only).
 * No apostrophes in this file (z88dk pragma pre-pass). */
#include "cmdring.h"
#include "../../proto/nbnx.h"

#ifndef CR_WR
#define CR_WR(p, v) (*(volatile uint8_t *)(p) = (uint8_t)(v))
#endif
#ifndef CR_BETWEEN
#define CR_BETWEEN()
#endif

static uint8_t *cr_page;
static uint8_t cr_seq;

void cr_init(uint8_t *page)
{
    cr_page = page;
    cr_seq = 0;
    CR_WR(page + NBNX_OFF_CMD_HEAD, 0);
}

uint8_t cr_free(void)
{
    volatile uint8_t *pg = cr_page;
    uint8_t head = pg[NBNX_OFF_CMD_HEAD];
    uint8_t tail = pg[NBNX_OFF_CMD_TAIL];

    return (uint8_t)((tail - head - 1) & (NBNX_CMD_N - 1));
}

uint8_t cr_send(uint8_t op, const uint8_t *a5)
{
    volatile uint8_t *pg = cr_page;
    uint8_t head = pg[NBNX_OFF_CMD_HEAD];
    uint8_t seq, sum, i;
    uint8_t *e;

    if (((head + 1) & (NBNX_CMD_N - 1)) == pg[NBNX_OFF_CMD_TAIL])
        return 0;
    seq = (uint8_t)(cr_seq + 1);
    if (seq == 0)
        seq = 1;
    cr_seq = seq;
    e = cr_page + NBNX_OFF_CMDRING + NBNX_CMD_LEN * (unsigned)head;
    sum = (uint8_t)(NBNX_CMD_SUM_SEED + seq + op);
    CR_WR(e + 0, seq);
    CR_WR(e + 1, op);
    for (i = 0; i < 5; i++) {
        CR_WR(e + 2 + i, a5[i]);
        sum = (uint8_t)(sum + a5[i]);
    }
    CR_WR(e + 7, sum);
    CR_WR(cr_page + NBNX_OFF_CMD_HEAD, (head + 1) & (NBNX_CMD_N - 1));    /* last: publishes the entry */
    return seq;
}

uint8_t cr_done(uint8_t seq, uint8_t *status)
{
    volatile uint8_t *pg = cr_page;
    uint8_t r1, st, r2;

    r1 = pg[NBNX_OFF_REPLY_SEQ];
    CR_BETWEEN();
    st = pg[NBNX_OFF_REPLY_ST];
    r2 = pg[NBNX_OFF_REPLY_SEQ];
    if (r1 != r2)
        return 0;
    if ((int8_t)(uint8_t)(r1 - seq) < 0)
        return 0;
    *status = st;
    return 1;
}
