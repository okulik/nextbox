/* SPDX-License-Identifier: GPL-3.0-only */
/* home: see home.h; the image is that of proto/sloop_page.h. No apostrophes in this file (z88dk pragma pre-pass).
 *
 * Each row of the screen is made whole in the line buffer (home_line: tiles and styles, spaces in PAL_WHITE unless
 * drawn) and written through row_diff, so only the cells whose tile or style changed are written. When anything
 * shown changes (a new image, the tab, the row, a message, the theme) every row is made again: the screens are small,
 * and the diff keeps the writes to what changed. The text and the tiles are those of the page screens (pages.c, in
 * another bank): the app font, its medium glyphs (the rows of a glyph each twice, two tiles a character) for the tab
 * line, and the big text on the 15 quadrant tiles; row_diff and def_rows are the assembly of pages.c.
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
#include "screens.h"              /* app_link, app_screen (cards.h) */
#include "theme.h"
#include "../proto/sloop_cmd.h"
#include "../proto/sloop_page.h"
#include "nextbox_logo.h"

#define SC_S 0                    /* small: the app font, 1 x 1 cells a character */
#define SC_M 1                    /* medium: the app font twice as tall, 1 x 2 */
#define SC_B 2                    /* big: unscii at 4 x on the quadrant tiles, 4 x 4 */
#define MSG_FRAMES 75             /* 1.5 s: a message over row 0 (pages.c) */
#define HM_IMG_MAX 600            /* home_img: the image of HOME is SLG_CARD(4), 584 bytes */
#define HM_TABS 4                 /* tabs on the tab line at most */
#define AB_RULE_Y 16              /* ABOUT: the rule between the project and SLOOP */
#define CH_K 75
#define CH_SLASH 47
#define CH_0 48

/* The variables of the screens: home_ram, in bank 34 (home_ram.asm), zero when the app starts. Only the code of
 * home.c reads them, with the bank mapped (main maps it before every call here). */
typedef struct {
    uint8_t ok;                   /* home_img holds a whole image of HOME */
    uint8_t shown;                /* HOME is drawn from it: the keys act */
    uint8_t redo;                 /* the next draw is full: the styles, the tiles, every row */
    uint8_t dirty;                /* something shown changed: every row is made again */
    uint8_t tab, row;             /* the tab shown (its card), the row in use (its place) */
    uint8_t theme;                /* the theme of the styles loaded */
    uint8_t help_t;               /* frames the message of home_help stays */
    const char *help_msg, *status_msg;
    uint8_t x, pal;               /* where emit puts the next cell of the line, in which style */
    uint8_t ntall;                /* the characters of the tab line with a medium glyph, */
    uint8_t tch[HM_NTALL];        /* and which */
} hm_t;
/* The image (home_img, where pg_fetch copies), the line being made (home_line: 80 cells of tile and style) and the
 * seq of pg_fetch (home_seq, outside slot 6 as pg_fetch wants): on the Next in the second page of bank 34, slot 7
 * (home_ram.asm). */
#ifdef __SDCC
#define HOME_RAM 40               /* the bytes of home_ram in home_ram.asm: at least sizeof (hm_t), checked here */
typedef char hm_fits[sizeof(hm_t) <= HOME_RAM ? 1 : -1];
extern hm_t home_ram;
extern uint8_t home_img[HM_IMG_MAX], home_line[2 * SCR_W], home_seq;
#else
static hm_t home_ram;
static uint8_t home_img[HM_IMG_MAX], home_line[2 * SCR_W], home_seq;
#endif
#define S home_ram
#define L home_line

/* A line of ABOUT (row 176): its row, its style (AB_HI: names, PAL_G4; AB_AMB: the addresses and the platform,
 * TH_TITLE; AB_DIM: Felucca and the keys, PAL_G3; the greys of the mockup P_HI, P_AMB, P_DIM) and its text */
#define AB_HI  0
#define AB_AMB 1
#define AB_DIM 2
#define AB_N   8
typedef struct { uint8_t y, role; const char *s; } ab_line_t;
static const ab_line_t AB_LINES[AB_N] = {
    { 8, AB_AMB, "FOR THE SPECTRUM NEXT" },
    { 10, AB_HI, "BY OREST KULIK" },
    { 12, AB_AMB, "GITHUB.COM/OKULIK/NEXTBOX" },
    { 14, AB_HI, "GPL-3.0, NO WARRANTY" },
    { 18, AB_HI, "BASED ON SLOOP FOR THE M-VAVE FM-1 BY ISOD89" },
    { 20, AB_AMB, "GITHUB.COM/ISOD89/SLOOP-FM1" },
    { 22, AB_DIM, "SLOOP IS BASED ON FELUCCA BY LEO KUROSHITA, HUGELTON INSTRUMENTS" },
    { AB_BACK_Y, AB_DIM, "1 OR BREAK BACK" },
};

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

/* ---- the line ---- */

static void pen(uint8_t x, uint8_t pal)
{
    S.x = x;
    S.pal = pal;
}

/* A cell at the pen, which moves on */
static void emit(uint8_t tile)
{
    uint8_t *d;

    if (S.x < SCR_W) {
        d = L + 2 * S.x;
        d[0] = tile;
        d[1] = S.pal;
    }
    S.x++;
}

/* Cells x .. x + w - 1 of the line: spaces in PAL_WHITE */
static void blank(uint8_t x, uint8_t w)
{
    uint8_t *d = L + 2 * x;

    for (; w; w--) {
        *d++ = 0;
        *d++ = PAL_WHITE;
    }
}

/* n cells from (x, y) across, cell i tile c[2i] in text style c[2i + 1], each written only if it differs from what
 * it shows: pages.c row_diff (the labels renamed: each bank has its own copy) */
#ifdef __SDCC
static void row_diff(uint8_t x, uint8_t y, const uint8_t *c, uint8_t n) __naked
{
    (void)x;
    (void)y;
    (void)c;
    (void)n;
    __asm
    ld hl, 6
    add hl, sp
    ld b, (hl)                ; n
    dec hl
    ld d, (hl)
    dec hl
    ld e, (hl)                ; de = c
    dec hl
    ld a, (hl)                ; y
    dec hl
    ld c, (hl)                ; x
    push de
    ld l, a
    ld h, 0
    add hl, hl
    add hl, hl
    add hl, hl
    add hl, hl
    ld e, l
    ld d, h
    add hl, hl
    add hl, hl
    add hl, de
    ld e, c
    ld d, 0
    add hl, de
    add hl, hl
    ld a, h
    add a, 0x40
    ld h, a                   ; hl = the cell of (x, y)
    pop de
    ld a, b
    or a
    ret z
hmrd_loop:
    ld a, (de)
    cp (hl)
    jr z, hmrd_t
    ld (hl), a
hmrd_t:
    inc hl
    inc de
    ld a, (de)
    add a, a
    add a, a
    add a, a
    add a, a
    cp (hl)
    jr z, hmrd_a
    ld (hl), a
hmrd_a:
    inc hl
    inc de
    djnz hmrd_loop
    ret
    __endasm;
}
#else
#define row_diff scr_row_diff     /* the host screen (tests/scr_host.h) */
void scr_row_diff(uint8_t x, uint8_t y, const uint8_t *c, uint8_t n);
#endif

/* The line onto row y */
static void put(uint8_t y)
{
    row_diff(0, y, L, SCR_W);
}

/* ---- the tiles ---- */

/* Tile t from 8 bit rows r (MSB left), colour index c on 0; twice: from 4 rows, each twice (half a medium glyph).
 * pages.c def_rows (the labels renamed). */
#ifdef __SDCC
static void def_rows(uint8_t t, const uint8_t *r, uint8_t c, uint8_t twice) __naked
{
    (void)t;
    (void)r;
    (void)c;
    (void)twice;
    __asm
    ld hl, 6
    add hl, sp
    ld a, (hl)
    or a
    ld a, 0xFF                ; a bit a row, rotated: 1, the next source row after it
    jr z, hmdr_once
    ld a, 0x55
hmdr_once:
    push af
    ld hl, 4
    add hl, sp
    ld a, (hl)
    push af
    inc sp
    call _scr_tiledef         ; hl = the definition of t
    inc sp
    push hl
    ld hl, 7
    add hl, sp
    ld e, (hl)
    inc hl
    ld d, (hl)                ; de = r
    inc hl
    ld c, (hl)                ; c = the colour, right pixel
    ld a, c
    add a, a
    add a, a
    add a, a
    add a, a
    ld b, a                   ; b = the colour, left pixel
    pop hl
    ld a, 8
hmdr_row:
    push af
    ld a, (de)
    push de
    ld d, a
    ld e, 4
hmdr_pair:
    xor a
    sla d
    jr nc, hmdr_l
    or b
hmdr_l:
    sla d
    jr nc, hmdr_r
    or c
hmdr_r:
    ld (hl), a
    inc hl
    dec e
    jr nz, hmdr_pair
    pop de
    pop af                    ; a = the rows left
    ex (sp), hl               ; h = the row pattern
    rlc h
    ex (sp), hl
    jr nc, hmdr_same
    inc de
hmdr_same:
    dec a
    jr nz, hmdr_row
    pop af
    ret
    __endasm;
}
#else
static void def_rows(uint8_t t, const uint8_t *r, uint8_t c, uint8_t twice)
{
    uint8_t *d = scr_tiledef(t), i, k, b;

    for (i = 0; i < 8; i++)
        for (b = r[twice ? i >> 1 : i], k = 0; k < 4; k++, b = (uint8_t)(b << 2))
            *d++ = (uint8_t)(((b & 0x80) ? c << 4 : 0) | ((b & 0x40) ? c : 0));
}
#endif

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

/* The length of the text in a field of n bytes (NUL padded, no NUL when full) */
static uint8_t flen(const uint8_t *s, uint8_t n)
{
    uint8_t i = 0;

    while (i < n && s[i])
        i++;
    return i;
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
    return i < HM_ROWS && i < card(S.tab)[SLG_C_NVALS] && !(val(i)[SLG_V_FLAGS] & SLG_VF_EMPTY);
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

/* The medium glyph of character c: its pair + 1, 0 none */
static uint8_t tall_of(uint8_t c)
{
    uint8_t k;

    for (k = 0; k < S.ntall; k++)
        if (S.tch[k] == c)
            return (uint8_t)(k + 1);
    return 0;
}

/* ---- text ---- */

/* Row r of the n characters of s at scale sc, at the pen (cut at the edge of the screen). Medium: the pair of the
 * character (one without: the app font on the lower row). Big: each cell is 2 x 2 pixels of the glyph, one of the
 * quadrant tiles, the empty one the space (pages.c text). */
static void text(const uint8_t *s, uint8_t n, uint8_t sc, uint8_t r)
{
    uint8_t *d = L + 2 * S.x;
    const uint8_t *g;
    uint8_t c, a, b, k, pal = S.pal;

    if (S.x >= SCR_W)
        return;
    k = (uint8_t)(SCR_W - S.x);
    if (sc == SC_B)
        k = (uint8_t)(k >> 2);
    if (n > k)
        n = k;
    S.x = (uint8_t)(S.x + (sc == SC_B ? (uint8_t)(n << 2) : n));
    for (; n; n--) {
        c = *s++;
        if (c < 32 || c > 127)
            c = 32;
        if (sc == SC_B) {
            g = scr_font8(c) + 2 * r;
            a = g[0];
            b = g[1];
            for (k = 4; k; k--) {
                c = (uint8_t)(((a >> 4) & 0x0C) | (b >> 6));
                *d++ = c ? (uint8_t)(HM_TQUAD + c) : 0;
                *d++ = pal;
                a = (uint8_t)(a << 2);
                b = (uint8_t)(b << 2);
            }
            continue;
        }
        if (sc == SC_M) {
            k = tall_of(c);
            c = k ? (uint8_t)(HM_TTALL - 2 + 2 * k + r) : r ? (uint8_t)(c - 32) : 0;
        } else {
            c = (uint8_t)(c - 32);
        }
        *d++ = c;
        *d++ = pal;
    }
}

/* s, a NUL ended string, at most n characters */
static void str(const char *s, uint8_t n)
{
    text((const uint8_t *)s, flen((const uint8_t *)s, n), SC_S, 0);
}

/* ---- the rows ---- */

/* Row 0: the message, or the title (MENU and the tab and its number on the right, or ABOUT) */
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
    str("MENU", 4);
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

    for (c = 0; c < home_img[SLG_H_NCARDS]; c++) {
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

/* Row y of ABOUT, into the line: the logo and NEXTBOX, the lines of row 176, the rule between them */
static void about_row(uint8_t y)
{
    const ab_line_t *p = ab_lines();
    uint8_t i, r = (uint8_t)(y - AB_LOGO_Y);

    blank(0, SCR_W);
    if (y == LC_BAR_Y) {
        bar(1);
    } else if (y == LC_RULE_Y) {
        rule(0, SCR_W);
    } else if (y == AB_RULE_Y) {
        rule(1, SCR_W - 1);
    } else if (r < NB_LOGO_H) {
        pen(AB_LOGO_X, HM_LOGO_PAL);
        for (i = 0; i < NB_LOGO_W; i++)
            emit((uint8_t)(HM_TLOGO + NB_LOGO_W * r + i));
        pen(AB_NAME_X, PAL_WHITE);
        text((const uint8_t *)"NEXTBOX", 7, SC_B, r);
    } else {
        for (i = 0; i < AB_N; i++, p++)
            if (p->y == y) {
                pen(1, p->role == AB_HI ? PAL_G4 : p->role == AB_AMB ? TH_TITLE(S.theme) : PAL_G3);
                str(p->s, SCR_W - 1);
            }
    }
}

/* ---- the screens ---- */

/* The tiles: the knob bar, the quadrants (q = 1..15), the medium glyphs of the characters of the tab line (of the
 * image, when there is one), the logo */
static void def_tiles(void)
{
    const uint8_t *t;
    uint8_t r[8], q, i, c, n, k;

    memset(r, 0x3C, sizeof r);
    def_rows(HM_TBAR, r, ART_INK, 0);
    for (q = 1; q < 16; q++) {
        for (i = 0; i < 8; i++)
            r[i] = (uint8_t)(((q & (i < 4 ? 8 : 2)) ? 0xF0 : 0) | ((q & (i < 4 ? 4 : 1)) ? 0x0F : 0));
        def_rows((uint8_t)(HM_TQUAD + q), r, ART_INK, 0);
    }
    S.ntall = 0;
    for (c = 0; S.ok && c < home_img[SLG_H_NCARDS]; c++) {
        t = card(c) + SLG_C_TITLE;
        for (n = flen(t, SLG_TITLE_LEN); n; n--, t++) {
            k = *t;
            if (k > 32 && k < 128 && !tall_of(k) && S.ntall < HM_NTALL) {
                q = (uint8_t)(HM_TTALL + 2 * S.ntall);
                def_rows(q, scr_font8(k), ART_INK, 1);
                def_rows((uint8_t)(q + 1), scr_font8(k) + 4, ART_INK, 1);
                S.tch[S.ntall++] = k;
            }
        }
    }
    t = logo_tiles();
    for (i = 0; i < 32; i++, t += 32)
        memcpy(scr_tiledef((uint8_t)(HM_TLOGO + i)), t, 32);
}

/* The colours of the logo into the style it is drawn in (HM_LOGO_PAL), after the styles of the theme */
static void logo_pal(void)
{
#ifdef __SDCC
    const uint16_t *c = logo_rgb();
    uint8_t i;

    ZXN_NEXTREG(0x43, 0x30);      /* the first tilemap palette, auto-increment (scr.c PAL_CTRL_TM1) */
    ZXN_NEXTREGA(0x40, (uint8_t)(HM_LOGO_PAL << 4));
    for (i = 0; i < NB_LOGO_NCOL; i++, c++) {
        ZXN_NEXTREGA(0x44, (uint8_t)(*c >> 1));
        ZXN_NEXTREGA(0x44, (uint8_t)(*c & 1));
    }
#else
    (void)logo_rgb();
#endif
}

/* The next draw waits for a new image of HOME, read from scratch */
static void hm_wait(void)
{
    S.ok = S.shown = 0;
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
    }
    hm_wait();
    app_screen = SCREEN_HOME;
}

void home_tab_draw(const sl_view_t *v, sl_diff_t diff, uint8_t full)
{
    uint8_t about = app_screen == SCREEN_ABOUT, t = v ? v->theme : TH_MONO, y;

    (void)diff;
    if (!about)
        fetch();
    if (full)
        S.redo = 1;
    if (S.help_t && !--S.help_t) {
        S.help_msg = 0;
        S.dirty = 1;
    }
    if (!about && !S.ok)
        return;                   /* the screen before stays until the first image of HOME */
    if (t != S.theme)
        S.redo = 1;
    if (S.redo) {
        S.redo = 0;
        S.theme = t;
        theme_styles(t);
        def_tiles();
        if (about)
            logo_pal();
        S.dirty = 1;
    }
    if (!S.dirty)
        return;
    S.dirty = 0;
    for (y = 0; y < SCR_H; y++) {
        if (about)
            about_row(y);
        else
            home_row(y);
        put(y);
    }
    S.shown = !about;
}

/* LEFT, RIGHT, 0: one step of the row in use (SLC_PAGE, the sign), not on an action */
static void step(int8_t n)
{
    uint8_t a[5];

    if (!S.shown || !n || !is_row(S.row) || (val(S.row)[SLG_V_FLAGS] & SLG_VF_ACTION))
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

    (void)rep;                    /* a held arrow or tempo key acts as a press */
    if (app_screen == SCREEN_ABOUT) {
        if (a.k != ACT_OCT_DN && a.k != ACT_HOME)
            return 0;
        hm_wait();                /* back to the tab of ABOUT, SYSTEM */
        app_screen = SCREEN_HOME;
        return 1;
    }
    switch (a.k) {
    case ACT_OCT_DN:
    case ACT_HOME:
        app_screen = SCREEN_TRACKS;
        return 1;
    case ACT_TEMPO:
        if (S.shown) {
            S.tab = (uint8_t)((uint8_t)(S.tab + (a.arg < 0 ? n - 1 : 1)) % n);
            S.row = 0;
            pick(0);
            S.dirty = 1;
        }
        return 1;
    case ACT_DIAL_PREV:
    case ACT_DIAL_NEXT:
        if (S.shown) {
            pick(a.k == ACT_DIAL_NEXT ? 1 : -1);
            S.dirty = 1;
        }
        return 1;
    case ACT_DIAL_CHANGE:
        step(a.arg);
        return 1;
    case ACT_OCT_UP:
        if (S.shown && is_row(S.row) && (val(S.row)[SLG_V_FLAGS] & SLG_VF_ACTION))
            app_screen = SCREEN_ABOUT;
        else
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
    if (!TH_SCREEN(app_screen))
        scr_styles(scr_styles_m2);
}
