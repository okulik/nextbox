/* SPDX-License-Identifier: GPL-3.0-only */
/* screens: the screen window (docs/next-memory.md). Each screen group is a z88dk BANK_n section (org 0xC000,
 * through the codeseg and constseg pragmas of its file), seen in MMU slots 6 and 7 (0xC000-0xFFFF) only while main
 * has mapped it. Main maps the bank of a screen before every call into it (in draw, act, help, point and the
 * status), so no screen code ever runs from a bank that is not mapped. Main reaches a screen through its row of
 * screen_tab (below): screen_map maps the bank of the row, then main calls through it.
 *
 * Rules: no code calls from one bank into another; a bank calls resident code (0x8000-0xBFFF) and the shared page
 * (shared.h) only. Data a bank hands to resident code must stay valid while that bank is mapped, which it is for
 * the whole call. Resident (in this file, never in a bank): it is what maps the banks. Portable C: on the host
 * screen_bank and shared_map do nothing. No apostrophes in this file (z88dk pragma pre-pass). */
#ifndef SLOOP_SCREENS_H
#define SLOOP_SCREENS_H
#include <stdint.h>
#include "model.h"
#include "keys.h"
#include "vals.h"
#include "dials.h"
#include "applink.h"
#include "cards.h"

#define SB_TRACKS 24      /* tracks.c (TRACKS) and rec.c (REC READY, COUNT-IN, FREE TAKE) */
#define SB_CARDS  25      /* cards.c (SAVE pages: PRESETS, USER, SECTION, TOOLS, FILE) */
#define SB_LFILES 25      /* lfiles.c (the files step of the launch, launch.h) with nbfiles.c and its buffer
                           * (lfiles_ram.asm): main maps it for lfiles_frame */
#define SB_LAYERS 26      /* steps.c (the SEQ layer) and erase.c (the ERASE layer, with its variables) */
#define SB_DRUMS  27      /* drums.c (DRUMS) */
#define SB_MODEL  27      /* model.c (sl_decode, sl_diff): main maps it to read the state (plan 3 T11) */
#define SB_LMAP   27      /* lmap.c (keys_apply_track, keys_flags: keys.h): main maps it first (plan 5a T6) */
#define SB_NOTES  29      /* notes.c (the NOTES and PATTERN cards); bank 28 is the shared page (PAGE_56) */
#define SB_SONG   30      /* savel.c (the SAVE layer), song.c (SONG), and the four layers of plan 5a (lpunch.c, lroll.c,
                           * lkey.c, lmix.c, with keybed.c: the keys of ROLL and KEY) */
#define SB_FILES  31      /* files.c (the file job, no screen): main maps it for files_frame and app_file. At most
                           * 8 KB (mapcheck): slot 7 is its window onto a file page */
#define SB_OPEN   32      /* open.c (OPEN) and saveas.c (SAVE AS). At most 8 KB (mapcheck): slot 7 is its window
                           * onto the list page */
#define SB_PAGES  33      /* pages.c (the page screens of plan 5b) with its image (pages_ram.asm): code up to its
                           * buffers at 0xF500 in the second page (mapcheck), as pg_fetch (applink.h) maps the second
                           * bulk page into slot 6 for its copy */
#define SB_HOME   34      /* home.c (HOME, ABOUT and the logo of plan 5b task 6) with its image (home_ram.asm): code
                           * up to its buffers at 0xFC00 in the second page (mapcheck), as bank 33 */
#define SB_LAUNCH 35      /* launch.c (the launch of a release, launch.h) with nbboot.c and the platform files it
                           * includes (their state nbb is in bank 5: launch.h NBB_ADDR). At most 8 KB (mapcheck): slot 7
                           * is its window onto the boot and ring pages */
#define SB_LSCREEN 36     /* lscreen.c (the texts of the launch and the install screen). At most 8 KB (mapcheck) */

/* Maps 16 KB bank into the window: NR 0x56 = 2 bank, NR 0x57 = 2 bank + 1 (nextreg instructions, so the ISR may
 * run at any point). screen_cur is the bank it mapped last: main.c app_file maps the caller bank back from it. */
void screen_bank(uint8_t bank) __z88dk_fastcall;
extern uint8_t screen_cur;

/* ---- the screen table (screentab.c, resident) ---- */

/* Its rows: SCREEN_N, one per app_screen_t (cards.h, whose last member it is) */

/* One screen: its bank and its entries, each with the same arguments on every screen. Where a screen needs more
 * (the values, the dials, the pattern copies, the selected track, send), its entry is an adapter in its own bank
 * that reads the resident state of main.c (below), so the adapter costs bank bytes, not resident ones. A pointer
 * of a row points into the bank of the row: it is called only while screen_map has that bank mapped.
 * Its flags:
 *   SR_DELTAP     DELETE goes to the screen as ACT_CLEAR at the press, and the hold ring never starts (main.c
 *                 keys): OPEN deletes a file, SAVE AS rubs out;
 *   SR_KEEPLAYER  unused for now. */
#define SR_DELTAP    0x01
#define SR_KEEPLAYER 0x02
typedef struct {
    uint8_t bank;                                         /* SB_* */
    void (*draw)(const sl_view_t *v, sl_diff_t diff, uint8_t full);   /* once per frame while shown */
    uint8_t (*key)(act_t a, uint8_t rep);                 /* a key first (rep: an auto-repeat): 1 used, 0 main */
    void (*help)(const char *msg);                        /* a message for 1.5 s; 0 takes it away */
    void (*status)(const char *msg);                      /* NO PI; 0: another row of its bank keeps it */
    void (*leave)(void);                                  /* the switch away from it; 0: nothing to do */
    uint8_t flags;                                        /* SR_* */
} screen_row_t;

extern const screen_row_t screen_tab[SCREEN_N];

/* Maps the bank of screen s and returns its row */
const screen_row_t *screen_map(uint8_t s) __z88dk_fastcall;

/* The status msg (NO PI, 0 none) to every screen, shown or not: each row with a status entry, its bank mapped */
void screens_status(const char *msg) __z88dk_fastcall;

/* main.c switched, after every key and every state: off STEPS, steps_down cleared (the Pi lets its held steps go
 * at a view change: a stale one showed a red band when STEPS came back by rec_follow, S+G or S+P); the held of the
 * DELETE tap (app_link.held, applink.h al_delete) from the Pi, SLS_HELD_N (final review) */
void screens_switched(void);

/* main.c owns these (resident): the adapters of the rows read them */
extern sl_view_t app_view;        /* the last state */
extern vals_t app_vals;           /* the values of the screen shown (vals.h) */
extern dials_t app_dials;         /* the TRACKS dials */
extern al_t app_link;             /* the link: send, pat_ok */

#endif
