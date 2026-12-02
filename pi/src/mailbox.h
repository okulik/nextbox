/* SPDX-License-Identifier: GPL-3.0-only */
/* SLNX mailbox v1 (proto/slnx.h), the Pi side: find the Next app's page, attach, read the event ring,
 * detect when the app has gone. Not thread-safe: one polling thread calls everything. Time comes from the
 * caller (now_us, monotonic), so the tests can run a fake clock.
 *
 * Idle: every MB_IDLE_US, read NR 0x7F, refuse reserved pages, read the 8 header bytes, check magic and
 * version, and wait for APP_HB to move between two checks MB_LIVE_US apart: SRAM and NR 0x7F survive a soft
 * reset, so a header left by an app that is gone can still look valid (at start-up too). Attaching reads STATUS
 * (had_reset baseline), reads the ring head and sets tail = head: events from before the attach are dropped.
 * Attached (call every 1 ms): read head; read [tail, head); write tail; every MB_PI_HB_POLLS completed polls
 * bump PI_HB (one SPI transaction per poll instead of two, to save CPU); every MB_CHECK_US read the
 * header and STATUS. Detach on: magic or version gone ("magic"), STATUS had_reset going 0 -> 1 ("had_reset"),
 * APP_HB unchanged for MB_HB_TIMEOUT_US while the CPU is not paused by the debugger ("heartbeat": timed from the
 * check before the one that saw APP_HB move, so it comes 400-500 ms after the app's last bump), or link
 * errors keeping every check from completing for MB_HB_TIMEOUT_US, counted from the first of them, with the
 * latest op failing too ("link").
 * Busy (link op returns 1: another nextspi user holds the lock) skips the rest of the tick and never detaches,
 * however long it lasts: a push or a debugger may hold the lock for seconds, and once it is free the next check
 * compares APP_HB with the last value seen, so an app that died meanwhile is dropped at once. Events are
 * returned only once their tail write has gone through, so none is lost or repeated. A busy tick is not a
 * completed poll; a busy PI_HB write is retried on the next poll, and the count restarts only when it succeeds.
 * Link errors (<0) also skip the rest of the tick; they are counted (mb_link_errors) for the caller to log. */
#ifndef MAILBOX_H
#define MAILBOX_H
#include <stdint.h>
#include "link.h"

#define MB_IDLE_US        250000u
#define MB_CHECK_US       100000u
#define MB_HB_TIMEOUT_US  500000u
#define MB_PI_HB_POLLS    10u      /* PI_HB every 10th attached poll: every 10 ms at 1 ms polls */
#define MB_LIVE_US        60000u   /* idle: a valid header is read again after this to see APP_HB move */

typedef enum { MB_IDLE, MB_ATTACHED } mb_state_t;
typedef struct { uint8_t status, data1, data2, tick; } mb_event_t;
typedef struct mailbox mailbox_t;

mailbox_t *mb_open(link_t *l);          /* NULL on out of memory; starts idle */
void       mb_close(mailbox_t *m);

/* Number of events written to out (at most max), 0 when idle (also on the tick that attaches: check
 * mb_state), or -1 when it has just detached; the caller then silences the synth and releases the player
 * lock. */
int mb_tick(mailbox_t *m, uint64_t now_us, mb_event_t *out, int max);

mb_state_t  mb_state(const mailbox_t *m);
int         mb_page(const mailbox_t *m);           /* attached page, -1 when idle */
const char *mb_reason(const mailbox_t *m);         /* why it last detached ("" if never) */
uint32_t    mb_z80_dropped(const mailbox_t *m);    /* events the Z80 dropped (ring full) since the attach */
uint32_t    mb_link_errors(const mailbox_t *m, int *first, int *last);   /* count; first/last error codes */
void        mb_detach(mailbox_t *m, const char *reason);   /* the caller refuses the attach (player lock busy) */
int         mb_page_ok(int page);                  /* 1 if page may hold a mailbox */

#endif
