/* SPDX-License-Identifier: GPL-3.0-only */
/* lscreen: see launch.h. Bank 36 (SB_LSCREEN): the texts of spec 7 (rows 227-244, its failure table in both columns)
 * and the install screen, from the launch block LV in bank 5, which bank 35 (launch.c) fills; this bank reads no
 * other state and calls only resident code (scr.h, nr_write16). The install screen: 80 x 32, the app font, the
 * default styles (scr_styles_m2, MONO), under the header of ABOUT (home.c): the logo of Nextbox (12 x 6 tiles, its
 * colours in the style PAL_MSG), NEXTBOX at 2 x beside it, VERSION and the version under that, a rule on row 8; the
 * lines from row 10, the keys on row 30. Once the screen is gone the default styles come back (lscreen_frame).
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
#include "kbd.h"                  /* nr_write */
#include "nb_release.h"           /* NB_VERSION_UC, NB_INSTALL_NEX */
#include "nextbox_logo.h"         /* after the pragmas: its tables in this bank */
#include "../../../platform/proto/nbver.h"

#define LS_X      2               /* the lines */
#define LS_LOGO_X 2               /* the header (as ABOUT, home.h AB_*): the logo, NB_LOGO_W x NB_LOGO_H tiles */
#define LS_LOGO_Y 1
#define LS_NAME_X 16              /* NEXTBOX at 2 x beside it, on 2 rows */
#define LS_NAME_Y 1
#define LS_VER_X  16              /* VERSION and the version, cut at LS_VER_N characters */
#define LS_VER_Y  4
#define LS_VER_N  40
#define LS_RULE_Y 8
#define LS_KEYS_Y 30
#define LS_TNAME  ((uint8_t)164)  /* + 4 k: the letter k of NEXTBOX at 2 x (N E X T B O), as scr_glyph_big lays it */
#define LS_NAME_N 7               /* the letters of NEXTBOX, 6 kinds: the second X has the tiles of the first */
#define LS_TLOGO  ((uint8_t)(256 - NB_LOGO_NT))   /* + t: the different tiles of the logo, to tile 255 */
#define LS_LOGO_PAL PAL_MSG       /* the style the logo is drawn in: its colours go there */
typedef char ls_tiles_fit[LS_TNAME + 4 * 6 <= LS_TLOGO ? 1 : -1];
#define CH_0      48
#define CH_LA     97              /* a */
#define CH_LZ     122             /* z */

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

/* Row y in full, each cell written once (no blank frame between): the text s (0 none) from LS_X in style pal, and
 * spaces around it (in pal too: every style of the screen has the black background) */
static void ls_line(uint8_t y, const char *s, uint8_t pal)
{
    char b[SCR_W + 1];
    char *d = b + LS_X;

    memset(b, CH_SPACE, SCR_W);
    b[SCR_W] = 0;
    if (s)
        while (*s && d < b + SCR_W)
            *d++ = *s++;
    scr_text(0, y, b, pal);
}

/* The rows of the lines (the keys on LS_KEYS_Y); a row without text in a state is written blank */
#define LS_Y0 10
#define LS_Y1 12
#define LS_Y2 14
#define LS_Y3 15

/* The tables of the logo, through functions (a banked address kept in a local may be split into bytes) */
static const uint8_t *ls_logo_tiles(void)
{
    return NB_LOGO_TILES;
}

static const uint8_t *ls_logo_map(void)
{
    return NB_LOGO_MAP;
}

static const uint16_t *ls_logo_rgb(void)
{
    return NB_LOGO_RGB;
}

/* s (NEXTBOX) at 2 x at the place of the name: each letter the tiles of the first like it, defined with it (s comes
 * as an argument: zsdcc splits the banked address of a string indexed in place into bytes, which z80asm refuses) */
static void ls_name(const char *s)
{
    uint8_t b[4 * LS_NAME_N], i, j;

    for (i = 0; i < LS_NAME_N; i++) {
        for (j = 0; s[j] != s[i]; j++)
            ;
        if (j == i)
            scr_glyph_big((uint8_t)(LS_TNAME + 4 * i), (uint8_t)s[i], ART_INK, ART_BG);
        j = (uint8_t)(LS_TNAME + 4 * j);
        b[2 * i] = j;
        b[2 * i + 1] = (uint8_t)(j + 1);
        b[2 * LS_NAME_N + 2 * i] = (uint8_t)(j + 2);
        b[2 * LS_NAME_N + 2 * i + 1] = (uint8_t)(j + 3);
    }
    scr_tiles(LS_NAME_X, LS_NAME_Y, b, 2 * LS_NAME_N, PAL_WHITE);
    scr_tiles(LS_NAME_X, LS_NAME_Y + 1, b + 2 * LS_NAME_N, 2 * LS_NAME_N, PAL_WHITE);
}

/* The header, on a blank screen: the logo (its tiles and its colours, LV.logo), NEXTBOX at 2 x, the version, the
 * rule */
static void ls_header(void)
{
    const uint8_t *t = ls_logo_tiles(), *m = ls_logo_map();
    const uint16_t *c = ls_logo_rgb();
    const char *s;
    char *d;
    uint8_t b[LS_VER_N + 1], i, j;

    nr_write(0x43, 0x30);         /* the first tilemap palette, auto-increment (scr.c PAL_CTRL_TM1) */
    nr_write(0x40, LS_LOGO_PAL << 4);
    for (i = 0; i < NB_LOGO_NCOL; i++, c++) {
        nr_write(0x44, (uint8_t)(*c >> 1));
        nr_write(0x44, (uint8_t)(*c & 1));
    }
    LV.logo = 1;
    for (i = 0; i < NB_LOGO_NT; i++, t += 32)
        memcpy(scr_tiledef((uint8_t)(LS_TLOGO + i)), t, 32);
    for (j = 0; j < NB_LOGO_H; j++, m += NB_LOGO_W) {
        for (i = 0; i < NB_LOGO_W; i++)
            b[i] = (uint8_t)(LS_TLOGO + m[i]);
        scr_tiles(LS_LOGO_X, (uint8_t)(LS_LOGO_Y + j), b, NB_LOGO_W, LS_LOGO_PAL);
    }
    ls_name("NEXTBOX");
    s = "VERSION " NB_VERSION_UC;
    d = (char *)b;
    i = LS_VER_N;
    while (i-- && (*d = *s++) != 0)
        d++;
    *d = 0;
    scr_text(LS_VER_X, LS_VER_Y, (const char *)b, PAL_G4);
    scr_tfill(0, LS_RULE_Y, SCR_W, 1, TL_RULE, PAL_WHITE);
}

void lscreen_draw(void)
{
    char b[SCR_W + 1], k[SCR_W + 1];
    const ls_fail_t *f;
    char *d;

    if (LV.ui != LV_ASK && LV.ui != LV_KEPT && LV.ui != LV_INSTALL)
        return;
    if (LV.full) {
        scr_fill(0, 0, SCR_W, SCR_H, CH_SPACE, PAL_WHITE);
        ls_header();
        LV.full = 0;
        LV.dirty = 1;
    }
    if (!LV.dirty)
        return;
    LV.dirty = 0;
    if (LV.ui == LV_ASK) {            /* the question (row 244): before anything is written */
        if (LV.inst[0])
            ls_ver(ls_cat(b, NB_INSTALL_NEX " HAS "), LV.inst);
        else
            ls_cat(b, NB_INSTALL_NEX " HAS NO VERSION");
        ls_line(LS_Y0, b, PAL_WHITE);
        ls_ver(ls_cat(b, "THIS FILE IS "), LV.dl);
        ls_line(LS_Y1, b, PAL_WHITE);
        ls_line(LS_Y2, LV.ask == NBV_LOWER ? "IT IS OLDER" : "THEIR ORDER IS UNKNOWN", PAL_G4);
        ls_line(LS_Y3, 0, PAL_WHITE);
        d = ls_cat(ls_ver(ls_cat(k, "ENTER INSTALL "), LV.dl), "   BREAK KEEP ");
        if (LV.inst[0])
            ls_ver(d, LV.inst);
        else
            ls_cat(d, "IT");
        ls_line(LS_KEYS_Y, k, PAL_G4);
        return;
    }
    if (LV.ui == LV_KEPT) {
        ls_line(LS_Y0, "NOTHING CHANGED. START " NB_INSTALL_NEX, PAL_WHITE);
        ls_line(LS_Y1, 0, PAL_WHITE);
        ls_line(LS_Y2, 0, PAL_WHITE);
        ls_line(LS_KEYS_Y, "ANY KEY RESTARTS THE NEXT", PAL_G4);
        return;
    }
    if (LV.step == NBB_S_FAIL) {
        f = ls_fail(LV.err);
        if (f) {
            ls_line(LS_Y0, f->a, PAL_RED);
            ls_line(LS_Y1, f->b, PAL_G4);
        } else {
            ls_cat(ls_num(ls_cat(b, "THE PI LOADER FAILED (E"), LV.err), ")");
            ls_line(LS_Y0, b, PAL_RED);
            ls_line(LS_Y1, 0, PAL_G4);
        }
        ls_line(LS_Y2, 0, PAL_G4);
        if (LV.mode)
            ls_line(LS_KEYS_Y, "ENTER TRY AGAIN   BREAK GO ON WITHOUT THE PI", PAL_G4);
        else                          /* the own NEX could not be read (launch_mode): nothing to try again */
            ls_line(LS_KEYS_Y, "BREAK GO ON WITHOUT THE PI", PAL_G4);
        return;
    }
    if (LV.step == NBB_S_DONE) {
        ls_line(LS_Y0, "INSTALLED", PAL_WHITE);
        ls_line(LS_Y1, "FROM NOW ON START " NB_INSTALL_NEX, PAL_G4);
        f = LV.warn ? ls_fail(LV.warn) : 0;   /* NB-E10: not saved on the Pi card; nextboxd runs */
        ls_line(LS_Y2, f ? f->a : 0, PAL_G4);
        ls_line(LS_Y3, f ? f->b : 0, PAL_G4);
        ls_line(LS_KEYS_Y, "ENTER GO ON", PAL_G4);
        return;
    }
    ls_line(LS_Y0, "INSTALLING", PAL_WHITE);
    ls_step(b, 0);
    ls_line(LS_Y1, b, PAL_G4);
    /* STATE 7 in the RO overlay mode: nextpi-admin_persist saves all that is pending */
    ls_line(LS_Y2, LV.step == NBB_S_SAVE && LV.ro ? "ALPINENEXT SAVES ALL ITS PENDING CHANGES TO ITS CARD" : 0, PAL_G4);
    ls_line(LS_KEYS_Y, 0, PAL_G4);
}

void lscreen_frame(uint8_t r) __z88dk_fastcall
{
    if (LV.ui == LV_ASK || LV.ui == LV_KEPT || LV.ui == LV_INSTALL) {
        lscreen_draw();
        return;
    }
    if (LV.logo) {                    /* the install screen is gone: PAL_MSG as it was */
        scr_styles(scr_styles_m2);
        LV.logo = 0;
    }
    lscreen_status(r);
}
