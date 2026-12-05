/* SPDX-License-Identifier: MIT */
/* Mailbox thread -> audio thread: a lock-free single-producer, single-consumer queue of command entries (sum
 * checked), each tagged with the attach number it was read in. The same shape as evq.h: the producer only writes
 * head, the consumer only writes tail, release/acquire on those publishes the item; one slot stays empty (full =
 * 63 items). */
#ifndef CMDQ_H
#define CMDQ_H
#include <stdatomic.h>
#include <stdint.h>
#include "mailbox.h"

#define CMDQ_SIZE 64u   /* power of two */

typedef struct { mb_cmd_t c; uint32_t gen; } cmdq_item_t;   /* gen: attach number */
typedef struct {
    _Atomic uint32_t head, tail;
    cmdq_item_t item[CMDQ_SIZE];
} cmdq_t;

static inline int cmdq_full(cmdq_t *q)                              /* producer: 1 if a push would fail */
{
    uint32_t h = atomic_load_explicit(&q->head, memory_order_relaxed);
    uint32_t t = atomic_load_explicit(&q->tail, memory_order_acquire);
    return h - t >= CMDQ_SIZE - 1;
}

static inline int cmdq_push(cmdq_t *q, const cmdq_item_t *it)       /* producer: 1 queued, 0 full */
{
    uint32_t h = atomic_load_explicit(&q->head, memory_order_relaxed);
    uint32_t t = atomic_load_explicit(&q->tail, memory_order_acquire);
    if (h - t >= CMDQ_SIZE - 1) return 0;
    q->item[h & (CMDQ_SIZE - 1)] = *it;
    atomic_store_explicit(&q->head, h + 1, memory_order_release);
    return 1;
}

static inline int cmdq_pop(cmdq_t *q, cmdq_item_t *it)              /* consumer: 1 got one, 0 empty */
{
    uint32_t t = atomic_load_explicit(&q->tail, memory_order_relaxed);
    uint32_t h = atomic_load_explicit(&q->head, memory_order_acquire);
    if (h == t) return 0;
    *it = q->item[t & (CMDQ_SIZE - 1)];
    atomic_store_explicit(&q->tail, t + 1, memory_order_release);
    return 1;
}

#endif
