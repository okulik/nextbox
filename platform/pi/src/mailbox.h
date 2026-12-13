/* SPDX-License-Identifier: MIT */
/* NBNX mailbox v5 (proto/nbnx.h), the Pi side: find the Next app's page, attach, read the event and command
 * rings, write the reply and the state block, detect when the app has gone. Not thread-safe: one polling thread
 * calls everything. Time comes from the caller (now_us, monotonic), so the tests can run a fake clock.
 *
 * Idle: every MB_IDLE_US, read NR 0x7F, refuse reserved pages, read the NBNX_HDR_LEN header bytes, check the
 * magic, the version (not NBNX_VERSION: refused, reason "version") and the firmware id (FWID all zero, or equal to the
 * fwid given to mb_open, NUL-padded; otherwise refused, reason "firmware", see mb_foreign). A refused page is
 * never written to. Then wait for APP_HB to move between two checks MB_LIVE_US apart: SRAM and NR 0x7F survive
 * a soft reset, so a header left by an app that is gone can still look valid (at start-up too). Attaching reads
 * STATUS (had_reset baseline), SESSION, BULK0, BULK1 and the ring indexes (one read), and STATE_SEQ, then sets
 * EV_TAIL = EV_HEAD. Events from before the attach are dropped. Commands: when SESSION is nonzero and equals the
 * SESSION of the last attach of this process (mb_same_session), CMD_TAIL is left as it is, so the commands queued
 * during the stall come out on the next ticks and nothing is answered NBNX_RS_DROPPED. Otherwise CMD_TAIL =
 * CMD_HEAD, and the dropped commands are answered with REPLY_ST = NBNX_RS_DROPPED and REPLY_SEQ = the newest
 * dropped seq (in the CMD_TAIL write). Either way the attach forgets what the state block holds, so the next state
 * write is a full one, marks every slot put so far for rewrite (its seq is read from the page again), and clears
 * the counters and the pending reply. The commands read but not yet popped are kept on a same-session attach
 * (the Pi already moved CMD_TAIL past them) and forgotten on a new session.
 * Attached (call every 1 ms): one read of [TICK..CMD_TAIL] (7 bytes); if a head differs from the last value seen,
 * read the heads again and skip the tick if they disagree (a byte caught mid-write); read [tail, head) of each
 * ring that has entries; validate (events: status 0x80-0x83 or 0x90-0x93, data bytes below 0x80; commands:
 * the sum) and count bad ones (mb_bad), answering a bad command NBNX_RS_BADSUM; one tail write per ring that
 * moved; the pending reply (REPLY_ST then REPLY_SEQ, one write); the state block when due; every
 * MB_PI_HB_POLLS completed polls bump PI_HB (one SPI transaction per poll instead of two, to save CPU); every
 * MB_CHECK_US read the header and STATUS.
 * State block: mb_put_state keeps a copy; it is written at most every MB_STATE_US, only when it differs from
 * what the page holds: STATE_SEQ odd with LEN and VER (one write, SEQ first), the changed data span, then
 * STATE_SEQ even. STATE_SEQ goes on from the value the page held at the attach.
 * Bulk slots: mb_put_slot keeps an image per slot. After the poll's own work, a tick does at most ONE bulk
 * transaction, for the lowest-numbered slot with work left: read the slot seq (first write after an attach),
 * write seq odd, write a data piece (at most NBNX_BULK_CHUNK bytes), write ver and len, write seq even (a
 * write of its own, so the even seq is the last byte to land). A put during a write restarts that slot at the
 * odd seq write, and seq stays odd. A slot whose bulk page is not usable (0xFF) is never written.
 * File area (FILE0-FILE2 read at the attach; a page that fails mb_page_ok is none): mb_file_put and mb_file_take
 * run one job at a time (a put first), in pieces of at most NBNX_FILE_CHUNK bytes that never cross a page. A tick
 * does at most one bulk-slot or file transaction, and the slots go first. Put: read F_SEQ (first time), write it odd,
 * the image, WHO PI + KIND + LEN + CRC (one write), then F_SEQ even in a write of its own (255 goes to 2, never 0).
 * Take: read F_SEQ..CRC, check them (WHO NEXT, F_SEQ even, LEN within NBNX_FILE_MAX, the pages in use not none),
 * read the image, read F_SEQ..CRC again and compare, check the CRC. A put or take asked of an idle mailbox, or
 * under way at a detach, is dropped (take: result -1, put: mb_file_put_done stays 0); mb_file_put also says so when it
 * drops a put (idle, or a page the image needs is none).
 * Each header check keeps FLAGS: while NBNX_FLAG_FBUSY is set the heartbeat timeout is MB_FBUSY_TIMEOUT_US. The check
 * that sees FBUSY go from set to clear restarts the heartbeat clock, so after a long file call the app has the normal
 * MB_HB_TIMEOUT_US from then to move APP_HB (it clears FBUSY before its next frame bumps APP_HB).
 * Detach on: magic or version gone ("magic"), STATUS had_reset going 0 -> 1 ("had_reset"),
 * APP_HB unchanged for MB_HB_TIMEOUT_US while the CPU is not paused by the debugger ("heartbeat": timed from the
 * check before the one that saw APP_HB move, so it comes 400-500 ms after the app's last bump), or link
 * errors keeping every check from completing for MB_HB_TIMEOUT_US, counted from the first of them, with the
 * latest op failing too ("link").
 * Busy (link op returns 1: another nextspi user holds the lock) skips the rest of the tick and never detaches,
 * however long it lasts: a push or a debugger may hold the lock for seconds, and once it is free the next check
 * compares APP_HB with the last value seen, so an app that died meanwhile is dropped at once. Events and
 * commands are handed out (and bad ones counted and answered) only once their tail write has gone through, so
 * none is lost or repeated; a reply or state write that finds the link busy is retried on the next tick. A busy
 * tick is not a completed poll; a busy PI_HB write is retried on the next poll, and the count restarts only
 * when it succeeds.
 * Link errors (<0) also skip the rest of the tick; they are counted (mb_link_errors) for the caller to log. */
#ifndef MAILBOX_H
#define MAILBOX_H
#include <stdint.h>
#include "link.h"
#include "../../proto/nbnx.h"

#define MB_IDLE_US        250000u
#define MB_CHECK_US       100000u
#define MB_HB_TIMEOUT_US  500000u
#define MB_FBUSY_TIMEOUT_US 3000000u   /* the heartbeat timeout while FLAGS has FBUSY (the Next is inside esxDOS) */
#define MB_PI_HB_POLLS    10u      /* PI_HB every 10th attached poll: every 10 ms at 1 ms polls */
#define MB_LIVE_US        60000u   /* idle: a valid header is read again after this to see APP_HB move */
#define MB_STATE_US       20000u   /* state block: at most one write per 20 ms */
#define MB_CMD_BUF        64u      /* commands read but not yet popped by mb_commands */

typedef enum { MB_IDLE, MB_ATTACHED } mb_state_t;
/* key_us: the Pi-clock time of the key, now_us - ((header tick low byte - tick) & 0xFF) ms. An event older than
 * 255 ms wraps: the caller treats now_us - key_us over 200000 as unknown. */
typedef struct { uint8_t status, data1, data2, tick; uint64_t key_us; } mb_event_t;
typedef struct { uint8_t b[NBNX_CMD_LEN]; } mb_cmd_t;   /* seq, op, a0..a4, sum */
typedef struct mailbox mailbox_t;

/* fwid: the firmware id this nextboxd serves (up to NBNX_FWID_LEN chars), or NULL: generic apps only.
 * NULL on out of memory; starts idle. */
mailbox_t *mb_open(link_t *l, const char *fwid);
void       mb_close(mailbox_t *m);

/* Number of events written to out (at most max), 0 when idle (also on the tick that attaches: check
 * mb_state), or -1 when it has just detached; the caller then silences the synth and releases the player
 * lock. */
int mb_tick(mailbox_t *m, uint64_t now_us, mb_event_t *out, int max);

mb_state_t  mb_state(const mailbox_t *m);
int         mb_page(const mailbox_t *m);           /* attached page, -1 when idle */
int         mb_dev(const mailbox_t *m);            /* the attached app's FLAGS has DEV (a dev build) */
const char *mb_reason(const mailbox_t *m);         /* why it last detached or refused a page ("" if never) */
uint32_t    mb_z80_dropped(const mailbox_t *m);    /* events the Z80 dropped (ring full) since the attach */
uint32_t    mb_link_errors(const mailbox_t *m, int *first, int *last);   /* count; first/last error codes */
void        mb_detach(mailbox_t *m, const char *reason);   /* the caller refuses the attach (player lock busy) */
int         mb_page_ok(int page);                  /* 1 if page may hold a mailbox */

/* Commands read (sum checked) by earlier ticks, in ring order: pops up to max into out, returns the number. */
int  mb_commands(mailbox_t *m, mb_cmd_t *out, int max);
/* Answer a command: written on the next attached tick; only the latest is kept. */
void mb_reply(mailbox_t *m, uint8_t seq, uint8_t status);
/* The state block to show (len clamped to NBNX_STATE_MAX). Copied; written by the ticks (see above). Kept
 * while idle and written in full after the attach. */
void mb_put_state(mailbox_t *m, const uint8_t *buf, uint16_t len, uint8_t ver);

/* The image of a bulk slot (0..7; len clamped to NBNX_BULK_SLOT - NBNX_BULK_HDR), copied and written by the ticks
 * (see above). The latest put replaces an older one, also one half written. Kept while idle. */
void        mb_put_slot(mailbox_t *m, uint8_t slot, const uint8_t *buf, uint16_t len, uint8_t ver);
uint32_t    mb_slot_writes(const mailbox_t *m);    /* complete slot writes since the attach */
int         mb_same_session(const mailbox_t *m);   /* 1 if the last attach had the same nonzero session as the one before */

/* Put an image (copied; at most NBNX_FILE_MAX) of the given kind into the file area, in pieces. Returns 1 when the put
 * started, 0 when it was dropped (the mailbox is idle, or a file page the image needs is none; mb_file_put_done then
 * stays 0). */
int         mb_file_put(mailbox_t *m, const uint8_t *img, uint16_t len, uint8_t kind);
int         mb_file_put_done(const mailbox_t *m);   /* 1 once the even F_SEQ of that put has landed */
/* Start reading the image the Next wrote. mb_file_taken: 0 while reading, 1 done and the CRC matches (img points
 * at the copy, valid until the next take), -1 failed (see above). */
void        mb_file_take(mailbox_t *m);
int         mb_file_taken(mailbox_t *m, const uint8_t **img, uint16_t *len, uint8_t *kind);

uint32_t    mb_bad(const mailbox_t *m);            /* bad events plus bad commands since the attach */
uint32_t    mb_cmds(const mailbox_t *m);           /* valid commands since the attach */
uint32_t    mb_state_writes(const mailbox_t *m);   /* complete state block writes since the attach */
const char *mb_foreign(const mailbox_t *m);        /* the last refused FWID as text ("" if none) */
int         mb_foreign_new(mailbox_t *m);          /* 1 once per new (page, FWID) refusal: log it */
int         mb_foreign_page(const mailbox_t *m);   /* the page of that refusal, -1 if none (cleared by an attach) */

#endif
