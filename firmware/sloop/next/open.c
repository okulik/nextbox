/* SPDX-License-Identifier: GPL-3.0-only */
/* open: see open.h; the cells are those of layout.h (LO_*, the header LV_*), from the mockup m4-files.html screen 3.
 * No apostrophes in this file (z88dk pragma pre-pass).
 *
 * zsdcc and the banked addresses (as erase.c): no table of this bank is indexed in line or kept in a local; the
 * strings go straight to the calls. */
/* The screen bank SB_OPEN (screens.h), with saveas.c: code and rodata; the variables in open_ram.asm (below). Before
 * the includes: the static functions of fname.h go to the bank too (fname.h); only fn_up and fn_eq. */
#ifdef __SDCC
#pragma codeseg BANK_32
#pragma constseg BANK_32
#endif
#include <stdint.h>
#include <string.h>
#include "open.h"
#define FN_COMPARE_ONLY           /* fn_up and fn_eq only (fname.h) */
#include "fname.h"
#include "files.h"
#include "scr.h"
#include "layout.h"
#include "cards.h"
#include "screens.h"
#include "shared.h"
#include "esx.h"
#include "launch.h"
#ifdef __SDCC
#include <arch/zxn.h>
#endif

#define OS_DONE  0                /* the listing: done (or none) */
#define OS_BEGIN 1                /* to read from the next step */
#define OS_READ  2                /* the folder open, entries still to read */
#define OS_SORT  3                /* the index being sorted, OPEN_SORT_BATCH records a step */
#define ASK_ENTER 1               /* the AGAIN asked */
#define ASK_DEL   2
#define ATTR_DIR  0x10
#define HDR_LEN   24              /* the NXB1 chunk: tag, length, 16 bytes; the mask at HDR_MASK */
#define HDR_MASK  9
#define CH_DOT    46
#define CH_Q      63
#define CH_N      78
#define CH_X      88

/* The variables of the screen. On the Next they are open_ram (open_ram.asm), OPEN_RAM bytes in bank 32: only the
 * code of open.c reads them, with the bank mapped (main maps it before every call here); the registers and the buffer
 * are at 0xC000 or above, as esx_call needs. Zero when the app starts. */
typedef struct {
    esx_regs_t r;
    const char *help_msg;         /* the message on the help line, while help_t runs */
    uint8_t help_t, help_dirty;
    uint8_t shown;                /* drawn in full since open_open: the help line may draw */
    uint8_t from;                 /* the screen it was opened from: a load that started goes back there */
    uint8_t st, fh;               /* the listing (OS_*), the folder handle */
    uint8_t n, more;              /* the files listed; 1 when the list stopped short (n SHOWN) */
    uint8_t clock, sort;          /* M_GETDATE answered; 1 by date, 0 by name */
    uint8_t cur, top;             /* the cursor, the first row shown */
    uint8_t dirty;                /* the rows, the count and the panel to draw again */
    uint8_t sorted, track;        /* OS_SORT: the index entries in order so far; 1: the cursor follows its file */
    uint16_t keep;                /* the record of the cursor while a sort runs (track) */
    uint8_t ask, ask_t;           /* the AGAIN asked (ASK_*), the frames it waits */
    uint16_t used, pos;           /* the next free byte of the page; the folder entries read */
    char buf[FN_DIR_N + ESX_DIRENT_MAX + 1];   /* a folder entry at buf + FN_DIR_N - 1 (its name lands at
                                                * buf + FN_DIR_N, after the folder), a path, a header */
} op_t;
#ifdef __SDCC
#define OPEN_RAM 324              /* the bytes of open_ram.asm: at least sizeof (op_t), checked here */
typedef char op_fits[sizeof(op_t) <= OPEN_RAM ? 1 : -1];
extern op_t open_ram;
#define XP(p) ((uint16_t)(p))
/* The list page in slot 7 (screen_bank maps the bank back there; each use maps it again) */
static uint8_t *page(void)
{
    ZXN_WRITE_MMU7(app_list_page);
    return (uint8_t *)0xE000u;
}
#else
static op_t open_ram;
extern uint8_t files_host_list[];
uint16_t esx_host_ptr(const void *p);
#define XP(p) esx_host_ptr(p)
#define page() files_host_list
#endif
#define S open_ram
#define R open_ram.r

/* ---- the list page ---- */

static uint8_t *rec(uint8_t i)
{
    uint8_t *p = page();

    return p + (p[OL_IDX(i)] | p[OL_IDX(i) + 1] << 8);
}

static uint16_t get16(const uint8_t *p)
{
    return (uint16_t)(p[0] | p[1] << 8);
}

static void set16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

/* The length of the name of record e without .nxb (all 40 when it was cut) */
static uint8_t base_len(const uint8_t *e)
{
    return (uint8_t)(e[OLR_LEN] - (e[OLR_CUT] ? 0 : 4));
}

/* 1 when record e is the open song: its name equal to files_title, no case. A title is at most 40 and a cut record
 * keeps 40, so a cut record is the song only when its first n are the title and, for n < 40, n is 37 or more and the
 * rest kept is the start of .nxb (title + .nxb is then over 40: cut) */
static uint8_t is_open(const uint8_t *e)
{
    uint8_t n = (uint8_t)strlen(files_title), i;
    const uint8_t *t = e + OLR_NAME + n;

    if (!n || n > base_len(e) || (!e[OLR_CUT] && n != base_len(e)))
        return 0;
    if (e[OLR_CUT] && n < OL_KEEP &&
        (n < OL_KEEP - 3 || t[0] != CH_DOT || (n < OL_KEEP - 1 && fn_up((char)t[1]) != CH_N) ||
         (n < OL_KEEP - 2 && fn_up((char)t[2]) != CH_X)))
        return 0;
    for (i = 0; i < n; i++)
        if (fn_up((char)e[OLR_NAME + i]) != fn_up(files_title[i]))
            return 0;
    return 1;
}

/* 1 when record x comes after record y in the sort: by name (no case, a name before a longer one it starts), by
 * date newest first (with a clock; without one the card order); the card order breaks a tie. The records lie in the
 * page in the card order, so a later record is later in the folder. The names compare as bytes, folded only where
 * they differ, with no call per character (the step stays short: OPEN_SORT_BATCH, open.h). */
static uint8_t after(const uint8_t *x, const uint8_t *y)
{
    const uint8_t *p, *q;
    uint8_t i, a, b, lx, ly, n;

    if (S.sort) {
        if (S.clock)
            for (i = OLR_DATE + 3; i >= OLR_DATE; i--)
                if (x[i] != y[i])
                    return x[i] < y[i];
    } else {
        lx = base_len(x);
        ly = base_len(y);
        n = lx < ly ? lx : ly;
        p = x + OLR_NAME;
        q = y + OLR_NAME;
        for (; n; n--) {
            a = *p++;
            b = *q++;
            if (a != b) {
                if ((uint8_t)(a - FN_C_LA) < 26)
                    a -= 32;
                if ((uint8_t)(b - FN_C_LA) < 26)
                    b -= 32;
                if (a != b)
                    return a > b;
            }
        }
        if (lx != ly)
            return lx > ly;
    }
    return x > y;
}

/* One step of the sort: OPEN_SORT_BATCH more index entries put in place among those sorted before them (binary
 * insertion: a full page in at most 22 steps, each bounded); at its end the cursor goes to its file (a sort asked on
 * a list) or to the top (a new list) */
static void sort_step(void)
{
    uint8_t *p = page(), *d, k, lo, hi, mid;
    uint16_t t, m;

    for (k = OPEN_SORT_BATCH; k && S.sorted < S.n; k--) {
        t = get16(p + OL_IDX(S.sorted));
        lo = 0;
        hi = S.sorted;
        while (lo < hi) {
            mid = (uint8_t)(lo + ((uint8_t)(hi - lo) >> 1));
            if (after(p + get16(p + OL_IDX(mid)), p + t))
                hi = mid;
            else
                lo = (uint8_t)(mid + 1);
        }
        d = p + OL_IDX(S.sorted) + 1;            /* entries lo..sorted - 1 up one (no library memmove) */
        for (m = OL_IDX(S.sorted - lo); m; m--, d--)
            *d = d[-2];
        set16(p + OL_IDX(lo), t);
        S.sorted++;
    }
    if (S.sorted < S.n)
        return;
    S.st = OS_DONE;
    S.cur = 0;
    if (S.track)
        for (k = 0; k < S.n; k++)
            if (get16(p + OL_IDX(k)) == S.keep)
                S.cur = k;
    S.dirty = 1;
}

/* The sort again (comma, full stop), from the next step; the cursor stays on its file */
static void resort(void)
{
    if (S.st == OS_DONE && S.n) {
        S.keep = get16(page() + OL_IDX(S.cur));
        S.track = 1;
    }
    if (S.st == OS_DONE || S.st == OS_SORT) {
        S.sorted = 0;
        S.st = OS_SORT;
    }
}

/* ---- esxDOS ---- */

static uint8_t call(uint8_t fn, uint8_t a, const void *ix, uint16_t bc)
{
    R.a = a;
    R.ix = XP(ix);
    R.bc = bc;
    return esx_call(fn, &R);
}

/* The sections of list record i from the header of the file at the path in buf: the NXB1 mask, or ? */
static void header(uint8_t i)
{
    uint8_t m = OL_SEC_BAD, fh;

    if (!call(ESX_F_OPEN, ESX_DRIVE_DEFAULT, S.buf, (uint16_t)ESX_MODE_READ << 8)) {
        fh = R.a;
        if (!call(ESX_F_READ, fh, S.buf, HDR_LEN) && R.bc == HDR_LEN) {
            m = (uint8_t)(S.buf[HDR_MASK] & 15);
            S.buf[4] = 0;                        /* the tag alone (no library memcmp: it would be resident) */
            if (!fn_eq(S.buf, "NXB1"))
                m = OL_SEC_BAD;
        }
        call(ESX_F_CLOSE, fh, 0, 0);
    }
    rec(i)[OLR_SEC] = m;
    S.dirty = 1;
}

/* The listing starts: the clock asked, the folder opened (none: an empty list) */
static void begin(void)
{
    S.n = S.more = S.cur = S.top = 0;
    S.used = OL_REC0;
    S.pos = 0;
    S.st = OS_DONE;
    S.dirty = 1;
    if (!app_list_page)
        return;
    S.clock = !call(ESX_M_GETDATE, 0, 0, 0);
    if (call(ESX_F_OPENDIR, ESX_DRIVE_DEFAULT, FN_FOLDER, (uint16_t)ESX_DIR_LFN << 8))
        return;
    S.fh = R.a;
    S.st = OS_READ;
}

void open_list_stop(void)
{
    if (S.st == OS_READ) {
        call(ESX_F_CLOSE, S.fh, 0, 0);
        S.st = OS_DONE;
    }
}

/* The folder read: the sort next (a new list, the cursor to the top at its end) */
static void finish(void)
{
    call(ESX_F_CLOSE, S.fh, 0, 0);
    S.st = OS_SORT;
    S.sorted = S.track = 0;
}

/* Up to k entries of the folder into the list: each .nxb (no case) a record; the end of the folder, OPEN_MAX files
 * or a full page end it */
static void step(uint8_t k)
{
    char *q = S.buf + FN_DIR_N;
    uint8_t *e, kl, cut;
    uint16_t len;

    S.dirty = 1;
    while (k--) {
        if (call(ESX_F_READDIR, S.fh, q - 1, 0) || !R.a) {
            finish();
            return;
        }
        S.pos++;
        len = (uint16_t)strlen(q);
        if ((q[-1] & ATTR_DIR) || len > 255 || len <= 4 || !fn_eq(q + len - 4, FN_EXT))
            continue;
        cut = len > OL_KEEP;
        kl = cut ? OL_KEEP : (uint8_t)len;
        if (S.n == OPEN_MAX || S.used + OLR_NAME + kl > OL_PAGE) {
            S.more = 1;
            finish();
            return;
        }
        set16(page() + OL_IDX(S.n), S.used);
        e = rec(S.n);
        e[OLR_LEN] = kl;
        e[OLR_CUT] = cut;
        set16(e + OLR_DIRPOS, S.pos - 1);
        memcpy(e + OLR_DATE, q + len + 1, 4);
        e[OLR_SEC] = OL_SEC_NONE;
        memcpy(e + OLR_NAME, q, kl);
        S.used += OLR_NAME + kl;
        if (cut) {                               /* the full name is here only now: its header at once, and the */
            memcpy(S.buf, FN_DIR, FN_DIR_N);     /* step ends (one file a step) */
            header(S.n++);
            return;
        }
        S.n++;
    }
}

void open_list_start(void)
{
    open_list_stop();
    S.st = OS_BEGIN;
}

uint8_t open_list_step(void)
{
    if (S.st == OS_BEGIN)
        begin();
    if (S.st == OS_READ)
        step(OPEN_DIR_BATCH);
    else if (S.st == OS_SORT)
        sort_step();
    return S.st == OS_DONE;
}

#ifndef __SDCC
uint8_t open_list_build(void)
{
    open_list_start();
    while (!open_list_step())
        ;
    return S.n;
}
#endif

/* The header of the first row on screen not read yet, if any: one file a frame */
static void headers(void)
{
    uint8_t i, *e, n;

    for (i = S.top; i < S.n && i < S.top + LO_ROWS; i++) {
        e = rec(i);
        if (e[OLR_SEC] == OL_SEC_NONE) {
            n = e[OLR_LEN];
            memcpy(S.buf, FN_DIR, FN_DIR_N);
            memcpy(S.buf + FN_DIR_N, e + OLR_NAME, n);
            S.buf[FN_DIR_N + n] = 0;
            header(i);
            return;
        }
    }
}

/* ---- drawing ---- */

void open_field(uint8_t x, uint8_t y, uint8_t w, uint8_t dx, const char *s, uint8_t pal)
{
    uint8_t b[SCR_W], c;

    memset(b, 0, w);
    for (; *s && dx < w; s++, dx++) {
        c = (uint8_t)fn_up(*s);
        b[dx] = (uint8_t)((c < CH_SPACE || c > 126 ? CH_Q : c) - CH_SPACE);
    }
    scr_tiles_diff(x, y, b, w, pal);
}

char *open_num(char *b, int16_t v, const char *s)
{
    char t[7];

    strcpy(b, sh_int(t, v));
    strcpy(b + strlen(b), s);                    /* (no library strcat: it would be resident) */
    return b;
}

/* The name of record e as shown (without .nxb), into b */
static char *name(char *b, const uint8_t *e)
{
    uint8_t n = base_len(e);

    memcpy(b, e + OLR_NAME, n);
    b[n] = 0;
    return b;
}

uint8_t open_list_n(void)
{
    return S.n;
}

char *open_name(char *b, uint8_t i)
{
    return name(b, rec(i));
}

uint8_t open_is_open(uint8_t i)
{
    return is_open(rec(i));
}

/* d as two digits and c into b */
static char *two(char *b, uint8_t d, char c)
{
    b[0] = (char)(FN_C_0 + d / 10);
    b[1] = (char)(FN_C_0 + d % 10);
    b[2] = c;
    return b + 3;
}

/* File row i on the screen: the name, OPEN, the sections, the date; the cursor row on G2 */
static void row(uint8_t i)
{
    uint8_t y = LO_ROW_Y(i), k = (uint8_t)(S.top + i), c, *e, sec, j, t, pal, pg;
    uint16_t dt;
    char b[44], *d;

    if (k >= S.n) {
        open_field(0, y, SCR_W, 0, "", PAL_WHITE);
        return;
    }
    c = k == S.cur;
    pg = c ? PO_CUR3 : PAL_WHITE;
    e = rec(k);
    open_field(0, y, LO_MARK_X, 1, name(b, e), c ? PO_CURW : PAL_G4);
    open_field(LO_MARK_X, y, LO_SEC_X - LO_MARK_X, 0, is_open(e) ? "OPEN" : "", c ? PO_CURG : PAL_T2);
    sec = e[OLR_SEC];
    for (j = 0; j < 8; j++) {                    /* a cell for each section, a blank after it */
        t = 0;
        pal = pg;
        if (!(j & 1)) {
            if (sec == OL_SEC_BAD) {
                if (!j)
                    t = CH_Q - CH_SPACE;
            } else if (sec != OL_SEC_NONE) {
                pal = PAL_HELP;
                if ((sec >> (j >> 1)) & 1) {
                    t = (uint8_t)(CH_A - CH_SPACE + (j >> 1));
                    pal = (uint8_t)PAL_INV_T(j >> 1);
                }
            }
        }
        scr_tiles_diff((uint8_t)(LO_SEC_X + j), y, &t, 1, pal);
    }
    b[0] = 0;
    if (S.clock) {                               /* DD.MM.YYYY */
        dt = get16(e + OLR_DATE + 2);
        d = two(b, (uint8_t)(dt & 31), CH_DOT);
        d = two(d, (uint8_t)((dt >> 5) & 15), CH_DOT);
        open_num(d, (int16_t)(1980 + (dt >> 9)), "");
    }
    open_field(LO_SEC_X + 8, y, SCR_W - LO_SEC_X - 8, LO_DATE_X - LO_SEC_X - 8, b, c ? PO_CUR3 : PAL_G3);
}

/* Everything the list shows: the sort, the count, then (once read and sorted: until then the rows stay as they
 * are) the rows, n SHOWN, the panel of the file under the cursor (its name, its sections, what ENTER does) */
static void rows(void)
{
    uint8_t i, *e = 0, sec, k = 0;
    char b[72];

    open_field(LO_SORT_X, LO_HEAD_Y, SCR_W - LO_SORT_X, 0, S.sort ? "BY DATE" : "BY NAME", PAL_G4);
    if (!app_list_page)
        strcpy(b, "NO MEMORY");
    else if (S.st != OS_DONE)
        strcpy(b, "READING");
    else if (!S.n)
        strcpy(b, "NO SONGS");
    else
        open_num(b, S.n, S.n == 1 ? " SONG" : " SONGS");
    open_field(0, LO_COUNT_Y, 20, 1, b, PAL_G3);
    if (S.st != OS_DONE)
        return;
    if (S.cur < S.top)
        S.top = S.cur;
    if (S.cur >= S.top + LO_ROWS)
        S.top = (uint8_t)(S.cur - LO_ROWS + 1);
    for (i = 0; i < LO_ROWS; i++)
        row(i);
    b[0] = 0;
    if (S.more)
        open_num(b, S.n, " SHOWN");
    open_field(LO_SHOWN_X, LV_SUB_Y, 12, 0, b, PAL_G4);
    if (S.n)
        e = rec(S.cur);
    b[0] = 0;
    if (e)
        name(b, e);
    open_field(0, LO_PANEL_Y, SCR_W, 1, b, PAL_WHITE);
    b[0] = 0;
    if (e) {
        sec = e[OLR_SEC];
        if (sec == OL_SEC_BAD) {
            strcpy(b, "BAD FILE");
        } else if (sec != OL_SEC_NONE) {
            for (i = 0; i < 4; i++)
                k += (sec >> i) & 1;
            open_num(b, k, k == 1 ? " SECTION" : " SECTIONS");
        }
    }
    open_field(0, LO_PANEL_Y + 2, SCR_W, 1, b, PAL_G3);
    b[0] = 0;
    if (e) {
        strcpy(b, "ENTER: LOAD");
        if (files_title[0] && !is_open(e)) {
            strcpy(b + 11, " (REPLACES ");
            strcpy(b + 22, files_title);
            strcpy(b + strlen(b), ")");
        }
    }
    open_field(0, LO_PANEL_Y + 4, SCR_W, 1, b, PAL_G4);
}

/* The key-help line: a message, or the keys */
static void line(void)
{
    S.help_dirty = 0;
    if (!S.shown)
        return;
    if (S.help_t)
        open_field(0, LV_HELP_Y, SCR_W, 1, S.help_msg, PAL_MSG);
    else
        open_field(0, LV_HELP_Y, SCR_W, 1,
                   "UP DOWN PICK  ENTER LOAD  , . SORT NAME/DATE  DELETE DELETE FILE  BREAK BACK", PAL_HELP);
}

void open_help(const char *msg)
{
    S.help_msg = msg;
    S.help_t = msg ? OPEN_HELP_FRAMES : 0;
    line();
}

void open_top(const char *s, uint8_t n)
{
#ifdef __SDCC
    scr_style_t t[16];
#else
    static scr_style_t t[16];     /* the host screen keeps the pointer */
#endif
    uint8_t r[2][2 * OPEN_TOP_MAX], i;

    memcpy(t, scr_styles_m2, sizeof t);
    t[PO_CURG].bg = t[PO_CURW].bg = t[PO_CUR3].bg = C_G2;
    t[PO_CURG].ink = C_T2;
    t[PO_CURW].ink = C_WHITE;
    t[PO_CUR3].ink = C_G3;
    scr_fill(0, 0, SCR_W, SCR_H, CH_SPACE, PAL_WHITE);
    scr_styles(t);
    for (i = 0; i < n; i++)
        scr_glyph_big((uint8_t)(OT_TITLE + 4 * i), (uint8_t)s[i], ART_INK, ART_BG);
    for (i = 0; i < 4 * n; i++)
        r[(i >> 1) & 1][2 * (i >> 2) + (i & 1)] = (uint8_t)(OT_TITLE + i);
    scr_tiles(LV_TITLE_X, 0, r[0], (uint8_t)(2 * n), PAL_WHITE);
    scr_tiles(LV_TITLE_X, 1, r[1], (uint8_t)(2 * n), PAL_WHITE);
    scr_text((uint8_t)(LV_TITLE_X + 2 * n + 2), LV_SUB_Y, FN_DIR, PAL_G4);
    scr_tfill(0, LV_RULE_Y, SCR_W, 1, TL_RULE, PAL_WHITE);
}

/* The header (open_top), the rule over the panel and the headings */
static void full(void)
{
    open_top("OPEN", 4);
    scr_tfill(0, LV_DRULE_Y, SCR_W, 1, TL_RULE, PAL_WHITE);
    scr_text(1, LO_HEAD_Y, "NAME", PAL_G3);
    scr_text(LO_SEC_X, LO_HEAD_Y, "SECTIONS", PAL_G3);
    scr_text(LO_DATE_X, LO_HEAD_Y, "SAVED", PAL_G3);
    S.shown = 1;
    S.dirty = 1;
    line();
}

void open_head(const sl_view_t *v)
{
    char b[12];
    int16_t bpm = v->bpm < 0 ? 0 : v->bpm > 999 ? 999 : v->bpm;
    uint8_t play = (v->flags & SLS_F_PLAYING) != 0;

    open_field(LV_BPM_X, 0, SCR_W - LV_BPM_X, 0, open_num(b, bpm, " BPM"), PAL_G4);
    open_field(LV_BPM_X, LV_PLAY_Y, SCR_W - LV_BPM_X, 0, play ? "PLAYING" : "STOPPED", play ? PAL_T2 : PAL_G3);
}

void open_draw(const sl_view_t *v, sl_diff_t d, uint8_t full_)
{
    if (full_) {
        full();
        d = SLD_ALL;
    }
    if (!LAUNCH_FILES_RUN) {      /* no folder or header read while the files step of the launch runs (launch.h) */
        if (S.st != OS_DONE)
            open_list_step();
        else
            headers();
    }
    if (S.ask_t && !--S.ask_t)
        S.ask = 0;
    if (S.dirty) {
        S.dirty = 0;
        rows();
    }
    if (v && (d & SLD_HEAD))
        open_head(v);
    if (S.help_t && !--S.help_t)
        S.help_dirty = 1;
    if (S.help_dirty)
        line();
}

void open_leave(void)
{
    open_list_stop();
    scr_fill(0, 0, SCR_W, SCR_H, CH_SPACE, PAL_WHITE);
    scr_styles(scr_styles_m2);
    S.shown = 0;
}

/* ---- the keys ---- */

void open_open(void)
{
    if (app_screen != SCREEN_OPEN)
        S.from = app_screen;
    app_screen = SCREEN_OPEN;
    open_list_start();
    S.ask = S.ask_t = S.help_t = 0;
    S.shown = 0;
}

/* A question: msg, and the same key again within 3 s does it (no autosave meanwhile: app_again) */
static void ask(uint8_t which, const char *msg)
{
    S.ask = which;
    S.ask_t = OPEN_AGAIN_FRAMES;
    app_again = OPEN_AGAIN_FRAMES;
    open_help(msg);
}

static void enter(uint8_t asked)
{
    if (!(app_link.pi_ok && app_link.have)) {
        open_help("NO PI");
        return;
    }
    if (rec(S.cur)[OLR_SEC] == OL_SEC_BAD) {
        open_help("BAD FILE");
        return;
    }
    if (SL_UNSAVED(&app_view) && asked != ASK_ENTER) {
        ask(ASK_ENTER, "ENTER AGAIN: LOSE CHANGES");
        return;
    }
    if (app_file(FJ_OPEN, S.cur) == FR_STARTED)
        app_screen = S.from;
}

/* DELETE: the row goes at once if the job starts (it says nothing when it ends); the entries after it in the folder
 * move up one (the list page is mapped again: app_file mapped the bank back into slot 7) */
static void del(uint8_t asked)
{
    uint8_t *p, *e, i;
    uint16_t dp, x;

    if (is_open(rec(S.cur))) {
        open_help("OPEN SONG");
        return;
    }
    if (asked != ASK_DEL) {
        ask(ASK_DEL, "DELETE AGAIN: GONE");
        return;
    }
    if (app_file(FJ_DELETE, S.cur) != FR_STARTED)
        return;
    dp = get16(rec(S.cur) + OLR_DIRPOS);
    p = page();
    S.n--;
    for (i = S.cur; i < S.n; i++)                /* (no library memmove: it would be resident) */
        set16(p + OL_IDX(i), get16(p + OL_IDX(i + 1)));
    for (i = 0; i < S.n; i++) {
        e = rec(i);
        x = get16(e + OLR_DIRPOS);
        if (x > dp)
            set16(e + OLR_DIRPOS, x - 1);
    }
    if (S.cur && S.cur >= S.n)
        S.cur--;
    S.dirty = 1;
}

uint8_t open_key(act_t a, uint8_t rep)
{
    uint8_t asked = S.ask, ready = S.n && S.st == OS_DONE;

    (void)rep;
    S.ask = 0;                                   /* any other key between: the question goes */
    S.ask_t = 0;
    switch (a.k) {
    case ACT_DIAL_PREV:                          /* UP, DOWN (they repeat), on a list read and sorted */
        if (ready && S.cur)
            S.cur--;
        S.dirty = 1;
        break;
    case ACT_DIAL_NEXT:
        if (ready && S.cur + 1 < S.n)
            S.cur++;
        S.dirty = 1;
        break;
    case ACT_SOUND:                              /* comma by name, full stop by date */
        S.sort = a.arg > 0;
        resort();
        S.dirty = 1;
        break;
    case ACT_REC:                                /* ENTER */
        if (ready)
            enter(asked);
        break;
    case ACT_CLEAR:                              /* DELETE (SR_DELTAP) */
        if (ready)
            del(asked);
        break;
    case ACT_HOME:                               /* BREAK: one level up, the SAVE layer (it keeps its own origin) */
        app_screen = SCREEN_SAVE;
        break;
    case ACT_PLAY:
    case ACT_UNDO:
    case ACT_REDO:
        return 0;
    default:
        break;                                   /* taken: nothing (the tempo keys, the dials, the rest) */
    }
    return 1;
}
