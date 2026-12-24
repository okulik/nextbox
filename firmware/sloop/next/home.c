/* SPDX-License-Identifier: GPL-3.0-only */
/* home: see home.h; the image is that of proto/sloop_page.h. No apostrophes in this file (z88dk pragma pre-pass).
 *
 * Each row of the screen is made whole in the line buffer (home_line: tiles and styles, spaces in PAL_WHITE unless
 * drawn) and written through row_diff, so only the cells whose tile or style changed are written. When anything
 * shown changes (a new image, the tab, the row, a message, the theme) every row is made again: the screens are small,
 * and the diff keeps the writes to what changed. The line, the text and the tiles are those of the page screens
 * (tiletext.h, also in pages.c, in another bank): the app font, its medium glyphs (the rows of a glyph each twice, two
 * tiles a character) for the tab line, and the big text on the 15 quadrant tiles. ABOUT has no big text: NEXTBOX is
 * the app font at 2 x on tiles of its own, beside the logo.
 *
 * zsdcc: the tables of this bank are reached through pointers and the strings go straight to the calls (a banked
 * address split into bytes is refused by z80asm, docs/next-memory.md); byte arithmetic is cast to uint8_t. */
/* The screen bank SB_HOME (screens.h): code and rodata, before the includes so the tables go there too. */
#ifdef __SDCC
#pragma codeseg BANK_34
#pragma constseg BANK_34
#endif
#include <stdint.h>
#include <string.h>
#include "home.h"
#include "scr.h"
#include "layout.h"
#include "applink.h"
#include "hold.h"                 /* the DEV MODE hold: hold_tick, the ring of hold_text (DELETE clears a track) */
#include "kbd.h"                  /* kbd_held, kbd_ticks: the hold knows when the key is let go */
#include "screens.h"              /* app_link, app_screen (cards.h) */
#include "theme.h"
#include "../proto/sloop_cmd.h"
#include "../proto/sloop_page.h"
#include "nextbox_logo.h"
#include "nb_release.h"           /* NB_VERSION_UC: the version on ABOUT (spec row 218) */
/* A palette write (logo_pal): the nextreg instructions on the Next (ZXN_NEXTREG with a constant, ZXN_NEXTREGA with a
 * value in a register); on the host the same writes into the host palette (tests/scr_host.c host_nr) */
#ifdef __SDCC
#define HM_NR(r, v)  ZXN_NEXTREG(r, v)
#define HM_NRA(r, v) ZXN_NEXTREGA(r, v)
#else
void host_nr(uint8_t reg, uint8_t val);
#define HM_NR(r, v)  host_nr(r, v)
#define HM_NRA(r, v) host_nr(r, v)
#endif
/* + t, t = 0..NB_LOGO_NT - 1: the different tiles of the logo, the last of the range (from nextbox_logo.h, so here
 * and in tests/test_home.c, not in home.h) */
#define HM_TLOGO  ((uint8_t)(256 - NB_LOGO_NT))

#define MSG_FRAMES 75             /* 1.5 s: a message over row 0 (pages.c) */

/* The ring of the DEV MODE hold, as the DELETE ring of hold.c (hold_text): the words, which say what the switch
 * does to USB audio (ON: the Pi port links to a development computer, so no USB sound card plays), then the fill
 * cells in brackets, HOLD_STEPS of them, a solid square (HOLD_CH_FULL) for each filled, a dash (HOLD_CH_TOGO) the
 * rest */
#define HM_USB_RING_LEN 59
#define HM_USB_TXT_BAR  45        /* the first fill cell of both */
static const char HM_USB_ON[HM_USB_RING_LEN + 1] = "DEV MODE ON: USB AUDIO OFF. REBOOT THE PI?  [-------------]";
static const char HM_USB_OFF[HM_USB_RING_LEN + 1] = "DEV MODE OFF: USB AUDIO ON. REBOOT THE PI?  [-------------]";
#define HM_IMG_MAX 600            /* home_img: the image of HOME is SLG_CARD(4), 584 bytes */
#define HM_TABS 4                 /* tabs on the tab line at most */
#define AB_RULE_Y 12              /* ABOUT: the rule between the project and SLOOP */
#define CH_K 75
#define CH_SLASH 47
#define CH_0 48

/* The variables of the screens: home_ram, in bank 34 (home_ram.asm), zero when the app starts. Only the code of
 * home.c reads them, with the bank mapped (main maps it before every call here). */
typedef struct {
    uint8_t ok;                   /* home_img holds a whole image of HOME: the keys act on it */
    uint8_t redo;                 /* the next draw is full: the styles, the tiles, every row */
    uint8_t dirty;                /* something shown changed: every row is made again */
    uint8_t tab, row;             /* the tab shown (its card), the row in use (its place) */
    uint8_t theme;                /* the theme of the styles loaded */
    uint8_t help_t;               /* frames the message of home_help stays */
    const char *help_msg, *status_msg;
    uint8_t x, pal;               /* where emit puts the next cell of the line, in which style */
    uint8_t ntall;                /* the characters of the tab line with a medium glyph, */
    uint8_t tch[HM_NTALL];        /* and which */
    uint8_t bare;                 /* the screen was drawn before an image: the next image draws in full */
    uint8_t tiles;                /* whose tiles are defined: 1 HOME, 2 ABOUT, 0 another screen (home_leave) */
    hold_t h;                     /* the DEV MODE hold (usb_key): 2 s held sends the step, let go cancels */
    int8_t hdir;                  /* its direction, from the press: 1 ON, -1 OFF */
} hm_t;
/* The image (home_img, where pg_fetch copies), the line being made (home_line: 80 cells of tile and style), the
 * seq of pg_fetch (home_seq, outside slot 6 as pg_fetch wants) and the ring of the DEV MODE hold shown over row 0
 * (home_ring, from HM_USB_RING): on the Next in the second page of bank 34, slot 7 (home_ram.asm). Only home.c
 * draws home_ring (home_help keeps the pointer for its own row 0), so it needs no resident copy. */
#ifdef __SDCC
#define HOME_RAM 42               /* the bytes of home_ram in home_ram.asm: at least sizeof (hm_t), checked here */
typedef char hm_fits[sizeof(hm_t) <= HOME_RAM ? 1 : -1];
extern hm_t home_ram;
extern uint8_t home_img[HM_IMG_MAX], home_line[2 * SCR_W], home_seq;
extern char home_ring[HM_USB_RING_LEN + 1];
#else
static hm_t home_ram;
static uint8_t home_img[HM_IMG_MAX], home_line[2 * SCR_W], home_seq;
static char home_ring[HM_USB_RING_LEN + 1];
#endif
#define S home_ram
#define L home_line

/* The DEV MODE hold (usb_key and below), called from home_tab_draw before their definitions */
static uint16_t hm_now(void);
static uint8_t usb_down(void);
static void usb_ring(uint8_t n);
static void usb_ring_off(void);
static void usb_send(void);

/* A line of ABOUT (row 176, as changed at O2: design B, FOR THE SPECTRUM NEXT dropped): its row, its column, its
 * style (AB_HI: names, PAL_G4; AB_AMB: the addresses, TH_TITLE; AB_DIM: Felucca and the keys, PAL_G3; the greys of
 * the mockup P_HI, P_AMB, P_DIM) and its text. The lines of the project one under the other beside the logo, under
 * NEXTBOX; those of SLOOP under the rule, Felucca after a blank row. */
#define AB_HI  0
#define AB_AMB 1
#define AB_DIM 2
#define AB_N   8
#define AB_VER_Y 10               /* VERSION and the version of this build (nb_release.h), cut at AB_VER_N characters */
#define AB_VER_N 40
typedef struct { uint8_t y, x, role; const char *s; } ab_line_t;
static const ab_line_t AB_LINES[AB_N] = {
    { 6, AB_NAME_X, AB_HI, "BY OREST KULIK" },
    { 7, AB_NAME_X, AB_AMB, "NEXTBOX.NISDOM.COM" },
    { 8, AB_NAME_X, AB_HI, "GPL-3.0, NO WARRANTY" },
    { AB_VER_Y, AB_NAME_X, AB_DIM, "VERSION " NB_VERSION_UC },
    { 14, AB_TEXT_X, AB_HI, "BASED ON SLOOP FOR THE M-VAVE FM-1 BY ISOD89" },
    { 15, AB_TEXT_X, AB_AMB, "GITHUB.COM/ISOD89/SLOOP-FM1" },
    { 17, AB_TEXT_X, AB_DIM, "SLOOP IS BASED ON FELUCCA BY LEO KUROSHITA, HUGELTON INSTRUMENTS" },
    { AB_BACK_Y, AB_TEXT_X, AB_DIM, "1 OR BREAK BACK" },
};
/* The tiles of ABOUT fit the range: NEXTBOX from HM_TNAME, then the logo to tile 255 */
typedef char ab_tiles_fit[HM_TNAME + 4 * AB_NAME_NT <= 256 - NB_LOGO_NT ? 1 : -1];

/* The tables of the bank, through functions (a banked address kept in a local may be split into bytes) */
static const ab_line_t *ab_lines(void)
{
    return AB_LINES;
}

static const uint8_t *logo_tiles(void)
{
    return NB_LOGO_TILES;
}

static const uint16_t *logo_rgb(void)
{
    return NB_LOGO_RGB;
}

static const uint8_t *logo_map(void)
{
    return NB_LOGO_MAP;
}

/* The line, the text and the tile definitions (tiletext.h, the same source as pages.c): the medium glyphs those of
 * the title, tall_of */
static uint8_t tall_of(uint8_t c);
#define TT_QUAD HM_TQUAD
#define TT_TALL(c) tall_of((uint8_t)((c) + 32))
#include "tiletext.h"

/* The line onto row y */
static void put(uint8_t y)
{
    row_diff(0, y, L, SCR_W);
}

/* ---- the image ---- */

static const uint8_t *card(uint8_t c)
{
    return home_img + SLG_CARD(c);
}

/* Place i of the tab shown */
static const uint8_t *val(uint8_t i)
{
    return card(S.tab) + SLG_C_VAL(i);
}

/* 1 when home_img holds an image of HOME with a tab line */
static uint8_t valid(void)
{
    uint8_t n = home_img[SLG_H_NCARDS];

    return home_img[SLG_H_VER] == SLG_VER && home_img[SLG_H_BTN] == SLG_B_HOME && n && n <= HM_TABS;
}

/* 1 when place i of the tab shown is a row: one of its first HM_ROWS places, not empty */
static uint8_t is_row(uint8_t i)
{
    return S.ok && i < HM_ROWS && i < card(S.tab)[SLG_C_NVALS] && !(val(i)[SLG_V_FLAGS] & SLG_VF_EMPTY);
}

/* The row in use: the next row from it by d (1, -1), round; with d 0 the row itself if it is one, else the first */
static void pick(int8_t d)
{
    uint8_t k, i = S.row;

    if (!d && is_row(i))
        return;
    if (!d)
        i = HM_ROWS - 1;
    for (k = 0; k < HM_ROWS; k++) {
        i = (uint8_t)((uint8_t)(i + (d < 0 ? HM_ROWS - 1 : 1)) % HM_ROWS);
        if (is_row(i)) {
            S.row = i;
            return;
        }
    }
    S.row = 0;
}

/* The top tile of the medium glyph of character c (its pair), 0 none */
static uint8_t tall_of(uint8_t c)
{
    uint8_t k;

    for (k = 0; k < S.ntall; k++)
        if (S.tch[k] == c)
            return (uint8_t)(HM_TTALL + 2 * k);
    return 0;
}

/* ---- the rows ---- */

/* Row 0: the message, or the title (HOME and, with an image, the tab and its number on the right, or ABOUT) */
static void bar(uint8_t about)
{
    const uint8_t *t;
    uint8_t n, b[4];

    if (S.help_t || S.status_msg) {
        pen(1, PAL_WHITE);
        str(S.help_t ? S.help_msg : S.status_msg, SCR_W - 1);
        return;
    }
    pen(HM_TITLE_X, PAL_G4);
    if (about) {
        str("ABOUT", 5);
        return;
    }
    str("HOME", 4);
    if (!S.ok)
        return;
    t = card(S.tab) + SLG_C_TITLE;
    n = flen(t, SLG_TITLE_LEN);
    pen((uint8_t)(SCR_W - 5 - n), TH_LABEL(S.theme));
    text(t, n, SC_S, 0);
    b[0] = CH_SPACE;
    b[1] = (uint8_t)(CH_1 + S.tab);
    b[2] = CH_SLASH;
    b[3] = (uint8_t)(CH_0 + home_img[SLG_H_NCARDS]);
    text(b, 4, SC_S, 0);
}

/* The rule, across cells x0 .. x1 - 1 */
static void rule(uint8_t x0, uint8_t x1)
{
    for (; x0 < x1; x0++)
        L[2 * x0] = TL_RULE;
}

/* Row r (0 top, 1 bottom) of the tab line: the titles of the cards in the medium text, the tab shown white on G1 with
 * a cell of it each side, the others dim */
static void tabs(uint8_t r)
{
    const uint8_t *t;
    uint8_t c, n, x = HM_TAB_X, cur;

    for (c = 0; S.ok && c < home_img[SLG_H_NCARDS]; c++) {
        t = card(c) + SLG_C_TITLE;
        n = flen(t, SLG_TITLE_LEN);
        cur = c == S.tab;
        pen((uint8_t)(x - cur), cur ? PAL_MSG : PAL_G3);
        if (cur)
            emit(0);
        text(t, n, SC_M, r);
        if (cur)
            emit(0);
        x = (uint8_t)(x + n + HM_TAB_GAP);
    }
}

/* Row r (0 .. HM_FRAME_H - 1 from the top of its frame) of row i of the tab: the white frame of the row in use, the
 * knob bar (white there), K1..K4 in the knob colour and the name on the label row (white there, else the label
 * style), the value in the big text under it (white there, else G4) */
static void item(uint8_t i, uint8_t r)
{
    const uint8_t *v = val(i);
    uint8_t cur = i == S.row, last = r == HM_FRAME_H - 1;

    if (!r || last) {
        if (!cur)
            return;
        pen(0, PAL_WHITE);
        emit(last ? TL_FRAME_BL : TL_FRAME_TL);
        while (S.x < HM_FRAME_X1)
            emit(last ? TL_FRAME_B : TL_FRAME_T);
        emit(last ? TL_FRAME_BR : TL_FRAME_TR);
        return;
    }
    if (cur) {
        pen(0, PAL_WHITE);
        emit(TL_FRAME_L);
        pen(HM_FRAME_X1, PAL_WHITE);
        emit(TL_FRAME_R);
    }
    pen(HM_BAR_X, cur ? PAL_WHITE : PAL_T(i));
    emit(HM_TBAR);
    if (r == 1) {
        pen(HM_K_X, PAL_T(i));
        emit(CH_K - 32);
        emit((uint8_t)(CH_1 - 32 + i));
        pen(HM_NAME_X, cur ? PAL_WHITE : TH_LABEL(S.theme));
        text(v + SLG_V_LABEL, flen(v + SLG_V_LABEL, SLG_LABEL_LEN), SC_S, 0);
    } else if (r > HM_VAL_DY) {
        pen(HM_K_X, cur ? PAL_WHITE : PAL_G4);
        text(v + SLG_V_TEXT, flen(v + SLG_V_TEXT, SLG_TEXT_LEN), SC_B, (uint8_t)(r - 1 - HM_VAL_DY));
    }
}

/* Row y of HOME, into the line */
static void home_row(uint8_t y)
{
    uint8_t i, r, top;

    blank(0, SCR_W);
    if (y == LC_BAR_Y) {
        bar(0);
    } else if (y == LC_RULE_Y) {
        rule(0, SCR_W);
    } else if ((uint8_t)(y - HM_TAB_Y) < 2) {
        tabs((uint8_t)(y - HM_TAB_Y));
    } else if (y == HM_HELP_Y) {
        pen(1, PAL_G3);
        str("; \" TAB   UP DOWN PICK   LEFT RIGHT SET", SCR_W - 1);
    } else if (y == HM_HELP_Y + 2) {
        pen(1, PAL_G3);
        str("0 OK   1 OR BREAK CLOSE", SCR_W - 1);
    } else {
        /* the frames one under the other: top, the first row of each (zsdcc got y - HM_ROW_Y(i) + 1 wrong in the
         * loop, its sign and its constant, so the top moves on by HM_FRAME_H instead) */
        for (i = 0, top = HM_ROW_Y(0) - 1; i < HM_ROWS; i++, top = (uint8_t)(top + HM_FRAME_H)) {
            r = (uint8_t)(y - top);
            if (r < HM_FRAME_H && is_row(i))
                item(i, r);
        }
    }
}

/* Row r (0 top, 1 bottom) of s at 2 x, at the pen: each letter the tiles of the first letter of s like it (def_name) */
static void name_row(const char *s, uint8_t r)
{
    uint8_t i, j, t;

    for (i = 0; s[i]; i++) {
        for (j = 0; s[j] != s[i]; j++)
            ;
        t = (uint8_t)(HM_TNAME + 4 * j + 2 * r);
        emit(t);
        emit((uint8_t)(t + 1));
    }
}

/* Row y of ABOUT, into the line: the logo, NEXTBOX and the lines of row 176 beside it, the rule, the lines under it */
static void about_row(uint8_t y)
{
    const ab_line_t *p = ab_lines();
    const uint8_t *m;
    uint8_t i, r = (uint8_t)(y - AB_LOGO_Y);

    blank(0, SCR_W);
    if (y == LC_BAR_Y) {
        bar(1);
    } else if (y == LC_RULE_Y) {
        rule(0, SCR_W);
    } else if (y == AB_RULE_Y) {
        rule(AB_TEXT_X, SCR_W - AB_TEXT_X);
    } else {
        if (r < NB_LOGO_H) {
            m = logo_map() + NB_LOGO_W * r;
            pen(AB_LOGO_X, HM_LOGO_PAL);
            for (i = 0; i < NB_LOGO_W; i++)
                emit((uint8_t)(HM_TLOGO + m[i]));
        }
        if ((uint8_t)(y - AB_NAME_Y) < 2) {
            pen(AB_NAME_X, PAL_WHITE);
            name_row("NEXTBOX", (uint8_t)(y - AB_NAME_Y));
        }
        for (i = 0; i < AB_N; i++, p++)
            if (p->y == y) {
                pen(p->x, p->role == AB_HI ? PAL_G4 : p->role == AB_AMB ? TH_TITLE(S.theme) : PAL_G3);
                str(p->s, y == AB_VER_Y ? AB_VER_N : SCR_W - 1);   /* text cuts it at the edge */
            }
    }
}

/* ---- the screens ---- */

/* The four tiles t .. t + 3 as the glyph of ch at 2 x: each pixel of the app font doubled across and down (top left,
 * top right, bottom left, bottom right), ink on 0 */
static void def_big(uint8_t t, uint8_t ch)
{
    const uint8_t *g = scr_font8(ch);
    uint8_t r[8], h, i, b, k, d;

    for (h = 0; h < 2; h++, t++) {
        for (i = 0; i < 8; i++) {
            b = h ? (uint8_t)(g[i] << 4) : g[i];
            for (d = 0, k = 0; k < 4; k++, b = (uint8_t)(b << 1))
                d = (uint8_t)((uint8_t)(d << 2) | ((b & 0x80) ? 3 : 0));
            r[i] = d;
        }
        def_rows(t, r, ART_INK, 1);
        def_rows((uint8_t)(t + 2), r + 4, ART_INK, 1);
    }
}

/* The letters of s at 2 x: the first of each kind k at its place in s, from HM_TNAME + 4 k (name_row) */
static void def_name(const char *s)
{
    uint8_t i, j;

    for (i = 0; s[i]; i++) {
        for (j = 0; s[j] != s[i]; j++)
            ;
        if (j == i)
            def_big((uint8_t)(HM_TNAME + 4 * i), (uint8_t)s[i]);
    }
}

/* The tiles of HOME and ABOUT come in two parts. The shared part (from HM_TNAME, which is HM_TQUAD + 1, up to
 * hm_shared) is where the two differ: the quadrants and the medium glyphs of HOME, NEXTBOX of ABOUT. The other part
 * (the knob bar; the logo) neither uses. On a switch between the two (row 174) the shared part waits until no cell
 * shows a tile of it (home_tab_draw). */
static uint8_t hm_shared(uint8_t about)
{
    return about ? (uint8_t)(HM_TNAME + 4 * AB_NAME_NT) : (uint8_t)(HM_TTALL + 2 * HM_NTALL);
}

/* S.tch through a function: zsdcc split its banked address into bytes in def_own, which z80asm refuses */
static uint8_t *tch(void)
{
    return S.tch;
}

/* The other part. ABOUT: the different tiles of the logo. HOME: the knob bar, and which characters of the tab line
 * (of the image, when there is one) have a medium glyph (tall_of) */
static void def_own(uint8_t about)
{
    const uint8_t *t;
    uint8_t r[8], c, n, k;

    if (about) {
        t = logo_tiles();
        for (c = 0; c < NB_LOGO_NT; c++, t += 32)
            memcpy(scr_tiledef((uint8_t)(HM_TLOGO + c)), t, 32);
        return;
    }
    memset(r, 0x3C, sizeof r);
    def_rows(HM_TBAR, r, ART_INK, 0);
    S.ntall = 0;
    for (c = 0; S.ok && c < home_img[SLG_H_NCARDS]; c++) {
        t = card(c) + SLG_C_TITLE;
        for (n = flen(t, SLG_TITLE_LEN); n; n--, t++) {
            k = *t;
            if (k > 32 && k < 128 && !tall_of(k) && S.ntall < HM_NTALL)
                tch()[S.ntall++] = k;
        }
    }
}

/* The shared part. ABOUT: NEXTBOX at 2 x. HOME: the quadrants (q = 1..15), the medium glyphs of def_own */
static void def_shared(uint8_t about)
{
    uint8_t r[8], q, i;

    if (about) {
        def_name("NEXTBOX");
        return;
    }
    for (q = 1; q < 16; q++) {
        for (i = 0; i < 8; i++)
            r[i] = (uint8_t)(((q & (i < 4 ? 8 : 2)) ? 0xF0 : 0) | ((q & (i < 4 ? 4 : 1)) ? 0x0F : 0));
        def_rows((uint8_t)(HM_TQUAD + q), r, ART_INK, 0);
    }
    for (i = 0; i < S.ntall; i++) {
        q = (uint8_t)(HM_TTALL + 2 * i);
        def_rows(q, scr_font8(S.tch[i]), ART_INK, 1);
        def_rows((uint8_t)(q + 1), scr_font8(S.tch[i]) + 4, ART_INK, 1);
    }
}

/* The cells of the line with a tile of the shared part below hi as spaces: 1 when there was one */
static uint8_t hide(uint8_t hi)
{
    uint8_t *d = L, x, n = 0;

    for (x = 0; x < SCR_W; x++, d += 2)
        if (*d >= HM_TNAME && *d < hi) {
            d[0] = 0;
            d[1] = PAL_WHITE;
            n = 1;
        }
    return n;
}

/* The colours of the logo into the style it is drawn in (HM_LOGO_PAL), after the styles of the theme */
static void logo_pal(void)
{
    const uint16_t *c = logo_rgb();
    uint8_t i;

    HM_NR(0x43, 0x30);            /* the first tilemap palette, auto-increment (scr.c PAL_CTRL_TM1) */
    HM_NRA(0x40, (uint8_t)(HM_LOGO_PAL << 4));
    for (i = 0; i < NB_LOGO_NCOL; i++, c++) {
        HM_NRA(0x44, (uint8_t)(*c >> 1));
        HM_NRA(0x44, (uint8_t)(*c & 1));
    }
}

/* The next draw waits for a new image of HOME, read from scratch */
static void hm_wait(void)
{
    S.ok = 0;
    home_seq = 0;
}

/* A new image into home_img (pg_fetch): S.ok, the tab and the row kept on what it has */
static void fetch(void)
{
    uint8_t y = home_img[SLG_H_VER], got;

    home_img[SLG_H_VER] = 0;      /* a copy writes it: so a copy that tore is told from none */
    got = pg_fetch(home_img, HM_IMG_MAX, &home_seq);
    if (!got && !home_img[SLG_H_VER]) {
        home_img[SLG_H_VER] = y;
        return;
    }
    S.ok = got && valid();
    if (!S.ok)
        return;
    if (S.bare) {
        S.bare = 0;
        S.redo = 1;               /* the tab line and its glyphs were not drawn: in full */
    }
    if (S.tab >= home_img[SLG_H_NCARDS])
        S.tab = 0;
    pick(0);
    S.dirty = 1;
}

void home_open(void)
{
    if (app_screen == SCREEN_HOME)
        return;
    if (app_screen != SCREEN_ABOUT) {
        S.tab = S.row = 0;
        S.help_t = 0;
        memset(&S.h, 0, sizeof S.h);
    }
    hm_wait();
    app_screen = SCREEN_HOME;
}

/* Row y of the screen shown, into the line */
static void make_row(uint8_t about, uint8_t y)
{
    if (about)
        about_row(y);
    else
        home_row(y);
}

void home_tab_draw(const sl_view_t *v, sl_diff_t diff, uint8_t full)
{
    uint8_t about = app_screen == SCREEN_ABOUT, t = v ? v->theme : TH_MONO, y, sw = 0, hi = hm_shared(about);
    uint8_t late[SCR_H / 8];

    (void)diff;
    if (!about)
        fetch();
    if (full)
        S.redo = 1;
    if (S.help_t && !--S.help_t) {
        S.help_msg = 0;
        S.dirty = 1;
    }
    if (S.h.stage) {
        /* the DEV MODE hold, once a frame (hold.h: a call per key change and at least one a frame) */
        uint8_t e = hold_tick(&S.h, usb_down(), hm_now());
        if (e == HOLD_DONE) {
            usb_send();
            usb_ring_off();
        } else if (HOLD_IS_FILL(e)) {
            usb_ring(e & 15);                     /* the ring fills */
        } else if (e == HOLD_CANCEL || e == HOLD_TAP_UP) {
            usb_ring_off();                       /* let go before 2 s: nothing sent */
        }
    }
    if (!about && !S.ok && S.tiles == 1 && (!S.bare || (!S.redo && !S.dirty)))
        return;                   /* the screen drawn stays until the next image of HOME */
    if (t != S.theme)
        S.redo = 1;
    if (S.redo) {
        S.redo = 0;
        S.theme = t;
        theme_styles(t);
        sw = S.tiles && S.tiles != (uint8_t)(about + 1);   /* the other one shown, its shared part in use */
        S.tiles = (uint8_t)(about + 1);
        S.bare = (uint8_t)(!about && !S.ok);
        def_own(about);
        if (about)
            logo_pal();
        if (!sw)
            def_shared(about);
        S.dirty = 1;
    }
    if (!S.dirty)
        return;
    S.dirty = 0;
    /* On a switch every row goes first with the cells of the shared part as spaces, so no cell of the screen before
     * shows a tile of it; then the shared part is defined and those rows made again (row 174: no wrong glyph). */
    memset(late, 0, sizeof late);
    for (y = 0; y < SCR_H; y++) {
        make_row(about, y);
        if (sw && hide(hi))
            late[y >> 3] |= (uint8_t)(1 << (y & 7));
        put(y);
    }
    if (!sw)
        return;
    def_shared(about);
    for (y = 0; y < SCR_H; y++)
        if (late[y >> 3] & (uint8_t)(1 << (y & 7))) {
            make_row(about, y);
            put(y);
        }
}

/* kbd_ticks whole (the ISR may move it between its two bytes), as launch.c l_ticks */
static uint16_t hm_now(void)
{
    uint16_t t;

    do
        t = kbd_ticks;
    while (t != kbd_ticks);
    return t;
}

/* 1 when a step key (LEFT, RIGHT, 0) is held now: the DEV MODE hold continues while one is (kbd.h kbd_held) */
static uint8_t usb_down(void)
{
    return (uint8_t)(((kbd_held(KC_RIGHT >> 3) >> (KC_RIGHT & 7)) & 1)
                   | ((kbd_held(KC_LEFT >> 3) >> (KC_LEFT & 7)) & 1)
                   | ((kbd_held(KC_0 >> 3) >> (KC_0 & 7)) & 1));
}

/* The ring of the direction held with n cells filled, shown over row 0 (home_help refreshes its time on every
 * fill) */
static void usb_ring(uint8_t n)
{
    uint8_t i;

    memcpy(home_ring, S.hdir > 0 ? HM_USB_ON : HM_USB_OFF, HM_USB_RING_LEN + 1);
    for (i = 0; i < n && i < HOLD_STEPS; i++)
        home_ring[HM_USB_TXT_BAR + i] = HOLD_CH_FULL;
    home_help(home_ring);
}

static void usb_ring_off(void)
{
    S.help_t = 0;
    S.help_msg = 0;
    S.dirty = 1;
}

/* HOLD_DONE (2 s held): the step goes out in the direction of the press, and the flip is marked (applink.h): the
 * Pi reboots to apply the new port role, and the launch begins again on its own once the Pi is back (launch.c
 * launch_bg); ENTER still retries by hand */
static void usb_send(void)
{
    uint8_t a[5];

    a[0] = SLG_B_HOME;
    a[1] = (uint8_t)(4 * S.tab + S.row);
    a[2] = S.hdir > 0 ? 1 : 0xFF;
    a[3] = a[4] = 0;
    if (app_link.send(SLC_PAGE, a)) {
        app_link.usb_flip = 1;
        app_link.flip_at = 0;
    }
}

/* LEFT, RIGHT, 0 on the DEV MODE row: hold to confirm, as DELETE clears a track (hold.h). The press picks the
 * direction (LEFT OFF, RIGHT or 0 ON) and starts the ring over row 0, which says what the switch does to USB audio;
 * 2 s held (HOLD_DONE) sends the step, let go earlier cancels. A press toward the value shown already does nothing
 * (and cancels a running hold). A fresh press while holding starts the hold again; a repeat never starts or
 * restarts one (a running hold is driven by the frame tick of home_tab_draw, a canceled one stays canceled until a
 * fresh press). 1 when the key was the hold key, 0 when the row is not DEV MODE (the caller steps it as usual) */
static uint8_t usb_key(act_t a, uint8_t rep)
{
    int8_t dir;

    if (!is_row(S.row) || (uint8_t)(4 * S.tab + S.row) != SLG_HOME_USB)
        return 0;                             /* (the emulator sends no DEV MODE row: is_row) */
    if (rep)
        return 1;                             /* a repeat: never a press of the hold */
    dir = a.k == ACT_DIAL_CHANGE && (int8_t)a.arg < 0 ? -1 : 1;
    memset(&S.h, 0, sizeof S.h);              /* a fresh press while holding: the hold starts again, or goes */
    if ((val(S.row)[SLG_V_TEXT + 1] == 'N') == (dir > 0)) {   /* ON shown and ON pressed, or OFF and OFF */
        usb_ring_off();
        return 1;
    }
    S.hdir = dir;
    hold_tick(&S.h, 1, hm_now());             /* the press: HOLD_TAP, the ring appears empty */
    usb_ring(0);
    return 1;
}

/* LEFT, RIGHT, 0: one step of the row in use (SLC_PAGE, the sign), not on an action, not the DEV MODE row (usb_key
 * holds that one) */
static void step(int8_t n)
{
    uint8_t a[5];

    if (!S.ok || !n || !is_row(S.row) || (val(S.row)[SLG_V_FLAGS] & SLG_VF_ACTION))
        return;
    a[0] = SLG_B_HOME;
    a[1] = (uint8_t)(4 * S.tab + S.row);
    a[2] = n > 0 ? 1 : 0xFF;
    a[3] = a[4] = 0;
    app_link.send(SLC_PAGE, a);
}

uint8_t home_tab_key(act_t a, uint8_t rep)
{
    uint8_t n = home_img[SLG_H_NCARDS];

    if (app_screen == SCREEN_ABOUT) {
        switch (a.k) {
        case ACT_OCT_DN:
        case ACT_HOME:
            hm_wait();            /* back to the tab of ABOUT, SYSTEM */
            app_screen = SCREEN_HOME;
            return 1;
        case ACT_TEMPO:           /* the keys of HOME do nothing here: for main they would change the tempo, the */
        case ACT_DIAL_PREV:       /* dials of TRACKS or the octave, unseen */
        case ACT_DIAL_NEXT:
        case ACT_DIAL_CHANGE:
        case ACT_OCT_UP:
            return 1;
        default:
            return 0;
        }
    }
    if (S.h.stage && a.k != ACT_DIAL_CHANGE && a.k != ACT_OCT_UP) {
        /* any key but a step key cancels the DEV MODE hold, and then does its own job (cards.c go_key) */
        hold_tick(&S.h, 0, hm_now());
        usb_ring_off();
    }
    switch (a.k) {
    case ACT_OCT_DN:
    case ACT_HOME:
        app_screen = SCREEN_TRACKS;
        return 1;
    case ACT_TEMPO:
        if (S.ok) {
            S.tab = (uint8_t)((uint8_t)(S.tab + (a.arg < 0 ? n - 1 : 1)) % n);
            S.row = 0;
            pick(0);
            S.dirty = 1;
        }
        return 1;
    case ACT_DIAL_PREV:
    case ACT_DIAL_NEXT:
        if (S.ok) {
            pick(a.k == ACT_DIAL_NEXT ? 1 : -1);
            S.dirty = 1;
        }
        return 1;
    case ACT_DIAL_CHANGE:
        if (!usb_key(a, rep))
            step(a.arg);
        return 1;
    case ACT_OCT_UP:
        if (S.ok && is_row(S.row) && (val(S.row)[SLG_V_FLAGS] & SLG_VF_ACTION))
            app_screen = SCREEN_ABOUT;
        else if (!usb_key(a, rep))
            step(1);
        return 1;
    default:
        return 0;
    }
}

void home_help(const char *msg)
{
    S.help_msg = msg;
    S.help_t = msg ? MSG_FRAMES : 0;
    S.dirty = 1;
}

void home_status(const char *msg)
{
    S.status_msg = msg;
    S.dirty = 1;
}

void home_leave(void)
{
    memset(&S.h, 0, sizeof S.h);  /* leaving HOME cancels the DEV MODE hold */
    if (app_screen != SCREEN_HOME && app_screen != SCREEN_ABOUT)
        S.tiles = 0;              /* another screen defines its own tiles over these */
    if (!TH_SCREEN(app_screen))
        scr_styles(scr_styles_m2);
}
