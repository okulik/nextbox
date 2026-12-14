/* SPDX-License-Identifier: MIT */
/* Audio thread -> mailbox thread: the engine's latest state block behind a seqlock. One writer (the audio
 * thread), one reader (the mailbox thread); neither waits for the other. seq is odd while a write is under way and
 * goes up by 2 per write; the reader copies, then checks seq has not moved, and otherwise tries again next time.
 * A write that changes nothing (same length, version and bytes) is skipped, so the reader sees nothing newer.
 * The data bytes are plain memory ordered by the fences around them (the usual seqlock idiom). */
#ifndef STLOCK_H
#define STLOCK_H
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>
#include "../../proto/nbnx.h"

#define STLOCK_MAX NBNX_STATE_MAX

typedef struct {
    _Atomic uint32_t seq;      /* 0: nothing written yet */
    uint16_t len;
    uint8_t ver;
    uint8_t data[STLOCK_MAX];
} stlock_t;

/* Writer: publish len bytes of b (clamped to STLOCK_MAX) with layout version ver. */
static inline void stl_write(stlock_t *s, const uint8_t *b, uint16_t len, uint8_t ver)
{
    if (len > STLOCK_MAX) len = STLOCK_MAX;
    uint32_t q = atomic_load_explicit(&s->seq, memory_order_relaxed);
    if (q && s->len == len && s->ver == ver && !memcmp(s->data, b, len)) return;   /* only the writer writes them */
    atomic_store_explicit(&s->seq, q + 1, memory_order_relaxed);
    atomic_thread_fence(memory_order_release);
    s->len = len; s->ver = ver;
    memcpy(s->data, b, len);
    atomic_store_explicit(&s->seq, q + 2, memory_order_release);
}

/* Reader: 1 with a consistent copy in b, *len, *ver if a write newer than *seq is there (*seq then names it);
 * 0 if there is nothing newer or a write was under way (try again later). b holds STLOCK_MAX bytes. */
static inline int stl_read(stlock_t *s, uint8_t *b, uint16_t *len, uint8_t *ver, uint32_t *seq)
{
    uint32_t q1 = atomic_load_explicit(&s->seq, memory_order_acquire);
    if (!q1 || (q1 & 1) || q1 == *seq) return 0;
    uint16_t n = s->len;
    uint8_t v = s->ver;
    if (n > STLOCK_MAX) n = STLOCK_MAX;          /* a torn len: never copy past the buffer */
    memcpy(b, s->data, n);
    atomic_thread_fence(memory_order_acquire);
    if (atomic_load_explicit(&s->seq, memory_order_relaxed) != q1) return 0;
    *len = n; *ver = v; *seq = q1;
    return 1;
}

/* The same for a bulk slot image: up to NBNX_BULK_SLOT - NBNX_BULK_HDR bytes. A write that changes nothing is
 * skipped, so the reader hands the mailbox only images that differ from the last. */
#define SLOTLOCK_MAX (NBNX_BULK_SLOT - NBNX_BULK_HDR)
typedef struct {
    _Atomic uint32_t seq;
    uint16_t len;
    uint8_t ver;
    uint8_t data[SLOTLOCK_MAX];
} slotlock_t;

static inline void sll_write(slotlock_t *s, const uint8_t *b, uint16_t len, uint8_t ver)
{
    if (len > SLOTLOCK_MAX) len = SLOTLOCK_MAX;
    uint32_t q = atomic_load_explicit(&s->seq, memory_order_relaxed);
    if (q && s->len == len && s->ver == ver && !memcmp(s->data, b, len)) return;
    atomic_store_explicit(&s->seq, q + 1, memory_order_relaxed);
    atomic_thread_fence(memory_order_release);
    s->len = len; s->ver = ver;
    memcpy(s->data, b, len);
    atomic_store_explicit(&s->seq, q + 2, memory_order_release);
}

static inline int sll_read(slotlock_t *s, uint8_t *b, uint16_t *len, uint8_t *ver, uint32_t *seq)
{
    uint32_t q1 = atomic_load_explicit(&s->seq, memory_order_acquire);
    if (!q1 || (q1 & 1) || q1 == *seq) return 0;
    uint16_t n = s->len;
    uint8_t v = s->ver;
    if (n > SLOTLOCK_MAX) n = SLOTLOCK_MAX;
    memcpy(b, s->data, n);
    atomic_thread_fence(memory_order_acquire);
    if (atomic_load_explicit(&s->seq, memory_order_relaxed) != q1) return 0;
    *len = n; *ver = v; *seq = q1;
    return 1;
}

#endif
