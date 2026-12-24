/* SPDX-License-Identifier: GPL-3.0-only */
/* applink: the link logic of the app (it was in main.c), with the mailbox reads passed in so the host test drives
 * it frame by frame (tests/test_applink.c, tests/test_hold.c). main.c keeps the Z80 parts: the mailbox reads, the
 * mapping, the frame wait.
 *
 * The link (protocol v3, spec 5.2 and row 66):
 *   - PI_HB moves every 10 ms while nextboxd is attached. If it stands still for 3 s, or no state came within 3 s
 *     of the start, the app shows NO PI and keeps running.
 *   - No SLC_NEW, ever (row 66): the project is the Pi one and comes back with it. On a re-attach the app neither
 *     forgets the state nor draws in full; the next state and the pattern copies draw what changed.
 *   - Commands go once nextboxd has attached the first time (one written before would be dropped by that attach).
 *     During a stall they still go: they wait in the ring, and the same session keeps them for the re-attach.
 *   - The screen shown goes as SLC_VIEW on every attach and at every switch (al_view), so the values of the state
 *     block (SLS_VALS) are those of the screen shown.
 *   - The pattern copies (al_slots): bulk slots 0..3, the pattern images of tracks 0..3 (sloop_pattern.h), into
 *     PAT(k) of the shared page, each when its seq moved, never accepted half written (bulk.h bk_copy). A copy the
 *     Pi tore by writing meanwhile leaves PAT(k) mixed, so pat_ok says which copies are whole: a screen draws
 *     PAT(k) only while bit k is set (plan 3 T13 ruling).
 *   - DELETE (al_delete): a tap does what the screen gives it (NOTES at the press, STEPS at the release); held,
 *     the ring, then SLC_CLEAR (hold.h).
 *
 * Code and rodata in the shared page (shared.h), not in a bank: al_slots runs with the bulk pages in slots 6 and 7,
 * where the banks are. Portable C. No apostrophes in this file (z88dk pragma pre-pass). */
#ifndef SLOOP_APPLINK_H
#define SLOOP_APPLINK_H
#include <stdint.h>
#include "hold.h"

#define AL_NOPI_FRAMES 150        /* 3 s of 20 ms frames */

/* The DEV MODE flip (home.c step on SLG_HOME_USB, proto/sloop_page.h): the Pi reboots to apply the new port role
 * (platform/pi/src/piusb.c), nextboxd goes with it and the app shows NO PI. usb_flip counts the frames since the
 * step was sent (0: no flip pending) and flip_at holds usb_flip at the last launch attempt; home.c zeroes both
 * with each flip. The counting, the clears and the due check are launch.c launch_bg, which runs every frame with
 * the launch and reads these fields directly: the shared page has no room for the code (mapcheck). A re-attach
 * clears the flip (nextboxd is back), and so does a flip that never took the Pi down: no NO PI within
 * AL_FLIP_GIVEUP frames (the set failed or changed nothing). The launch begins again on its own at the first due
 * (AL_FLIP_FIRST frames from the step), then every AL_FLIP_EVERY from the last. An attempt waits for the console
 * prompt itself (nbboot.h NBB_S_WAIT), so a slow boot is ridden out; the first attempt waits past the bootloader
 * of the Pi, where a key can stop its autoboot, not past the whole boot (the Pi is back in about 2 min,
 * pi-access.md). */
#define AL_FLIP_GIVEUP 750        /* 15 s: no NO PI by then, the flip did not take the Pi down */
#define AL_FLIP_FIRST  4500       /* 90 s before the first attempt */
#define AL_FLIP_EVERY  1500       /* 30 s between the starts of the attempts */

/* cr_send behind the rule above (main.c send), or a test double: nonzero when the command went out */
typedef uint8_t (*al_send_t)(uint8_t op, const uint8_t *a5);

typedef struct {
    al_send_t send;
    uint16_t hb;                  /* PI_HB as read last */
    uint8_t  pi_ok;               /* PI_HB moved in the last 3 s */
    uint8_t  linked;              /* nextboxd has attached once: commands may go */
    uint8_t  attached;            /* 1 on the frame of an attach (the first or again), else 0 */
    uint8_t  quiet;               /* frames PI_HB has stood still (stops at 255) */
    uint8_t  have;                /* a state has come since the start */
    uint8_t  nostate;             /* frames with no state, while have is 0 (stops at 255) */
    uint8_t  nopi;                /* NO PI shows */
    uint8_t  view, vgroup;        /* the screen shown (SLV_*) and its DRUMS group (SLV_D_*) */
    uint8_t  view_pend;           /* SLC_VIEW still to go */
    uint8_t  seq[4];              /* the slot seq of each pattern copy, 0 none */
    uint8_t  pat_ok;              /* bit k: PAT(k) is a whole copy (none yet, or one torn mid-way, clears it) */
    uint8_t  held;                /* the Pi holds a step of the SEQ layer (screens.h screens_switched: SLS_HELD_N) */
    hold_t   del;                 /* DELETE */
    uint8_t  del_undo;            /* the tap deleted a note on NOTES: SLC_UNDO at the ring */
    uint8_t  del_trk;             /* the track at the press */
    uint16_t usb_flip;            /* the DEV MODE flip: frames since its step was sent (0: none pending) */
    uint16_t flip_at;             /* usb_flip at the last launch attempt (home.c zeroes it with each flip) */
} al_t;

/* Once per frame, after the state read: pi_hb is PI_HB from the mailbox, state_new 1 when a state was decoded this
 * frame. Keeps pi_ok, linked, attached, quiet, have, nostate and nopi, and sends SLC_VIEW when it is due. */
void al_frame(al_t *s, uint16_t pi_hb, uint8_t state_new);

/* The screen to show is view (SLV_*), with group (SLV_D_*, 0 off DRUMS). Call it where the screen changes (the
 * switch key, the state that switches to or from REC), not when it is drawn: SLC_VIEW goes at once if it differs
 * from the last one, so a key after the switch in the same frame reaches the engine on the new view (the edits
 * that depend on the view, SLS_VALS). If the ring is full, or before nextboxd has attached, it goes with a later
 * al_frame. */
void al_view(al_t *s, uint8_t view, uint8_t group);

/* bulk: the bulk area as mapped (slot k at bulk + k * NBNX_BULK_SLOT; slots 0..3 are page BULK0). Copies each of
 * slots 0..3 whose seq moved (even, nonzero, not the one copied last) into PAT(k), and returns bit k for each
 * track copied (SLD_PAT(k) in the screen diff). A slot the Pi is writing waits for a later frame. pat_ok bit k
 * goes before a copy into PAT(k) starts and comes back only when that copy is whole, so a torn copy (the seq moved
 * during it) is never drawn; the next whole copy sets it again. On the Z80 the caller maps the bulk pages into
 * slots 6 and 7 around it, then maps the screen bank back. */
uint8_t al_slots(al_t *s, const volatile uint8_t *bulk);

/* DELETE: down 1 while held (from its UI codes, and once a frame from kbd_held), now the 1 ms tick, track the
 * selected track. Sends, through s->send:
 *   HOLD_TAP   on NOTES SLC_EDIT SLE_N_DELETE (the note under edit), at the press; on the other screens nothing;
 *   HOLD_TAP_UP (let go before 0.7 s) in the SEQ layer, while held is set (the Pi holds a step), SLC_EDIT
 *              SLE_H_CLEAR (its nudge, locks and fill go), never undone: the Pi has one undo session per STEPS
 *              opening, so an undo would take back every step edit since it opened (final review, spec 10.10);
 *   HOLD_HELD  SLC_UNDO 0 when the NOTES tap sent its delete: held past a tap, the note comes back before the
 *              clear (spec 10.8; with nothing deleted the undo swaps two equal snapshots, harmless);
 *   HOLD_DONE  SLC_CLEAR, the track selected at the press.
 * Returns the event, for the ring on the screen (main.c). */
uint8_t al_delete(al_t *s, uint8_t down, uint16_t now, uint8_t track);

/* The page image (proto/sloop_page.h): bulk slot SLG_SLOT, the first of the second bulk page (mb_bulk[1]), into dst
 * (at most max bytes) with bk_copy (bulk.h): when its seq is even, nonzero and not *seq, and it did not move during
 * the copy, *seq is that seq and it returns 1 (an empty image, which the Pi writes on a view with no page, copies
 * nothing). Otherwise 0, *seq as it was: no second bulk page, a slot being written or not moved; a copy the Pi tore
 * by writing meanwhile may have written part of dst (pages.c tells it by the version byte, which it zeroes first).
 * It maps the second bulk page into slot 6 for the copy and the first page of the screen bank (screen_cur) back after
 * it, so dst and seq must be outside slot 6 (pages_ram.asm: slot 7, the second page of bank 33). In the shared page. */
uint8_t pg_fetch(uint8_t *dst, uint16_t max, uint8_t *seq);

#endif
