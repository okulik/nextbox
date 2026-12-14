/* SPDX-License-Identifier: MIT */
/* The mailbox thread -> audio thread command queue (cmdq.h) and the audio thread -> mailbox thread state
 * seqlock (stlock.h). */
#include <pthread.h>
#include <stdatomic.h>
#include <string.h>
#include "t.h"
#include "../../proto/nbnx.h"
#include "../src/cmdq.h"
#include "../src/stlock.h"

static void order_full_and_gen(void)
{
    static cmdq_t q; memset(&q, 0, sizeof q);
    cmdq_item_t it;
    CHECK(!cmdq_pop(&q, &it));
    CHECK(!cmdq_full(&q));
    for (int i = 0; i < (int)CMDQ_SIZE - 1; i++) {
        memset(&it, 0, sizeof it);
        it.c.b[0] = (uint8_t)i; it.c.b[7] = (uint8_t)~i; it.gen = 1000u + (uint32_t)i;
        CHECK(cmdq_push(&q, &it));
    }
    CHECK(cmdq_full(&q));                         /* 63 queued: the 64th slot stays empty */
    CHECK(!cmdq_push(&q, &it));
    for (int i = 0; i < (int)CMDQ_SIZE - 1; i++) {
        CHECK(cmdq_pop(&q, &it));
        CHECK(it.c.b[0] == (uint8_t)i && it.c.b[7] == (uint8_t)~i && it.gen == 1000u + (uint32_t)i);
    }
    CHECK(!cmdq_pop(&q, &it));
    CHECK(!cmdq_full(&q));
}

static void stlock_basic(void)
{
    static stlock_t s; memset(&s, 0, sizeof s);
    uint8_t b[STLOCK_MAX], ver = 0;
    uint16_t len = 0;
    uint32_t seq = 0;
    CHECK(STLOCK_MAX == NBNX_STATE_MAX);
    CHECK(!stl_read(&s, b, &len, &ver, &seq));    /* nothing written yet */
    const uint8_t a[4] = { 1, 2, 3, 4 };
    stl_write(&s, a, 4, 7);
    CHECK(stl_read(&s, b, &len, &ver, &seq));
    CHECK(len == 4 && ver == 7 && !memcmp(b, a, 4) && seq != 0 && !(seq & 1));
    CHECK(!stl_read(&s, b, &len, &ver, &seq));    /* nothing newer */
    stl_write(&s, a, 4, 7);                       /* the same again: nothing newer either */
    CHECK(!stl_read(&s, b, &len, &ver, &seq));
    const uint8_t c[2] = { 9, 8 };
    stl_write(&s, c, 2, 7);
    CHECK(stl_read(&s, b, &len, &ver, &seq));
    CHECK(len == 2 && ver == 7 && b[0] == 9 && b[1] == 8);
    static uint8_t big[STLOCK_MAX + 10];
    memset(big, 0x33, sizeof big);
    stl_write(&s, big, (uint16_t)sizeof big, 1);  /* clamped */
    CHECK(stl_read(&s, b, &len, &ver, &seq));
    CHECK(len == STLOCK_MAX && b[STLOCK_MAX - 1] == 0x33);
}

/* A writer fills every byte of the block with one value per write; the reader must never see a mix. */
#define N_WRITES 20000
static stlock_t ts;
static atomic_int writer_done;
static void *writer(void *arg)
{
    (void)arg;
    static uint8_t b[256];
    for (int i = 1; i <= N_WRITES; i++) {
        memset(b, (uint8_t)i, sizeof b);
        stl_write(&ts, b, sizeof b, (uint8_t)i);
    }
    atomic_store(&writer_done, 1);
    return NULL;
}
static void stlock_threads_consistent(void)
{
    memset(&ts, 0, sizeof ts);
    atomic_store(&writer_done, 0);
    pthread_t t;
    CHECK(pthread_create(&t, NULL, writer, NULL) == 0);
    uint8_t b[STLOCK_MAX], ver = 0;
    uint16_t len;
    uint32_t seq = 0;
    int reads = 0, torn = 0;
    for (;;) {
        int done = atomic_load(&writer_done);     /* read before the copy: a copy taken after it is the last */
        if (!stl_read(&ts, b, &len, &ver, &seq)) { if (done) break; continue; }
        reads++;
        if (len != 256 || b[0] != ver) { torn++; continue; }
        for (int i = 1; i < 256; i++) if (b[i] != ver) { torn++; break; }
    }
    pthread_join(t, NULL);
    CHECK(torn == 0);
    CHECK(reads > 0);
    CHECK(ver == (uint8_t)N_WRITES);              /* the last read saw the last write */
}

int main(void)
{
    RUN(order_full_and_gen);
    RUN(stlock_basic);
    RUN(stlock_threads_consistent);
    T_DONE();
}
