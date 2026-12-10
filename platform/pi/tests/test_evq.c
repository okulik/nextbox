/* SPDX-License-Identifier: MIT */
/* The mailbox thread -> audio thread event queue (single producer, single consumer), the event -> core
 * mapping and the key_to_dac stamp. */
#include <pthread.h>
#include <string.h>
#include "t.h"
#include "../../proto/slnx.h"
#include "../src/evq.h"

static void fifo_order_and_full(void)
{
    static evq_t q; memset(&q, 0, sizeof q);
    evq_item_t it;
    CHECK(!evq_pop(&q, &it));
    for (int i = 0; i < (int)EVQ_SIZE - 1; i++) {
        it.ev.data1 = (uint8_t)i; it.t_read_us = (uint64_t)i;
        CHECK(evq_push(&q, &it));
    }
    CHECK(!evq_push(&q, &it));                    /* full: one slot stays empty */
    for (int i = 0; i < (int)EVQ_SIZE - 1; i++) {
        CHECK(evq_pop(&q, &it));
        CHECK(it.ev.data1 == (uint8_t)i && it.t_read_us == (uint64_t)i);
    }
    CHECK(!evq_pop(&q, &it));
}

#define N_THREADED 200000
static evq_t tq;
static void *producer(void *arg)
{
    (void)arg;
    for (uint32_t i = 0; i < N_THREADED; ) {
        evq_item_t it; memset(&it, 0, sizeof it);
        it.t_read_us = i;
        if (evq_push(&tq, &it)) i++;
    }
    return NULL;
}
static void threads_keep_order(void)
{
    memset(&tq, 0, sizeof tq);
    pthread_t t;
    CHECK(pthread_create(&t, NULL, producer, NULL) == 0);
    uint32_t want = 0; int bad = 0;
    while (want < N_THREADED) {
        evq_item_t it;
        if (evq_pop(&tq, &it)) { if (it.t_read_us != want) bad++; want++; }
    }
    pthread_join(t, NULL);
    CHECK(bad == 0);
}

typedef struct { int n; uint32_t k[4], note[4], on[4]; } notes_t;
static void rec_note(void *ctx, uint32_t k, uint32_t note, uint32_t on)
{
    notes_t *r = ctx;
    if (r->n < 4) { r->k[r->n] = k; r->note[r->n] = note; r->on[r->n] = on; }
    r->n++;
}

static void events_map_to_notes(void)
{
    notes_t r; memset(&r, 0, sizeof r);
    mb_event_t on = { SLNX_EV_ON | 2, 60, 100, 0, 0 }, off = { SLNX_EV_OFF | 2, 60, 0, 0, 0 };
    mb_event_t on_v0 = { SLNX_EV_ON | 3, 36, 0, 0, 0 };          /* MIDI: note on, velocity 0 = note off */
    mb_event_t other = { 0xB0, 1, 2, 0, 0 };                      /* not a note: ignored */
    mb_event_t key = { SLNX_EV_ON | 1, 0x85, 100, 0, 0 };         /* data1 bit 7: a key number, not a pitch */
    CHECK(evq_apply(&on, rec_note, &r) == 1);
    CHECK(evq_apply(&off, rec_note, &r) == 1);
    CHECK(evq_apply(&on_v0, rec_note, &r) == 1);
    CHECK(evq_apply(&other, rec_note, &r) == 0);
    CHECK(evq_apply(&key, rec_note, &r) == 0);
    CHECK(r.n == 3);
    CHECK(r.k[0] == 2 && r.note[0] == 60 && r.on[0] == 1);
    CHECK(r.k[1] == 2 && r.note[1] == 60 && r.on[1] == 0);
    CHECK(r.k[2] == 3 && r.note[2] == 36 && r.on[2] == 0);
}

static void key_to_dac_stamp(void)
{
    /* read at t=1000 us; the period started at t=1500 us with 256 frames queued; the block is the 3rd (64
     * frames into the period): DAC time = 1500 + (256 + 64) / 44100 s = 1500 + 7256 us */
    CHECK(evq_key_to_dac_us(1000, 1500, 256, 64, 44100) == 500 + 7256);
    CHECK(evq_key_to_dac_us(1000, 900, 0, 0, 44100) == 0);         /* never negative */
    CHECK(evq_key_to_dac_us(1000, 1500, -1, 0, 44100) == 0);       /* no delay known: 0 (not stamped) */
}

int main(void)
{
    RUN(fifo_order_and_full);
    RUN(threads_keep_order);
    RUN(events_map_to_notes);
    RUN(key_to_dac_stamp);
    T_DONE();
}
