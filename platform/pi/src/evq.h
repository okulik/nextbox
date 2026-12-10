/* SPDX-License-Identifier: MIT */
/* Mailbox thread -> audio thread: a lock-free single-producer, single-consumer queue of events, each with
 * the time it was read from the Next (for key_to_dac). The producer only writes head, the consumer only
 * writes tail; release/acquire on those indexes publishes the item. One slot stays empty (full = 255 items).
 * Also: an event -> note mapping and the key_to_dac estimate, kept here so the tests can check them. */
#ifndef EVQ_H
#define EVQ_H
#include <stdatomic.h>
#include <stdint.h>
#include "../../proto/slnx.h"
#include "mailbox.h"

#define EVQ_SIZE 256u   /* power of two */

typedef struct { mb_event_t ev; uint64_t t_read_us; uint32_t gen; } evq_item_t;   /* gen: attach number */
typedef struct {
    _Atomic uint32_t head, tail;
    evq_item_t item[EVQ_SIZE];
} evq_t;

static inline int evq_push(evq_t *q, const evq_item_t *it)        /* producer: 1 queued, 0 full */
{
    uint32_t h = atomic_load_explicit(&q->head, memory_order_relaxed);
    uint32_t t = atomic_load_explicit(&q->tail, memory_order_acquire);
    if (h - t >= EVQ_SIZE - 1) return 0;
    q->item[h & (EVQ_SIZE - 1)] = *it;
    atomic_store_explicit(&q->head, h + 1, memory_order_release);
    return 1;
}

static inline int evq_pop(evq_t *q, evq_item_t *it)               /* consumer: 1 got one, 0 empty */
{
    uint32_t t = atomic_load_explicit(&q->tail, memory_order_relaxed);
    uint32_t h = atomic_load_explicit(&q->head, memory_order_acquire);
    if (h == t) return 0;
    *it = q->item[t & (EVQ_SIZE - 1)];
    atomic_store_explicit(&q->tail, t + 1, memory_order_release);
    return 1;
}

/* SLNX_EV_ON | k -> note(k, data1, 1), velocity 0 counting as off (MIDI); SLNX_EV_OFF | k -> note(k, data1, 0).
 * Returns 1 if it was a note event, 0 if ignored (SLNX_EV_CTL, or data1 with bit 7: a key number, not a pitch). */
typedef void (*evq_note_fn)(void *ctx, uint32_t k, uint32_t note, uint32_t on);
static inline int evq_apply(const mb_event_t *e, evq_note_fn note, void *ctx)
{
    uint8_t kind = e->status & 0xF0, k = e->status & 0x0F;
    if (k > 3 || (kind != SLNX_EV_ON && kind != SLNX_EV_OFF) || e->data1 > 0x7F) return 0;
    note(ctx, k, e->data1, kind == SLNX_EV_ON && e->data2 != 0);
    return 1;
}

/* Event read at t_read_us; the ALSA period being rendered started at t_period_us with delay_frames queued
 * (audio_delay_frames), and the event's block starts offset_frames into it, so the block reaches the DAC at
 * t_period_us + (delay_frames + offset_frames) / rate. Returns that minus t_read_us (0 if unknown/negative). */
static inline uint32_t evq_key_to_dac_us(uint64_t t_read_us, uint64_t t_period_us, long delay_frames,
                                         unsigned offset_frames, unsigned rate)
{
    if (delay_frames < 0 || !rate) return 0;
    uint64_t dac = t_period_us + ((uint64_t)delay_frames + offset_frames) * 1000000u / rate;
    if (dac <= t_read_us) return 0;
    uint64_t d = dac - t_read_us;
    return d > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)d;
}

#endif
