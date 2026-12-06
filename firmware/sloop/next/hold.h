/* SPDX-License-Identifier: GPL-3.0-only */
/* hold: the DELETE hold and its ring timing (spec 10.10, SLOOP holds_input: REC held). Tapped, DELETE acts at once;
 * held 0.7 s, the ring appears and fills over 1.3 s; let go before it is full and nothing more happens; full, at
 * 2.0 s, the track is cleared, once, however long DELETE stays down. What the app sends for each event is
 * applink.h al_delete. Portable C: built by z88dk for the app and by cc for the host test (tests/test_hold.c).
 * Resident (the shared page has no room; only applink and main call it). No apostrophes in this file (z88dk pragma
 * pre-pass). */
#ifndef SLOOP_HOLD_H
#define SLOOP_HOLD_H
#include <stdint.h>

#define HOLD_NONE    0
#define HOLD_TAP     1            /* the press, at once */
#define HOLD_RING    2            /* held HOLD_RING_MS: the ring appears (its fill 0) */
#define HOLD_DONE    3            /* held HOLD_DONE_MS: the ring is full, once */
#define HOLD_CANCEL  4            /* let go after HOLD_RING, before HOLD_DONE */
#define HOLD_FILL(n) (0x10 + (n)) /* the ring fill moved to n (1..12; 13, full, is HOLD_DONE) */
#define HOLD_IS_FILL(e) ((e) >= HOLD_FILL(0))
#define HOLD_STEPS   13           /* the ring fill in steps, one per HOLD_STEP_MS */

#define HOLD_RING_MS 700
#define HOLD_DONE_MS 2000
#define HOLD_STEP_MS ((HOLD_DONE_MS - HOLD_RING_MS) / HOLD_STEPS)

typedef struct {
    uint8_t  stage;               /* 0 up, 1 down, 2 the ring shows, 3 done (until let go) */
    uint8_t  fill;                /* the ring fill given last */
    uint16_t t0;                  /* now at the press */
} hold_t;

/* One call per change of the key and at least once a frame: down 1 while the key is held, now the 1 ms tick
 * (kbd_ticks; it may wrap). Returns one event (HOLD_*); when a call steps over two (a late frame), the next call
 * gives the second. */
uint8_t hold_tick(hold_t *h, uint8_t down, uint16_t now);

/* The ring as a line of text (the key-help line, or the status bar of the cards), SLOOP words: CLEAR, TRACK n,
 * KEEP HOLDING, and the fill as HOLD_STEPS cells, n of them filled. b: at least HOLD_TEXT_LEN + 1 bytes; track
 * 0..3. Returns b. */
#define HOLD_TEXT_LEN 45
char *hold_text(char *b, uint8_t track, uint8_t n);

#endif
