/* SPDX-License-Identifier: GPL-3.0-only */
/* launch: the launch of a release on the Next (spec 7, rows 227-244), the side of SLOOP: the platform part is
 * nbboot.h (platform/next/common), which launch.c drives. No apostrophes in this file (z88dk pragma pre-pass).
 *
 * Three banks, which never call each other (screens.h):
 *   - SB_LAUNCH (bank 35, launch.c): the state machine of nbboot.c, with uart.c, nbboot_next.c and proto/nbver.c
 *     included at the end of launch.c; at most 8 KB (mapcheck), as MMU slot 7 is the window of nbboot_next.c onto the
 *     boot and ring pages;
 *   - SB_LSCREEN (bank 36, lscreen.c, lpic.c): the texts of spec 7 and the install screen, drawn through scr.h, its
 *     picture and border stripes through lpic.c; at most 8 KB;
 *   - and after the launch the files step, SB_LFILES (bank 25, lfiles.c, below).
 * They meet in the launch block LV (lv_t below), at a fixed address in bank 5 (LV_ADDR, 0x5400, under the IM2 jump at
 * 0x5757, docs/next-memory.md), which no bank swap hides: bank 35 copies the few bytes of nbb a screen shows into it,
 * bank 36 reads them and writes the status text there. Main (resident) calls bank 25, then 35, then 36 (main.c
 * lframe).
 * nbb itself (nbboot.h, NBB_RAM bytes) is in bank 5 too, right after the block (NBB_ADDR, launch.c): a fixed
 * 16-bit address, outside slot 7, at 0x4000 or above as esx_call wants, costing neither resident nor bank 35 bytes
 * (zsdcc reaches a banked nbb by splitting its address into bytes, which z80asm refuses for a bank address).
 *
 * Release or dev by the NEX handle (row 208): the NEX loader writes the handle of the open file into __z_fd_nex
 * (main.c _z_fd_nex, 0xFF in the build). 0xFF (pushed by nxdev push): dev. Else nbb_probe: a payload of this
 * firmware is a release; none is dev. LAUNCH_DEVFILE (sloop_launch.h, from the Makefile: a path, row 240) makes a
 * pushed app open that file and take it as its own.
 *
 * The order in main (screens.h: each call with its bank mapped):
 *   launch_mode (before mb_open: esx_mmu0 = esx_mmu1 = 0xFF) -> mb_open -> the pages it asked for, which main takes
 *   with mb_alloc_page into LV.page (before kbd_start; resident: IDE_BANK pages RAM 7 into slot 6 while it runs, so
 *   no bank code may call it) -> kbd_start ... files_start -> launch_choose:
 *     LAUNCH_NONE    dev: nothing more; ENTER is REC, the status bar NO PI as before;
 *     LAUNCH_START   the splash (lpic.h: the picture for 2 s, black while the key that skipped it is down; bank 36,
 *                    with an lframe each frame, so the start runs behind it), then TRACKS; with no picture in the
 *                    build, TRACKS at once;
 *     LAUNCH_INSTALL, LAUNCH_ASK  the install screen, which blocks until launch_frame returns another value than
 *                    LAUNCH_SHOWN; then TRACKS.
 *   Each frame (the install screen, then the main loop): launch_frame (bank 35), then lscreen_frame (bank 36) with
 *   what it returned; in the main loop the status bar shows LV.status while that value is not 0 (it changes with the
 *   text).
 * ENTER (ACT_REC) is launch_enter: while the app is not connected the retry of the launch, else SLC_REC. After BREAK
 * on a failure (LV_BREAK) the retry runs the launch nbb holds, an install or a start, in the background (LV_START, its
 * text in the status bar); after the own NEX could not be read (no mode, LV_OFF) ENTER stays SLC_REC.
 *
 * NR 0x7F (the page nextboxd finds the mailbox by): mb_open publishes it, and nextboxd attaches once APP_HB moves
 * (first in frame_wait, after launch_choose). For the install screen launch_choose takes it back (0xFF), so no running
 * nextboxd attaches while the question is up or before the install reaches its own attach point: nbboot.c writes it
 * again at NB-E0 or NB-E10; BREAK on a failure (TRACKS without the Pi) writes it too once the loader ran (nbb.st not
 * 0: it stops a nextboxd of another version), else not, as one may still run; KEEP never does (KS3 step 7.6).
 * A start and the dev path keep what mb_open wrote: a running nextboxd links at once.
 *
 * The files step (lfiles.c, bank 25, SB_LFILES): once a release launch in NBB_M_START or NBB_M_INSTALL ends NBB_OK
 * (nbb.step NBB_S_DONE), or a start runs no more frames as it connected to a nextboxd that ran already before its line
 * began (LV_LINKED, nbb.lpos 0: the same version run again while its nextboxd still runs), the files of its payload
 * (platform nbfiles.h: the songs of the module) are copied into their folder on the card when missing, once a run.
 * Never in NBB_M_KEEP, never after a failure (nor in a retry after BREAK on one: BREAK sets LV_F_DONE), never in
 * dev. Main calls lfiles_frame first in each lframe: on the first frame with no file job (filebusy 0) after that it
 * begins (no esxDOS call), then it makes one nbf_frame a frame until NBF_DONE, and passes filebusy 1 to launch_frame
 * in those frames. While it runs (LAUNCH_FILES_RUN) main calls no files_frame and app_file starts no job,
 * launch_enter makes no retry, and OPEN and SAVE AS (bank 32) read neither their folder nor a header (the list waits,
 * READING): the step and nbb share the NEX handle, and one esxDOS user runs at a time. The one call left is the close
 * of the folder when OPEN or SAVE AS is left mid-listing (open_list_stop), on another handle. It shows nothing of its
 * own. Its state nbf is in bank 5 (NBF_ADDR, below), its buffer in bank 25 (lfiles_ram.asm).
 * Two edges, both accepted:
 *   - main calls keys() after files_frame and before lframe, so a file job may start in the frame the step begins. It
 *     then waits the step out (about 2.5 s for House One): it has made no esxDOS call yet, and its waits count
 *     files_frame calls, so nothing times out.
 *   - files.c sees an attach as the one-frame pulse app_link.attached, which falls in a frame with no files_frame
 *     while the step runs: missed, for a Pi that is not fresh and only inside those 2.5 s. A fresh Pi (every install,
 *     every start that launches nextboxd) is caught by the SL_FRESH fallback of files.c. A start that links before its
 *     line sees the pulse in files_frame a frame before the step can begin: lf_ended reads LV_LINKED, which launch_bg
 *     sets after lfiles_frame in the same lframe. */
#ifndef SLOOP_LAUNCH_H
#define SLOOP_LAUNCH_H
#include <stdint.h>

/* launch_mode: dev, or a release (its value is the pages main takes for it: the boot page and NBB_RING_WANT ring
 * pages, nbboot.h) */
#define LAUNCH_DEV     0
#define LAUNCH_REL     5

/* launch_choose (the values of nbboot.h NBB_M_START, NBB_M_INSTALL, NBB_M_ASK) */
#define LAUNCH_NONE    0
#define LAUNCH_START   1
#define LAUNCH_INSTALL 2
#define LAUNCH_ASK     3

/* launch_install_frame */
#define LAUNCH_BUSY    0      /* the install screen stays (launch_frame: LAUNCH_SHOWN) */
#define LAUNCH_DONE    1      /* ENTER on INSTALLED: TRACKS, connected */
#define LAUNCH_GO_ON   2      /* BREAK on a failure: TRACKS without the Pi (NO PI, ENTER retries: LV_BREAK) */
#define LAUNCH_RESET   3      /* a key after BREAK on the question: the Next soft-resets (NR 0x02 = 1) */
#define LAUNCH_SHOWN   0xFF   /* launch_frame: the install screen stays */

/* LV.ui: what the launch shows */
#define LV_OFF     0          /* no launch: dev, or BREAK after the own NEX could not be read */
#define LV_ASK     1          /* the question (row 244) */
#define LV_KEPT    2          /* BREAK on it: NOTHING CHANGED, a key resets */
#define LV_INSTALL 3          /* the install screen: the steps, a failure, INSTALLED */
#define LV_START   4          /* the background start: its text in the status bar while not connected */
#define LV_LINKED  5          /* connected once: NO PI as before; a launch past its first line byte goes on to its
                                 end with no text; ENTER retries the start while not connected (once that ended) */
#define LV_BREAK   6          /* BREAK on a failure of a launch that ran: as LV_OFF, but ENTER retries it */

/* LV.files */
#define LV_F_NONE  0          /* the files step has not begun */
#define LV_F_RUN   1          /* it runs: no file job, no app_file job, no retry of the launch */
#define LV_F_DONE  2          /* it ended (once a run of the app), or never this run: BREAK on a failure */

#define LV_VER     24         /* the characters of a version on screen */
#define LV_HOLD    150        /* frames (3 s) PI: NOT SAVED ON THE PI CARD stays once connected after NB-E10 */
#define LV_STATUS  48         /* the status text, with its NUL */

/* The launch block (bank 5): written by bank 35, read by bank 36. The fields from mode to ro are the bytes of nbb_t
 * with those names, in its order (launch.c copies them as one). */
typedef struct {
    uint8_t ui;               /* LV_* */
    uint8_t full;             /* the install screen is drawn whole next (every cell) */
    uint8_t dirty;            /* something shown changed: the install screen draws its lines again */
    uint8_t tag;              /* launch_bg: 2..254, a new value at each change of the status text */
    uint8_t hold;             /* LV_LINKED: frames the warning of NB-E10 stays in the status bar */
    uint8_t shown;            /* the install screen set the display up (lpic.c lpic_frame): lpic_end restores it
                                 once the screen is gone */
    uint8_t files;            /* the files step (lfiles.c): LV_F_* */
    uint8_t page[LAUNCH_REL]; /* the pages main took (mb_alloc_page, 0xFF none): page[LAUNCH_REL - 1] the boot page,
                                 the others the ring */
    uint8_t mode, step, err, warn, pct, secs, ro;   /* nbb (nbboot.h) */
    int8_t  ask;              /* LV_ASK: NBV_LOWER or NBV_UNKNOWN (proto/nbver.h) */
    char    dl[LV_VER + 1];   /* LV_ASK: the version of this file and of the installed one, as in their payload */
    char    inst[LV_VER + 1]; /* headers, up to LV_VER characters ("" when the installed file is no release) */
    char    status[LV_STATUS];/* lscreen_status */
} lv_t;

#define LV_ADDR  0x5400
#define NBB_ADDR 0x5480       /* nbb (launch.c, its only address): NBB_RAM bytes to 0x5610, under LV_END */
#define NBF_ADDR 0x5610       /* nbf (lfiles.c, its only address): NBF_RAM bytes right after nbb, under LV_END */
#define LV_END   0x5757       /* the IM2 jump of kbd.asm (KBD_IM2_I 0x58: (0x58 - 1) x 0x101), then its table */
#ifdef __SDCC
#define LV (*(lv_t *)LV_ADDR)
#else
extern lv_t launch_lv;        /* launch.c on the host */
#define LV launch_lv
#endif
typedef char lv_fits[LV_ADDR + sizeof(lv_t) <= NBB_ADDR ? 1 : -1];
#define LAUNCH_FILES_RUN (LV.files == LV_F_RUN)   /* main: no files_frame, no app_file job */

/* ---- bank 35 (launch.c) ---- */

/* Before mb_open, bank 35 mapped: the block cleared; LAUNCH_DEVFILE opened when fd is 0xFF; then LAUNCH_DEV for fd
 * 0xFF (no file read) or a NEX without a payload of this firmware, LAUNCH_REL for a release. mb_nex_banks is set
 * whenever the NEX header was read (nbboot.h nbb_probe). A file error is LAUNCH_REL with NBB_E_FILE pending: the
 * install screen shows it. */
uint8_t launch_mode(uint8_t fd) __z88dk_fastcall;
/* After files_start: LAUNCH_NONE (dev), else the pages of LV.page into nbb, NBNX_FLAG_DEV cleared, nbb.mb set, and
 * nbb_choose: LAUNCH_START (the start begun), LAUNCH_INSTALL (begun; also a failure before it: no boot or ring page,
 * NBB_E_NOMEM, or the file error of launch_mode) or LAUNCH_ASK (nothing begun). For the last two the notes go off
 * and the install screen is drawn whole (lscreen_draw). */
uint8_t launch_choose(void);
/* A frame, from main: launch_install_frame while the install screen shows (LAUNCH_SHOWN while it stays, else its
 * result), else launch_bg(filebusy) */
uint8_t launch_frame(uint8_t filebusy) __z88dk_fastcall;
/* The install screen, a frame: the keys of the UI ring (ENTER and BREAK; any key after BREAK on the question;
 * releases and other keys dropped), then one nbb_frame while it runs; LAUNCH_* above. Off LAUNCH_BUSY the notes
 * are on again. LAUNCH_RESET soft-resets the Next first (on the Next it never returns). */
uint8_t launch_install_frame(void);
/* The background start, a frame (main loop; filebusy: a file job runs): app_launch_ms at the first attach; one
 * nbb_frame while not connected and not failed, and once connected while the launch is past its first line byte and
 * not done or failed (a nextboxd that ran already may attach while the line goes out: the line is finished and the
 * loader followed to its NB-E, so no half-typed line stays in the shell). Returns what the status bar shows:
 * app_link.nopi (0 nothing, 1 NO PI, as before) when there is no launch or it is connected, else LV.tag (2..254: the
 * launch text, a new tag at each change). Connected and done after NB-E10 (nbb.warn: a repair the Pi did not
 * persist), the tag of PI: NOT SAVED ON THE PI CARD for LV_HOLD frames first. */
uint8_t launch_bg(uint8_t filebusy);
/* ENTER (ACT_REC, after the screen keys): while the launch is on and the app is not connected, the retry from the
 * console step after a failure or once connected before (while it runs, also on after a connection, and while the
 * files step runs, nothing), and 1; else SLC_REC SLR_TOGGLE, once nextboxd has attached (as main.c send), and 0 */
uint8_t launch_enter(void);

/* ---- bank 25 (lfiles.c) ---- */

/* A frame, from main, first in lframe; filebusy: a file job runs. Begins the files step (above) when it may, or takes
 * its step; returns the filebusy for launch_frame: 1 in a frame of the step, else filebusy */
uint8_t lfiles_frame(uint8_t filebusy) __z88dk_fastcall;

/* ---- bank 36 (lscreen.c) ---- */

/* A frame, from main, with what launch_frame returned: lscreen_draw and lpic_frame while the install screen shows,
 * else lpic_end once if it showed, and lscreen_status(r) */
void lscreen_frame(uint8_t r) __z88dk_fastcall;

/* The status text for tag (launch_bg): 0 none; 1 NO PI; else the text of the launch (spec 7, the status bar
 * column), and ENTER RETRY after a failure. Into LV.status (bank 5: the screens keep the pointer); returns it, or 0 */
const char *lscreen_status(uint8_t tag);
/* The install screen from LV: whole when LV.full, its lines when LV.dirty; nothing else */
void lscreen_draw(void);

/* main.c (resident) */
extern uint16_t app_launch_ms;    /* kbd_ticks (1 ms, from kbd_start) at the first attach, 0 before */

#endif
