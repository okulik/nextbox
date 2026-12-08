/* SPDX-License-Identifier: GPL-3.0-only */
/* hold: the DELETE hold and its ring timing (spec 10.10, SLOOP holds_input: REC held). At the press (HOLD_TAP)
 * the ring appears, empty, filling over the whole hold (owner O1: it showed only at 0.7 s); let go before 0.7 s,
 * the press was a tap (HOLD_TAP_UP: the STEPS tap acts there); held 0.7 s, the press is no longer a tap
 * (HOLD_HELD); full at 1.86 s, so it is seen full before the clear (owner O1: a bar replaced one cell short read
 * as late); let go before 2.0 s and it goes, nothing cleared; at 2.0 s, the track is cleared, once, however long
 * DELETE stays down. What the app sends for each event is applink.h al_delete, what it shows hold_line. Portable
 * C: built by z88dk for the app and by cc for the host test (tests/test_hold.c). Resident (the shared page has no
 * room; only applink and main call it). No apostrophes in this file (z88dk pragma pre-pass). */
#ifndef SLOOP_HOLD_H
#define SLOOP_HOLD_H
#include <stdint.h>

#define HOLD_NONE    0
#define HOLD_HELD    2            /* held HOLD_HELD_MS: no longer a tap (2 and 3: the stages of hold_t) */
#define HOLD_DONE    3            /* held HOLD_DONE_MS: clear, once */
#define HOLD_CANCEL  4            /* let go between HOLD_HELD and HOLD_DONE */
#define HOLD_TAP_UP  5            /* let go before HOLD_HELD: the press was a tap */
#define HOLD_FILL(n) (0x10 + (n)) /* the ring fill moved to n (1..13; 13 is full, before HOLD_DONE) */
#define HOLD_IS_FILL(e) (((e) & 0xF0) == HOLD_FILL(0))
#define HOLD_TAP     0x20         /* the press, at once: the ring appears; its fill (e & 15) 0 */
#define HOLD_STEPS   13           /* the ring fill in steps, from the press, all before HOLD_DONE_MS */

#define HOLD_HELD_MS 700
#define HOLD_DONE_MS 2000
#define HOLD_STEP_MS (HOLD_DONE_MS / (HOLD_STEPS + 1) + 1)  /* 143: step 13, full, at 1859 ms, seven frames
                                                           * before DONE; a 14th (2002 ms) never comes */

typedef struct {
    uint8_t  stage;               /* 0 up, 1 down, 2 held, 3 done (until let go) */
    uint8_t  fill;                /* the ring fill given last */
    uint16_t t0;                  /* now at the press */
} hold_t;

/* One call per change of the key and at least once a frame: down 1 while the key is held, now the 1 ms tick
 * (kbd_ticks; it may wrap). Returns one event (HOLD_*); when a call steps over two (a late frame), the next call
 * gives the second. */
uint8_t hold_tick(hold_t *h, uint8_t down, uint16_t now);

/* The ring as a line of text (the key-help line, or the status bar of the cards), SLOOP words: CLEAR, TRACK n,
 * KEEP HOLDING, and the fill as HOLD_STEPS cells, n of them filled (HOLD_CH_FULL, a solid square), the rest
 * HOLD_CH_TOGO. b: at least HOLD_TEXT_LEN + 1 bytes; track 0..3. Returns b. */
#define HOLD_TEXT_LEN 45
#define HOLD_CH_FULL  127         /* tile 95: U+25A0, the solid square of unscii, 6 x 6 (tools/gen_nextfont.py) */
#define HOLD_CH_TOGO  45          /* - */
char *hold_text(char *b, uint8_t track, uint8_t n);

/* What event e shows: HOLD_LINE_SHOW (the ring, written to b by hold_text for the track), HOLD_LINE_OFF (the line
 * goes: let go before full), or HOLD_LINE_KEEP (no change; at HOLD_DONE the message of the clear follows). */
#define HOLD_LINE_KEEP 0
#define HOLD_LINE_SHOW 1
#define HOLD_LINE_OFF  2
uint8_t hold_line(char *b, uint8_t e, uint8_t track);

#endif
