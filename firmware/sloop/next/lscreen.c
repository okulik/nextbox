/* SPDX-License-Identifier: GPL-3.0-only */
/* lscreen: see launch.h. Bank 36 (SB_LSCREEN): the texts of spec 7 (rows 227-244, its failure table in both columns)
 * and the install screen, from the launch block LV in bank 5, which bank 35 (launch.c) fills; this bank reads no
 * other state and calls resident code (scr.h) and lpic.c, in the same bank. The install screen is a tape load: the
 * picture on Layer 2 (256 x 192, under the tilemap cells 8 to 71 of rows 4 to 27) loads line by line, the border
 * stripes (lpic.c lpic_frame); the tilemap shows the messages in a black panel at the bottom of the picture, rows
 * LS_BOT - n to LS_BOT - 1 for n lines (3, up to 5), cells LS_X to LS_X + LS_W - 1, in the app font and the default
 * styles. Every other cell is the tile LS_TCLEAR, all the transparent index, so Layer 2 and the border show through;
 * when the picture may not show (lpic_allowed 0: not in the build, or the page guard), the window of the picture, rows
 * LS_TOP to LS_BOT - 1, cells LS_X to LS_X + LS_W - 1, is black spaces in the style of the panel, so the stripes show
 * in the border only.
 * Once the screen is gone lpic_end restores the display (lscreen_frame).
 *
 * zsdcc: the table of this bank is reached through a function and its strings go straight to the calls (a banked
 * address split into bytes is refused by z80asm, docs/next-memory.md); no division (library code would go resident).
 * No apostrophes in this file (z88dk pragma pre-pass). */
#ifdef __SDCC
#pragma codeseg BANK_36
#pragma constseg BANK_36
#endif
#include <stdint.h>
#include <string.h>
#include "launch.h"
#include "scr.h"
#include "nbboot.h"               /* NBB_S_*, and through it nbpl.h: NBB_E_* */
#include "nb_release.h"           /* NB_VERSION_UC, NB_INSTALL_NEX */
#include "lpic.h"
#include "applink.h"              /* app_link.usb_flip: the ring of the DEV MODE flip */
#include "hold.h"                 /* HOLD_STEPS, HOLD_CH_FULL, HOLD_CH_TOGO: the ring as DELETE shows it */
#include "../../../platform/proto/nbver.h"

extern al_t app_link;             /* main.c */

#define LS_X      8               /* the panel: cells LS_X to LS_X + LS_W - 1, over the picture */
#define LS_W      64
#define LS_TOP    4               /* the first row of the picture (rows 4 to 27) */
#define LS_BOT    28              /* the row under the panel (the picture ends on row 27) */
#define LS_NMAX   5               /* the rows of the panel at most (INSTALLED with the lines of NB-E10, the question
                                     with its keys on two rows) */
#define LS_TCLEAR ((uint8_t)255)  /* the transparent tile, defined on the first draw */
#define LS_TBLACK ((uint8_t)0)    /* the space: black in PAL_WHITE, the window without the picture */
#define CH_0      48
#define CH_LA     97              /* a */
#define CH_LZ     122             /* z */
#define CH_RB     93              /* ] (no apostrophes in this file: the character as a code) */

/* A failure of spec 7: its code, its text after PI: in the status bar, its lines on the install screen (b 0: none).
 * Code 1 and the codes not here: THE PI LOADER FAILED (E<n>), PI: LOADER FAILED E<n>. NBB_E_PERSIST is no failure
 * (nextboxd still runs): its lines show under INSTALLED, and its status text if it ever comes as one. */
typedef struct { uint8_t code; const char *bar, *a, *b; } ls_fail_t;
static const char LS_LOG[] = "ITS LOG: /TMP/NEXTBOXD.LOG ON THE PI";
static const char LS_NDNA[] = "NEXTBOXD DOES NOT ANSWER";
static const char LS_NDNS[] = "NEXTBOXD DID NOT START";
static const char LS_TS[] = "TRANSFER STOPPED";
static const char LS_TTS[] = "THE TRANSFER STOPPED";
#define LS_NF 16
static const ls_fail_t LS_FAIL[LS_NF] = {
    { NBB_E_NOUART, "NO ANSWER", "THE PI DOES NOT ANSWER", "IS THE PI FITTED, WITH ALPINENEXT ON ITS CARD?" },
    { NBB_E_SPIOFF, "SPI LINK OFF", "THE PI SPI LINK IS OFF", "THIS CORE MAY HAVE NO PI SPI LINK: SEE SUPPORTED.MD" },
    { NBB_E_NOMEM, "NO MEMORY", "NOT ENOUGH MEMORY", "NEXTZXOS HAS NO 8K PAGE FREE" },
    { NBB_E_FILE, "FILE ERROR", "CANNOT READ OR WRITE THE .NEX FILE", "COPY THE DOWNLOAD TO THE CARD AGAIN" },
    { NBB_E_NOREPLY, "STOPPED ANSWERING", "THE PI STOPPED ANSWERING", 0 },
    { NBB_E_NOATTACH, LS_NDNA, LS_NDNA, LS_LOG },
    { NBB_E_NSTALL, LS_TS, LS_TTS, 0 },
    { NBB_E_NOLZMA, "NO PYTHON", "THE PI HAS NO PYTHON WITH SPIDEV AND LZMA", 0 },
    { NBB_E_OLD, "ALPINENEXT TOO OLD", "ALPINENEXT IS TOO OLD", "NEXTBOX NEEDS ALPINENEXT 0.5.9 OR NEWER" },
    { NBB_E_SPI, "CANNOT READ THE NEXT", "THE PI CANNOT READ THE NEXT OVER SPI", 0 },
    { NBB_E_STALL, LS_TS, LS_TTS, 0 },
    { NBB_E_DAMAGED, "NEXTBOXD DAMAGED", "NEXTBOXD ARRIVED DAMAGED", "IF IT HAPPENS AGAIN, COPY THE DOWNLOAD AGAIN" },
    { NBB_E_START, LS_NDNS, LS_NDNS, LS_LOG },
    { NBB_E_WRITE, "CANNOT WRITE ITS CARD", "THE PI CANNOT WRITE ITS CARD", 0 },
    { NBB_E_FORMAT, "UNKNOWN FILE", "THE PI LOADER DOES NOT KNOW THIS FILE", 0 },
    { NBB_E_PERSIST, "NOT SAVED ON THE PI CARD", "ALPINENEXT COULD NOT SAVE TO ITS CARD",
      "NEXTBOXD RUNS UNTIL THE PI RESTARTS" },
};

/* The failure of code, 0 when it has no row */
static const ls_fail_t *ls_fail(uint8_t code)
{
    const ls_fail_t *f = LS_FAIL;
    uint8_t i;

    for (i = 0; i < LS_NF; i++, f++)
        if (f->code == code)
            return f;
    return 0;
}

/* s at d; the NUL after it, where the next text goes */
static char *ls_cat(char *d, const char *s)
{
    while ((*d = *s++) != 0)
        d++;
    return d;
}

/* n in decimal at d */
static char *ls_num(char *d, uint8_t n)
{
    uint8_t h = 0, t = 0;

    while (n >= 100) {
        n -= 100;
        h++;
    }
    while (n >= 10) {
        n -= 10;
        t++;
    }
    if (h)
        *d++ = (char)(CH_0 + h);
    if (h || t)
        *d++ = (char)(CH_0 + t);
    *d++ = (char)(CH_0 + n);
    *d = 0;
    return d;
}

/* A version of LV (up to LV_VER characters) in capitals at d */
static char *ls_ver(char *d, const char *v)
{
    uint8_t n = LV_VER;
    char c;

    while (n-- && (c = *v++) != 0)
        *d++ = c >= CH_LA && c <= CH_LZ ? (char)(c - 32) : c;
    *d = 0;
    return d;
}

/* The line of the step: for the status bar (bar: PI: first, and ALPINENEXT for the console wait) or the install
 * screen. DONE is still WAITING FOR NEXTBOXD in the bar until the link sees the attach. */
static void ls_step(char *d, uint8_t bar)
{
    if (bar)
        d = ls_cat(d, "PI: ");
    switch (LV.step) {
    case NBB_S_WAIT:
        d = ls_cat(d, bar ? "WAITING FOR ALPINENEXT " : "WAITING FOR THE PI ");
        d = ls_num(d, LV.secs);
        ls_cat(d, " S");
        break;
    case NBB_S_CHECK:
        ls_cat(d, "CHECKING THE PI");
        break;
    case NBB_S_SEND:
        d = ls_num(ls_cat(d, "SENDING NEXTBOXD "), LV.pct);
        ls_cat(d, " %");
        break;
    case NBB_S_SAVE:
        ls_cat(d, "SAVING ON THE PI CARD");
        break;
    case NBB_S_START:
        ls_cat(d, "STARTING NEXTBOXD");
        break;
    case NBB_S_COPY:
        d = ls_num(ls_cat(d, "COPYING TO " NB_INSTALL_NEX " "), LV.pct);
        ls_cat(d, " %");
        break;
    default:                          /* NBB_S_ATTACH, NBB_S_DONE */
        ls_cat(d, "WAITING FOR NEXTBOXD");
    }
}

const char *lscreen_status(uint8_t tag)
{
    char *d = LV.status;
    const ls_fail_t *f;

    if (!tag)
        return 0;
    if (tag == 1) {
        ls_cat(d, "NO PI: NEXTBOXD NOT RUNNING");
    } else if (LV.ui == LV_LINKED && LV.warn) {   /* connected after NB-E10 (launch_bg: for LV_HOLD frames) */
        ls_cat(ls_cat(d, "PI: "), ls_fail(LV.warn)->bar);
    } else if (app_link.usb_flip && LV.ui == LV_LINKED) {
        /* the DEV MODE flip (home.c): the Pi reboots to apply the new port role. launch_bg retags as the wait goes
         * on (a cell every 512 frames, the tag 2 + the cells), so this ring fills as the DELETE ring does
         * (hold.h hold_text): solid squares in brackets; the launch texts take over when an attempt runs
         * (LV_START), and the ring goes when the flip is cleared */
        uint8_t i, fill = (uint8_t)(tag - 2);
        if (fill > HOLD_STEPS)
            fill = HOLD_STEPS;
        d = ls_cat(d, "PI REBOOTING  [");
        for (i = 0; i < HOLD_STEPS; i++)
            *d++ = i < fill ? HOLD_CH_FULL : HOLD_CH_TOGO;
        *d++ = CH_RB;
        *d = 0;
    } else if (LV.step != NBB_S_FAIL) {
        ls_step(d, 1);
    } else {
        d = ls_cat(d, "PI: ");
        f = ls_fail(LV.err);
        if (f)
            d = ls_cat(d, f->bar);
        else
            d = ls_num(ls_cat(d, "LOADER FAILED E"), LV.err);
        ls_cat(d, "   ENTER RETRY");
    }
    return LV.status;
}

/* Row y of the panel in full, each cell written once (no blank frame between): the text s (0 none) from LS_X in style
 * pal, at most LS_W characters, and spaces after it (in pal too: every style of the screen has the black
 * background) */
static void ls_line(uint8_t y, const char *s, uint8_t pal)
{
    char b[LS_W + 1];
    char *d = b;

    memset(b, CH_SPACE, LS_W);
    b[LS_W] = 0;
    if (s)
        while (*s && d < b + LS_W)
            *d++ = *s++;
    scr_text(LS_X, y, b, pal);
}

/* The first row of a panel of n rows; the rows above it, up to LS_NMAX rows from the bottom, transparent again, or
 * black without the picture (the panel of the last state may have been higher) */
static uint8_t ls_panel(uint8_t n)
{
    uint8_t y, t = lpic_allowed() ? LS_TCLEAR : LS_TBLACK;

    for (y = LS_BOT - LS_NMAX; y < (uint8_t)(LS_BOT - n); y++)
        scr_tfill(LS_X, y, LS_W, 1, t, PAL_WHITE);
    return (uint8_t)(LS_BOT - n);
}

void lscreen_draw(void)
{
    char b[SCR_W + 1], k[SCR_W + 1];
    const ls_fail_t *f;
    char *d, *e;
    uint8_t y, two;

    if (LV.ui != LV_ASK && LV.ui != LV_KEPT && LV.ui != LV_INSTALL)
        return;
    if (LV.full) {                    /* every cell transparent: tile LS_TCLEAR all ART_TRANSPARENT (index 15) */
        memset(scr_tiledef(LS_TCLEAR), 0xFF, 32);
        scr_tfill(0, 0, SCR_W, SCR_H, LS_TCLEAR, PAL_WHITE);
        if (!lpic_allowed())          /* no picture: its window black, the stripes in the border only */
            scr_tfill(LS_X, LS_TOP, LS_W, LS_BOT - LS_TOP, LS_TBLACK, PAL_WHITE);
        LV.full = 0;
        LV.dirty = 1;
    }
    if (!LV.dirty)
        return;
    LV.dirty = 0;
    if (LV.ui == LV_ASK) {            /* the question (row 244): before anything is written */
        e = ls_ver(ls_cat(k, "ENTER INSTALL "), LV.dl);
        d = ls_cat(e, "   BREAK KEEP ");
        d = LV.inst[0] ? ls_ver(d, LV.inst) : ls_cat(d, "IT");
        two = (uint8_t)(d > k + LS_W);   /* the keys wider than the panel: ENTER and BREAK on a row each */
        y = ls_panel(two ? 5 : 4);
        if (LV.inst[0])
            ls_ver(ls_cat(b, NB_INSTALL_NEX " HAS "), LV.inst);
        else
            ls_cat(b, NB_INSTALL_NEX " HAS NO VERSION");
        ls_line(y++, b, PAL_WHITE);
        ls_ver(ls_cat(b, "THIS FILE IS "), LV.dl);
        ls_line(y++, b, PAL_WHITE);
        ls_line(y++, LV.ask == NBV_LOWER ? "IT IS OLDER" : "THEIR ORDER IS UNKNOWN", PAL_G4);
        if (two) {
            *e = 0;                   /* k: ENTER INSTALL and the version; after the three spaces, BREAK KEEP */
            ls_line(y++, k, PAL_G4);
            e += 3;
        } else {
            e = k;
        }
        ls_line(y, e, PAL_G4);
        return;
    }
    if (LV.ui == LV_KEPT) {
        y = ls_panel(2);
        ls_line(y++, "NOTHING CHANGED. START " NB_INSTALL_NEX, PAL_WHITE);
        ls_line(y, "ANY KEY RESTARTS THE NEXT", PAL_G4);
        return;
    }
    if (LV.step == NBB_S_FAIL) {
        y = ls_panel(3);
        f = ls_fail(LV.err);
        if (f) {
            ls_line(y++, f->a, PAL_RED);
            ls_line(y++, f->b, PAL_G4);
        } else {
            ls_cat(ls_num(ls_cat(b, "THE PI LOADER FAILED (E"), LV.err), ")");
            ls_line(y++, b, PAL_RED);
            ls_line(y++, 0, PAL_G4);
        }
        if (LV.mode)
            ls_line(y, "ENTER TRY AGAIN   BREAK GO ON WITHOUT THE PI", PAL_G4);
        else                          /* the own NEX could not be read (launch_mode): nothing to try again */
            ls_line(y, "BREAK GO ON WITHOUT THE PI", PAL_G4);
        return;
    }
    if (LV.step == NBB_S_DONE) {
        f = LV.warn ? ls_fail(LV.warn) : 0;   /* NB-E10: not saved on the Pi card; nextboxd runs */
        y = ls_panel(f ? 5 : 3);
        ls_line(y++, "INSTALLED", PAL_WHITE);
        ls_line(y++, "FROM NOW ON START " NB_INSTALL_NEX, PAL_G4);
        if (f) {
            ls_line(y++, f->a, PAL_G4);
            ls_line(y++, f->b, PAL_G4);
        }
        ls_line(y, "ENTER GO ON", PAL_G4);
        return;
    }
    y = ls_panel(3);
    ls_line(y++, "NEXTBOX " NB_VERSION_UC, PAL_WHITE);
    ls_step(b, 0);
    ls_line(y++, b, PAL_G4);
    /* STATE 7 in the RO overlay mode: nextpi-admin_persist saves all that is pending */
    ls_line(y, LV.step == NBB_S_SAVE && LV.ro ? "ALPINENEXT SAVES ALL ITS PENDING CHANGES TO ITS CARD" : 0, PAL_G4);
}

void lscreen_frame(uint8_t r) __z88dk_fastcall
{
    if (LV.ui == LV_ASK || LV.ui == LV_KEPT || LV.ui == LV_INSTALL) {
        lscreen_draw();
        lpic_frame(LV.ui, LV.step, LV.pct);
        return;
    }
    if (LV.shown)                     /* the install screen is gone: the display as the app has it */
        lpic_end();
    lscreen_status(r);
}
