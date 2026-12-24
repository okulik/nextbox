/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of home.c (HOME, ABOUT and the logo of plan 5b task 6) through the host screen (scr_host.c) and the host
 * second bulk page (host_bulk1: bulk slot 4 at its start, where pg_fetch reads the image). The image of HOME is made
 * here as the Pi makes it (pi/src/sloop_page.c hm_card_image): four cards SCREEN, AUDIO, SEQ, SYSTEM. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "scr_host.h"
#include "kbd.h"
#include "../../../../platform/proto/nbnx.h"
#include "../../proto/sloop_page.h"
#include "../../proto/sloop_cmd.h"
#include "../home.h"
#include "../applink.h"
#include "../layout.h"
#include "../cards.h"
#include "../theme.h"
#include "nextbox_logo.h"
#include "nb_release.h"
#define HM_TLOGO (256 - NB_LOGO_NT)              /* home.c: the logo ends at tile 255 */

/* What kbd.asm owns on the Next (keys.c: the key modes); kbd_st and kbd_ticks feed the DEV MODE hold (home.c) */
volatile uint16_t kbd_ticks;
volatile uint8_t kbd_st[2 * KBD_ROWS];
uint8_t kbd_track, kbd_base = 48, kbd_flags = KBD_F_NOTES;
const uint8_t kbd_map[8 * 5] = {
    0xFF, 0, 2, 4, 5,  0xFF, 1, 3, 0xFF, 6,  12, 14, 16, 17, 19,  0xFF, 13, 15, 0xFF, 18,
    0xFF, 0xFF, 0xFF, 22, 20,  0xFF, 0xFF, 0xFF, 23, 21,  0xFF, 0xFF, 0xFF, 10, 8,  0xFF, 0xFF, 11, 9, 7,
};
/* What cards.c and main.c own on the Next: the screen to show, the link the steps go through */
uint8_t app_screen;
al_t app_link;

static sl_view_t v;

/* ---- the image of HOME ---- */

static uint8_t im[SLG_MAX];

static uint8_t *cd(uint8_t c)
{
    return im + SLG_CARD(c);
}

static void text(uint8_t *f, const char *s, uint8_t n)
{
    memset(f, 0, n);
    memcpy(f, s, strlen(s) < n ? strlen(s) : n);
}

static void row(uint8_t c, uint8_t i, const char *label, const char *t, uint8_t flags)
{
    uint8_t *p = cd(c) + SLG_C_VAL(i);

    text(p + SLG_V_LABEL, label, SLG_LABEL_LEN);
    text(p + SLG_V_TEXT, t, SLG_TEXT_LEN);
    memset(p + SLG_V_UNIT, 0, SLG_UNIT_LEN);
    p[SLG_V_FLAGS] = flags;
    if (cd(c)[SLG_C_NVALS] < i + 1)
        cd(c)[SLG_C_NVALS] = (uint8_t)(i + 1);
}

/* HOME at SLOOP defaults (MONO, OFF, ON, OFF), the colour given */
static void home_image(const char *color)
{
    static const char *const TAB[4] = { "SCREEN", "AUDIO", "SEQ", "SYSTEM" };
    uint8_t c, i;

    memset(im, 0, sizeof im);
    im[SLG_H_VER] = SLG_VER;
    im[SLG_H_BTN] = SLG_B_HOME;
    im[SLG_H_NCARDS] = 4;
    for (c = 0; c < 4; c++) {
        text(cd(c) + SLG_C_TITLE, TAB[c], SLG_TITLE_LEN);
        for (i = 0; i < SLG_NVALS_MAX; i++)
            cd(c)[SLG_C_VAL(i) + SLG_V_FLAGS] = SLG_VF_EMPTY;
    }
    row(0, 0, "COLOR", color, 0);
    row(1, 0, "FILTER RESO", "OFF", 0);
    row(2, 0, "STEP ADVANCE", "ON", 0);
    row(2, 1, "DRUM PREVIEW", "OFF", 0);
    row(3, 0, "ABOUT", "", SLG_VF_ACTION);
}

/* ---- the slot (as test_pages.c) ---- */

static uint8_t seqn;

static void post(void)
{
    uint8_t *s = host_bulk1;
    uint16_t n = (uint16_t)SLG_CARD(im[SLG_H_NCARDS]);

    s[NBNX_SLOT_SEQ] = (uint8_t)(seqn + 1);
    memcpy(s + NBNX_BULK_HDR, im, n);
    s[NBNX_SLOT_VER] = SLG_VER;
    s[NBNX_SLOT_LEN] = (uint8_t)n;
    s[NBNX_SLOT_LEN + 1] = (uint8_t)(n >> 8);
    seqn = (uint8_t)(seqn + 2);
    if (!seqn)
        seqn = 2;
    s[NBNX_SLOT_SEQ] = seqn;
}

/* The empty image the Pi writes on a view with no page (ABOUT) */
static void post_empty(void)
{
    uint8_t n = im[SLG_H_NCARDS];

    im[SLG_H_NCARDS] = 0;
    post();
    host_bulk1[NBNX_SLOT_LEN] = host_bulk1[NBNX_SLOT_LEN + 1] = 0;
    im[SLG_H_NCARDS] = n;
}

/* ---- the screen ---- */

static uint8_t snap_ch[SCR_H][SCR_W], snap_pal[SCR_H][SCR_W];

static void clear(void)
{
    memset(host_ch, 0, sizeof host_ch);
    memset(host_pal, 0, sizeof host_pal);
    host_cells = host_calls = 0;
}

static void snap(void)
{
    memcpy(snap_ch, host_ch, sizeof snap_ch);
    memcpy(snap_pal, host_pal, sizeof snap_pal);
    host_cells = 0;
}

static uint32_t changed(void)
{
    uint32_t n = 0;
    uint8_t x, y;

    for (y = 0; y < SCR_H; y++)
        for (x = 0; x < SCR_W; x++)
            n += host_ch[y][x] != snap_ch[y][x] || host_pal[y][x] != snap_pal[y][x];
    return n;
}

/* 1 when every cell that differs from the snapshot is in columns x0 .. x1 of rows y0 .. y1 */
static int changed_inside(uint8_t x0, uint8_t y0, uint8_t x1, uint8_t y1)
{
    uint8_t x, y;

    for (y = 0; y < SCR_H; y++)
        for (x = 0; x < SCR_W; x++)
            if ((host_ch[y][x] != snap_ch[y][x] || host_pal[y][x] != snap_pal[y][x]) &&
                (x < x0 || x > x1 || y < y0 || y > y1))
                return 0;
    return 1;
}

static int at(uint8_t x, uint8_t y, const char *s)
{
    return strncmp(host_row(y) + x, s, strlen(s)) == 0;
}

/* Every cell of s at (x, y) in style pal */
static int at_pal(uint8_t x, uint8_t y, const char *s, uint8_t pal)
{
    uint8_t i;

    if (!at(x, y, s))
        return 0;
    for (i = 0; s[i]; i++)
        if (host_pal[y][x + i] != pal)
            return 0;
    return 1;
}

/* The row y as text from x on, trailing spaces cut: s */
static int row_is(uint8_t y, const char *s)
{
    const char *r = host_row(y);
    uint8_t n = (uint8_t)strlen(s), i;

    if (strncmp(r + 1, s, n))
        return 0;
    for (i = (uint8_t)(1 + n); i < SCR_W; i++)
        if (r[i] != ' ')
            return 0;
    return 1;
}

/* The medium glyph at (x, y) (the top half; y + 1 the bottom): its character, 0 when it is none */
static char tall_at(uint8_t x, uint8_t y)
{
    uint8_t t = host_ch[y][x], c, row, px, bit, nib, ok;
    const uint8_t *g;

    if (t < HM_TTALL || t >= HM_TTALL + 2 * HM_NTALL || ((t - HM_TTALL) & 1) || host_ch[y + 1][x] != t + 1)
        return 0;
    for (c = 33; c < 127; c++) {
        g = scr_font8(c);
        for (ok = 1, row = 0; row < 16 && ok; row++)
            for (px = 0; px < 8; px++) {
                bit = (uint8_t)((g[row / 2] >> (7 - px)) & 1);
                nib = (uint8_t)((host_tdef[t + row / 8][(row % 8) * 4 + px / 2] >> ((px & 1) ? 0 : 4)) & 15);
                if (nib != (bit ? ART_INK : 0)) {
                    ok = 0;
                    break;
                }
            }
        if (ok)
            return (char)c;
    }
    return 0;
}

/* 1 when the medium text s is at (x, y), every cell of both rows in style pal */
static int tall_is(uint8_t x, uint8_t y, const char *s, uint8_t pal)
{
    uint8_t i;

    for (i = 0; s[i]; i++)
        if (tall_at((uint8_t)(x + i), y) != s[i] || host_pal[y][x + i] != pal || host_pal[y + 1][x + i] != pal)
            return 0;
    return 1;
}

/* The big character at (x, y) (4 x 4 cells of 2 x 2 pixels, the quadrant tiles): its character, 0 none */
static char big_at(uint8_t x, uint8_t y)
{
    uint8_t g[8] = { 0 }, cx, cy, t, q, c;

    for (cy = 0; cy < 4; cy++)
        for (cx = 0; cx < 4; cx++) {
            t = host_ch[y + cy][x + cx];
            if (t && (t <= HM_TQUAD || t > HM_TQUAD + 15))
                return 0;
            q = t ? (uint8_t)(t - HM_TQUAD) : 0;
            g[2 * cy] |= (uint8_t)((((q >> 3) & 1) << 1 | ((q >> 2) & 1)) << (6 - 2 * cx));
            g[2 * cy + 1] |= (uint8_t)((((q >> 1) & 1) << 1 | (q & 1)) << (6 - 2 * cx));
        }
    for (c = 32; c < 127; c++)
        if (memcmp(scr_font8(c), g, 8) == 0)
            return (char)c;
    return 0;
}

/* 1 when the big text s is at (x, y), its cells in style pal */
static int big_is(uint8_t x, uint8_t y, const char *s, uint8_t pal)
{
    uint8_t i, cx, cy;

    for (i = 0; s[i]; i++) {
        if (big_at((uint8_t)(x + 4 * i), y) != s[i])
            return 0;
        for (cy = 0; cy < 4; cy++)
            for (cx = 0; cx < 4; cx++)
                if (host_ch[y + cy][x + 4 * i + cx] && host_pal[y + cy][x + 4 * i + cx] != pal)
                    return 0;
    }
    return 1;
}

/* The letter of NEXTBOX at (x, y) on ABOUT (2 x 2 cells: its four tiles from HM_TNAME, the glyph of the app font
 * with each pixel doubled across and down): its character, 0 none */
static char name_at(uint8_t x, uint8_t y)
{
    uint8_t t = host_ch[y][x], c, row, px, bit, nib, ok;
    const uint8_t *g;

    if (t < HM_TNAME || t >= HM_TNAME + 4 * AB_NAME_NT || host_ch[y][x + 1] != t + 1 || host_ch[y + 1][x] != t + 2 ||
        host_ch[y + 1][x + 1] != t + 3)
        return 0;
    for (c = 33; c < 127; c++) {
        g = scr_font8(c);
        for (ok = 1, row = 0; row < 16 && ok; row++)
            for (px = 0; px < 16; px++) {
                bit = (uint8_t)((g[row / 2] >> (7 - px / 2)) & 1);
                nib = host_tdef[t + 2 * (row / 8) + px / 8][(row % 8) * 4 + (px % 8) / 2];
                nib = (uint8_t)((nib >> ((px & 1) ? 0 : 4)) & 15);
                if (nib != (bit ? ART_INK : 0)) {
                    ok = 0;
                    break;
                }
            }
        if (ok)
            return (char)c;
    }
    return 0;
}

/* 1 when s is at (x, y) at 2 x, every cell of it in style pal */
static int name_is(uint8_t x, uint8_t y, const char *s, uint8_t pal)
{
    uint8_t i, cx, cy;

    for (i = 0; s[i]; i++) {
        if (name_at((uint8_t)(x + 2 * i), y) != s[i])
            return 0;
        for (cy = 0; cy < 2; cy++)
            for (cx = 0; cx < 2; cx++)
                if (host_pal[y + cy][x + 2 * i + cx] != pal)
                    return 0;
    }
    return 1;
}

/* 1 when the cell (x, y) is one of the logo on ABOUT */
static int in_logo(uint8_t x, uint8_t y)
{
    return x >= AB_LOGO_X && x < AB_LOGO_X + NB_LOGO_W && y >= AB_LOGO_Y && y < AB_LOGO_Y + NB_LOGO_H;
}

/* 1 when s is at (x, y) in style pal and the rest of row y is spaces, but for the cells of the logo and of NEXTBOX */
static int line_is(uint8_t x, uint8_t y, const char *s, uint8_t pal)
{
    uint8_t i, n = (uint8_t)strlen(s);

    if (!at_pal(x, y, s, pal))
        return 0;
    for (i = 0; i < SCR_W; i++)
        if ((i < x || i >= x + n) && host_ch[y][i] && !in_logo(i, y))
            return 0;
    return 1;
}

static void fresh_view(void)
{
    memset(&v, 0, sizeof v);
    v.theme = TH_MONO;
}

/* ---- keys ---- */

static uint8_t sent_n, sent_op, sent_a[5];

static uint8_t cap(uint8_t op, const uint8_t *a5)
{
    sent_n++;
    sent_op = op;
    memcpy(sent_a, a5, 5);
    return 1;
}

static uint8_t cap_full(uint8_t op, const uint8_t *a5)
{
    (void)op;
    (void)a5;
    return 0;                 /* the ring is full: the command does not go out */
}

static int sent(uint8_t op, uint8_t a0, uint8_t a1, uint8_t a2)
{
    return sent_n == 1 && sent_op == op && sent_a[0] == a0 && sent_a[1] == a1 && sent_a[2] == a2 && !sent_a[3] &&
           !sent_a[4];
}

static uint8_t key(act_kind_t k, int arg)
{
    act_t a;

    a.k = k;
    a.arg = (int8_t)arg;
    return home_tab_key(a, 0);
}

static void draw(uint8_t full)
{
    home_tab_draw(&v, 0, full);
}

/* The key k held down / let go in kbd_st (kbd.h kbd_held): the DEV MODE hold polls the step keys (home.c usb_down) */
static void held(uint8_t k)
{
    kbd_st[2 * (k >> 3) + 1] |= (uint8_t)(1 << (k & 7));
}

static void let_go(uint8_t k)
{
    kbd_st[2 * (k >> 3) + 1] &= (uint8_t)~(1 << (k & 7));
}

/* n frames of 20 ms (the Next at 50 fps) with the keys as kbd_st has them */
static void frames(int n)
{
    for (; n > 0; n--) {
        kbd_ticks += 20;
        draw(0);
    }
}

/* HOME opened from TRACKS (S+BREAK, as main does it: the switch, then the full draw), its image posted and drawn */
static void live(void)
{
    fresh_view();
    memset(&app_link, 0, sizeof app_link);
    app_link.send = cap;
    app_link.linked = 1;
    app_screen = SCREEN_TRACKS;
    home_open();
    CHECK(app_screen == SCREEN_HOME);
    clear();
    draw(1);
    home_image("MONO");
    post();
    draw(0);
    sent_n = 0;
}

/* The tab line, the row in use framed, the knob bars, the values in the big text, the help: the mockup screen 8 */
static void test_tabs_and_rows_from_image(void)
{
    uint8_t y = HM_ROW_Y(0), x;

    fresh_view();
    app_screen = SCREEN_TRACKS;
    home_open();
    clear();
    draw(1);
    CHECK(host_cells > 0);                                /* no image yet: the frame, cleared, and the title */
    CHECK(at_pal(HM_TITLE_X, LC_BAR_Y, "HOME", PAL_G4) && !at(69, LC_BAR_Y, "SCREEN"));
    CHECK(host_ch[LC_RULE_Y][0] == TL_RULE);
    host_cells = 0;
    memset(im, 0, sizeof im);                             /* an image of another button (ENV): never drawn */
    im[SLG_H_VER] = SLG_VER;
    im[SLG_H_BTN] = SLG_B_ENV;
    im[SLG_H_NCARDS] = 2;
    post();
    draw(0);
    CHECK(host_cells == 0);
    im[SLG_H_BTN] = SLG_B_FX;                             /* FX, 7 cards: past the buffer of HOME, never copied */
    im[SLG_H_NCARDS] = 7;
    post();
    draw(0);
    CHECK(host_cells == 0);
    home_image("MONO");
    post();
    draw(0);
    CHECK(at_pal(HM_TITLE_X, LC_BAR_Y, "HOME", PAL_G4) && at_pal(69, LC_BAR_Y, "SCREEN 1/4", PAL_G3));
    CHECK(host_ch[LC_RULE_Y][0] == TL_RULE && host_ch[LC_RULE_Y][SCR_W - 1] == TL_RULE);
    /* the tabs: the current one white on G1 with a cell each side, the others dim */
    CHECK(tall_is(HM_TAB_X, HM_TAB_Y, "SCREEN", PAL_MSG));
    CHECK(host_pal[HM_TAB_Y][HM_TAB_X - 1] == PAL_MSG && host_pal[HM_TAB_Y + 1][HM_TAB_X + 6] == PAL_MSG);
    x = HM_TAB_X + 6 + HM_TAB_GAP;
    CHECK(tall_is(x, HM_TAB_Y, "AUDIO", PAL_G3));
    x = (uint8_t)(x + 5 + HM_TAB_GAP);
    CHECK(tall_is(x, HM_TAB_Y, "SEQ", PAL_G3));
    CHECK(tall_is((uint8_t)(x + 3 + HM_TAB_GAP), HM_TAB_Y, "SYSTEM", PAL_G3));
    /* COLOR: the row in use, white, in the white frame; its value MONO in the big text */
    CHECK(at_pal(HM_K_X, y, "K1", PAL_T1) && at_pal(HM_NAME_X, y, "COLOR", PAL_WHITE));
    CHECK(big_is(HM_K_X, (uint8_t)(y + HM_VAL_DY), "MONO", PAL_WHITE));
    CHECK(host_ch[y][HM_BAR_X] == HM_TBAR && host_pal[y][HM_BAR_X] == PAL_WHITE);
    CHECK(host_ch[y + 5][HM_BAR_X] == HM_TBAR && host_ch[y + 6][HM_BAR_X] != HM_TBAR);
    CHECK(host_ch[y - 1][0] == TL_FRAME_TL && host_ch[y - 1][HM_FRAME_X1] == TL_FRAME_TR);
    CHECK(host_ch[y + 6][0] == TL_FRAME_BL && host_ch[y + 6][HM_FRAME_X1] == TL_FRAME_BR);
    CHECK(host_ch[y + 2][0] == TL_FRAME_L && host_ch[y + 2][HM_FRAME_X1] == TL_FRAME_R);
    CHECK(strstr(host_row(HM_HELP_Y), "TAB") && strstr(host_row(HM_HELP_Y), "PICK"));
    CHECK(strstr(host_row(HM_HELP_Y + 2), "1 OR BREAK CLOSE") && host_pal[HM_HELP_Y + 2][1] == PAL_G3);
    /* SEQ: two rows, the second neither framed nor white: its bar and K2 in the second knob colour */
    CHECK(key(ACT_TEMPO, 1) == 1 && key(ACT_TEMPO, 1) == 1);
    draw(0);
    y = HM_ROW_Y(1);
    CHECK(at_pal(72, LC_BAR_Y, "SEQ 3/4", PAL_G3));
    CHECK(at_pal(HM_NAME_X, HM_ROW_Y(0), "STEP ADVANCE", PAL_WHITE));
    CHECK(big_is(HM_K_X, (uint8_t)(HM_ROW_Y(0) + HM_VAL_DY), "ON", PAL_WHITE));
    CHECK(at_pal(HM_K_X, y, "K2", PAL_T2) && at_pal(HM_NAME_X, y, "DRUM PREVIEW", PAL_G3));
    CHECK(big_is(HM_K_X, (uint8_t)(y + HM_VAL_DY), "OFF", PAL_G4));
    CHECK(host_ch[y][HM_BAR_X] == HM_TBAR && host_pal[y][HM_BAR_X] == PAL_T2);
    CHECK(host_ch[y - 1][0] != TL_FRAME_TL && host_ch[y + 6][HM_FRAME_X1] != TL_FRAME_BR);
    CHECK(tall_is(HM_TAB_X, HM_TAB_Y, "SCREEN", PAL_G3) && host_pal[HM_TAB_Y][HM_TAB_X - 1] != PAL_MSG);
}

/* Semicolon and double quote: the tab before and after, round, one tab a key (C+ too); the first row of the tab */
static void test_tab_keys(void)
{
    live();
    CHECK(key(ACT_TEMPO, -1) == 1);
    draw(0);
    CHECK(at(69, LC_BAR_Y, "SYSTEM 4/4") && at(HM_NAME_X, HM_ROW_Y(0), "ABOUT"));
    CHECK(key(ACT_TEMPO, 10) == 1);
    draw(0);
    CHECK(at(69, LC_BAR_Y, "SCREEN 1/4") && at(HM_NAME_X, HM_ROW_Y(0), "COLOR"));
    CHECK(key(ACT_TEMPO, 1) == 1 && key(ACT_TEMPO, 1) == 1 && key(ACT_DIAL_NEXT, 0) == 1);
    draw(0);
    CHECK(at_pal(HM_NAME_X, HM_ROW_Y(1), "DRUM PREVIEW", PAL_WHITE));
    CHECK(key(ACT_TEMPO, -1) == 1);
    draw(0);
    CHECK(at(70, LC_BAR_Y, "AUDIO 2/4") && at_pal(HM_NAME_X, HM_ROW_Y(0), "FILTER RESO", PAL_WHITE));
    CHECK(row_is(HM_ROW_Y(1), ""));                       /* AUDIO has one row: the second one goes */
    CHECK(sent_n == 0);
}

/* UP and DOWN pick the row (round); LEFT and RIGHT send SLC_PAGE on it, one step (the sign: SLOOP moves one value a
 * command); 0 steps it too; on ABOUT (an action) nothing goes */
static void test_row_step_sends_page_cmd(void)
{
    live();
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent(SLC_PAGE, SLG_B_HOME, 0, 1));
    key(ACT_TEMPO, 1);
    key(ACT_TEMPO, 1);
    CHECK(key(ACT_DIAL_NEXT, 0) == 1);
    sent_n = 0;
    CHECK(key(ACT_DIAL_CHANGE, -10) == 1 && sent(SLC_PAGE, SLG_B_HOME, 2 * 4 + 1, 0xFF));
    CHECK(key(ACT_DIAL_NEXT, 0) == 1);                    /* round: back to the first row */
    sent_n = 0;
    CHECK(key(ACT_DIAL_CHANGE, 10) == 1 && sent(SLC_PAGE, SLG_B_HOME, 2 * 4, 1));
    CHECK(key(ACT_DIAL_PREV, 0) == 1);
    sent_n = 0;
    CHECK(key(ACT_OCT_UP, 0) == 1 && sent(SLC_PAGE, SLG_B_HOME, 2 * 4 + 1, 1) && app_screen == SCREEN_HOME);
    key(ACT_TEMPO, 1);                                    /* SYSTEM: ABOUT */
    sent_n = 0;
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && key(ACT_DIAL_CHANGE, -1) == 1 && sent_n == 0);
    /* the keys of main: SPACE, ENTER, S+1, the sound keys, EDIT */
    CHECK(key(ACT_PLAY, 0) == 0 && key(ACT_REC, 0) == 0 && key(ACT_TRACK, 1) == 0 && key(ACT_SOUND, 1) == 0);
    CHECK(key(ACT_UNDO, 0) == 0 && key(ACT_PIANO, 60) == 0 && sent_n == 0);
    /* 1 or BREAK: TRACKS */
    CHECK(key(ACT_OCT_DN, 0) == 1 && app_screen == SCREEN_TRACKS);
    live();
    CHECK(key(ACT_HOME, 0) == 1 && app_screen == SCREEN_TRACKS && sent_n == 0);
}

/* HOME with the DEV MODE row of the Pi image (sloop_page.c: SYSTEM place 1, SLG_HOME_USB) posted over the standard
 * one, its value v (OFF: the stock host port, USB audio; ON: the link to a development computer) */
static void live_usb(const char *v)
{
    live();
    row(3, 1, "DEV MODE", v, 0);
    post();
    draw(0);
    sent_n = 0;
}

#define RING_ON  "DEV MODE ON: USB AUDIO OFF. REBOOT THE PI?  "
#define RING_OFF "DEV MODE OFF: USB AUDIO ON. REBOOT THE PI?  "

/* The DEV MODE row holds to confirm (home.c usb_key, as DELETE clears a track with hold.h): the press picks the
 * direction (RIGHT or 0 ON, LEFT OFF), and the ring over row 0 says what it does to USB audio; a press toward the
 * value the row shows already does nothing. 2 s held (HOLD_DONE) sends the step and marks the flip (applink.h,
 * launch.c launch_bg), once, however long the key stays down; let go earlier cancels, any other key cancels (and
 * does its own job), a fresh press starts a new hold, a repeat never starts or restarts one. A step that does not
 * go out (the ring full) marks nothing. Any other row steps at once, marks nothing, shows no ring */
static void test_usb_row_marks_the_flip(void)
{
    act_t a;

    live_usb("OFF");
    key(ACT_TEMPO, -1);                           /* the SYSTEM tab, on ABOUT */
    CHECK(key(ACT_DIAL_NEXT, 0) == 1);            /* the DEV MODE row, under ABOUT */
    sent_n = 0;
    kbd_ticks = 1000;                             /* the press at a known tick */
    held(KC_RIGHT);                               /* RIGHT held from the press on */
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent_n == 0 && app_link.usb_flip == 0);   /* the press starts the ring */
    draw(0);                                      /* the ring, empty (the tick has not moved since the press) */
    CHECK(at(1, LC_BAR_Y, RING_ON "[-------------]"));
    frames(50);                                   /* 1000 ms: 6 cells filled, nothing sent */
    CHECK(sent_n == 0);
    CHECK(at(1, LC_BAR_Y, RING_ON "[\x7f\x7f\x7f\x7f\x7f\x7f-------]"));
    a.k = ACT_DIAL_CHANGE;                        /* a repeat of the held key: not a fresh press, no restart */
    a.arg = 1;
    CHECK(home_tab_key(a, 1) == 1 && sent_n == 0);
    frames(49);                                   /* 1980 ms from the press: not yet 2 s (a restart would push it) */
    CHECK(sent_n == 0 && app_link.usb_flip == 0);
    CHECK(at(1, LC_BAR_Y, RING_ON "[\x7f\x7f\x7f\x7f\x7f\x7f\x7f\x7f\x7f\x7f\x7f\x7f\x7f]"));
    frames(1);                                    /* 2000 ms: HOLD_DONE */
    CHECK(sent(SLC_PAGE, SLG_B_HOME, SLG_HOME_USB, 1));
    CHECK(app_link.usb_flip == 1 && app_link.flip_at == 0);
    frames(100);                                  /* held on past the done: the step goes once, not again */
    CHECK(sent_n == 1);
    let_go(KC_RIGHT);
    frames(1);                                    /* the release after the done: nothing else */
    CHECK(sent_n == 1);

    /* let go before 2 s: the ring goes and nothing is sent, even past 2 s from the press */
    app_link.usb_flip = 0;
    sent_n = 0;
    held(KC_RIGHT);
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent_n == 0);   /* a new hold */
    frames(10);                                   /* 200 ms: let go while a tap (before 0.7 s) */
    let_go(KC_RIGHT);
    frames(1);
    CHECK(sent_n == 0 && !at(1, LC_BAR_Y, "DEV MODE ON"));
    frames(100);                                  /* past 2 s from the press: still nothing */
    CHECK(sent_n == 0 && app_link.usb_flip == 0);
    held(KC_RIGHT);
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent_n == 0);   /* a new hold */
    frames(50);                                   /* 1000 ms: held (past 0.7 s) */
    let_go(KC_RIGHT);
    frames(1);                                    /* the release: HOLD_CANCEL, the ring goes */
    CHECK(sent_n == 0 && !at(1, LC_BAR_Y, "DEV MODE ON"));
    frames(60);                                   /* past 2 s from the press: still nothing */
    CHECK(sent_n == 0 && app_link.usb_flip == 0);

    /* any other key cancels (and does its own job); a repeat does not start the hold again, a fresh press does */
    held(KC_RIGHT);
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent_n == 0);   /* a new hold */
    frames(30);                                   /* 600 ms in */
    CHECK(key(ACT_PIANO, 60) == 0);               /* any other key cancels (here one HOME does not take) */
    a.k = ACT_DIAL_CHANGE;
    a.arg = 1;
    CHECK(home_tab_key(a, 1) == 1 && sent_n == 0);   /* a repeat: no hold starts again */
    frames(100);                                  /* past 2 s from the press: nothing goes out */
    CHECK(sent_n == 0 && app_link.usb_flip == 0 && !at(1, LC_BAR_Y, "DEV MODE ON"));
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent_n == 0);   /* a fresh press: a new hold */
    draw(0);
    CHECK(at(1, LC_BAR_Y, RING_ON "[-------------]"));   /* the ring empty again */
    frames(99);                                   /* the whole 2 s again */
    CHECK(sent_n == 0);
    frames(1);
    CHECK(sent(SLC_PAGE, SLG_B_HOME, SLG_HOME_USB, 1));
    let_go(KC_RIGHT);
    frames(1);

    /* toward the value shown already: nothing (OFF, LEFT); 0 holds ON as RIGHT does */
    app_link.usb_flip = 0;
    sent_n = 0;
    held(KC_LEFT);
    CHECK(key(ACT_DIAL_CHANGE, -1) == 1 && sent_n == 0);
    draw(0);
    CHECK(!at(1, LC_BAR_Y, "DEV MODE"));
    frames(100);
    CHECK(sent_n == 0 && app_link.usb_flip == 0);
    let_go(KC_LEFT);
    frames(1);
    held(KC_0);
    CHECK(key(ACT_OCT_UP, 1) == 1 && sent_n == 0);
    draw(0);
    CHECK(at(1, LC_BAR_Y, RING_ON "[-------------]"));
    frames(100);
    CHECK(sent(SLC_PAGE, SLG_B_HOME, SLG_HOME_USB, 1));
    let_go(KC_0);
    frames(1);

    /* the row ON: LEFT holds OFF, and its ring says USB audio comes back; RIGHT and 0 do nothing; a press toward
     * the value shown cancels a running hold */
    live_usb("ON");
    key(ACT_TEMPO, -1);
    CHECK(key(ACT_DIAL_NEXT, 0) == 1);
    app_link.usb_flip = 0;
    sent_n = 0;
    held(KC_LEFT);
    CHECK(key(ACT_DIAL_CHANGE, -1) == 1 && sent_n == 0);
    draw(0);
    CHECK(at(1, LC_BAR_Y, RING_OFF "[-------------]"));
    frames(100);
    CHECK(sent(SLC_PAGE, SLG_B_HOME, SLG_HOME_USB, 0xFF) && app_link.usb_flip == 1);
    let_go(KC_LEFT);
    frames(1);
    app_link.usb_flip = 0;
    sent_n = 0;
    held(KC_RIGHT);
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && key(ACT_OCT_UP, 1) == 1 && sent_n == 0);
    frames(100);
    CHECK(sent_n == 0 && app_link.usb_flip == 0);
    let_go(KC_RIGHT);
    frames(1);
    held(KC_LEFT);
    CHECK(key(ACT_DIAL_CHANGE, -1) == 1);         /* a hold OFF */
    frames(30);
    held(KC_RIGHT);
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1);          /* RIGHT pressed too: toward ON, shown already: the hold goes */
    draw(0);
    CHECK(!at(1, LC_BAR_Y, "DEV MODE"));
    frames(100);
    CHECK(sent_n == 0 && app_link.usb_flip == 0);
    let_go(KC_LEFT);
    let_go(KC_RIGHT);
    frames(1);

    /* any other row steps at once, marks nothing, shows no ring */
    app_link.usb_flip = 0;
    key(ACT_TEMPO, 1);                            /* the SCREEN tab, on COLOR */
    sent_n = 0;
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent(SLC_PAGE, SLG_B_HOME, 0, 1) && app_link.usb_flip == 0);
    draw(0);
    CHECK(!at(1, LC_BAR_Y, "DEV MODE"));
    frames(120);                                  /* no hold runs: nothing else goes out */
    CHECK(sent_n == 1);

    /* the ring full: the confirmed step goes nowhere, no flip marked */
    key(ACT_TEMPO, -1);                           /* SYSTEM again, on ABOUT */
    CHECK(key(ACT_DIAL_NEXT, 0) == 1);            /* the DEV MODE row */
    sent_n = 0;
    app_link.usb_flip = 0;
    app_link.send = cap_full;
    held(KC_LEFT);
    CHECK(key(ACT_DIAL_CHANGE, -1) == 1 && sent_n == 0);  /* the press starts the hold (ON shown: LEFT holds) */
    frames(100);                                  /* 2 s: HOLD_DONE, the send refused */
    CHECK(sent_n == 0 && app_link.usb_flip == 0);
    app_link.send = cap;
    let_go(KC_LEFT);
    frames(1);
}

/* 0 on ABOUT opens ABOUT; 1 or BREAK there goes back to the SYSTEM tab of HOME, which waits for a new image */
static void test_about_opens_and_returns(void)
{
    live();
    key(ACT_TEMPO, -1);
    CHECK(key(ACT_OCT_UP, 0) == 1 && app_screen == SCREEN_ABOUT && sent_n == 0);
    post_empty();
    home_leave();
    draw(1);
    CHECK(at(HM_TITLE_X, LC_BAR_Y, "ABOUT") && name_is(AB_NAME_X, AB_NAME_Y, "NEXTBOX", PAL_WHITE));
    /* the keys of HOME are taken and do nothing (for main they would change the tempo, a TRACKS dial, the octave) */
    CHECK(key(ACT_TEMPO, 1) == 1 && key(ACT_TEMPO, -10) == 1 && key(ACT_DIAL_CHANGE, 1) == 1);
    CHECK(key(ACT_DIAL_CHANGE, -1) == 1 && key(ACT_DIAL_PREV, 0) == 1 && key(ACT_DIAL_NEXT, 0) == 1);
    CHECK(key(ACT_OCT_UP, 0) == 1 && app_screen == SCREEN_ABOUT && sent_n == 0);
    CHECK(key(ACT_PLAY, 0) == 0 && key(ACT_REC, 0) == 0 && key(ACT_TRACK, 1) == 0 && key(ACT_MENU, 0) == 0);
    CHECK(key(ACT_OCT_DN, 0) == 1 && app_screen == SCREEN_HOME);
    home_leave();
    snap();
    draw(1);
    CHECK(at(HM_TITLE_X, LC_BAR_Y, "HOME") && !at(69, LC_BAR_Y, "SYSTEM"));   /* the frame until the image of HOME */
    post();
    draw(0);
    CHECK(at(69, LC_BAR_Y, "SYSTEM 4/4") && at_pal(HM_NAME_X, HM_ROW_Y(0), "ABOUT", PAL_WHITE));
    CHECK(tall_is(HM_TAB_X, HM_TAB_Y, "SCREEN", PAL_G3));  /* its tiles, which ABOUT used, defined again */
    CHECK(key(ACT_OCT_UP, 0) == 1 && app_screen == SCREEN_ABOUT);
    draw(1);
    CHECK(key(ACT_HOME, 0) == 1 && app_screen == SCREEN_HOME);
    home_open();                                          /* S+BREAK on HOME: nothing */
    CHECK(app_screen == SCREEN_HOME);
    post();
    draw(1);
    CHECK(at(69, LC_BAR_Y, "SYSTEM 4/4"));
    app_screen = SCREEN_ABOUT;                            /* S+BREAK on ABOUT: HOME, its tab kept */
    home_open();
    CHECK(app_screen == SCREEN_HOME);
    post();
    draw(1);
    CHECK(at(69, LC_BAR_Y, "SYSTEM 4/4"));
    app_screen = SCREEN_PAGES;                            /* from elsewhere: the first tab */
    home_open();
    post();
    draw(1);
    CHECK(at(69, LC_BAR_Y, "SCREEN 1/4"));
}

/* ABOUT in the order of row 176 as the owner changed it at O2 (design B, without FOR THE SPECTRUM NEXT): NEXTBOX at
 * 2 x and the lines of the project beside the logo, a rule, the lines of SLOOP, Felucca dim; the line of its keys */
static void test_about_text_order(void)
{
    uint8_t x, y, amb;

    CHECK(AB_LOGO_X == 2 && AB_LOGO_Y == 3 && AB_NAME_X == 16 && AB_NAME_Y == 3 && AB_BACK_Y == 30);
    fresh_view();
    for (amb = 0; amb < 2; amb++) {
        v.theme = amb ? TH_GREEN : TH_MONO;               /* the addresses in TH_TITLE: G4 in MONO, TH_S2 else */
        app_screen = SCREEN_ABOUT;
        clear();
        draw(1);
        CHECK(at_pal(HM_TITLE_X, LC_BAR_Y, "ABOUT", PAL_G4) && host_ch[LC_RULE_Y][5] == TL_RULE);
        CHECK(name_is(16, 3, "NEXTBOX", PAL_WHITE));
        CHECK(line_is(16, 6, "BY OREST KULIK", PAL_G4));
        CHECK(line_is(16, 7, "NEXTBOX.NISDOM.COM", TH_TITLE(v.theme)));
        CHECK(line_is(16, 8, "GPL-3.0, NO WARRANTY", PAL_G4));
        for (x = 0; x < SCR_W; x++)
            CHECK((host_ch[12][x] == TL_RULE) == (x >= 2 && x < 78));
        CHECK(line_is(2, 14, "BASED ON SLOOP FOR THE M-VAVE FM-1 BY ISOD89", PAL_G4));
        CHECK(line_is(2, 15, "GITHUB.COM/ISOD89/SLOOP-FM1", TH_TITLE(v.theme)));
        CHECK(line_is(2, 17, "SLOOP IS BASED ON FELUCCA BY LEO KUROSHITA, HUGELTON INSTRUMENTS", PAL_G3));
        CHECK(line_is(2, 30, "1 OR BREAK BACK", PAL_G3));
        for (y = 0; y < SCR_H; y++) {
            CHECK(strstr(host_row(y), "SPECTRUM") == 0);  /* the line the owner dropped at O2 */
            if (y == 2 || y == 5 || y == 9 || y == 11 || y == 13 || y == 16 || (y >= 18 && y < 30) || y == 31)
                CHECK(line_is(0, y, "", PAL_WHITE));
        }
    }
}

/* ABOUT row 10, the names column, dim: VERSION and the version of this build in capitals (nb_release.h, the one
 * nextboxd and the payload get), cut at 40 characters */
static void test_about_shows_version(void)
{
    char want[64];

    snprintf(want, sizeof want, "VERSION %s", NB_VERSION_UC);
    want[40] = 0;
    fresh_view();
    app_screen = SCREEN_ABOUT;
    clear();
    draw(1);
    CHECK(line_is(AB_NAME_X, 10, want, PAL_G3));
    CHECK(strlen(NB_VERSION_UC) > 0 && strspn(NB_VERSION_UC, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-_") ==
          strlen(NB_VERSION_UC));
}

/* The logo: 12 x 6 cells from (AB_LOGO_X, AB_LOGO_Y), cell i the tile HM_TLOGO + NB_LOGO_MAP[i], each of the unique
 * tiles of nextbox_logo.h defined, in its own style; nothing right of it before NEXTBOX, nothing under it */
static void test_logo_tiles_placed(void)
{
    uint8_t t, x, y, k;

    CHECK(NB_LOGO_W == 12 && NB_LOGO_H == 6 && NB_LOGO_NCOL <= 8 && NB_LOGO_NT < 72);
    fresh_view();
    app_screen = SCREEN_ABOUT;
    clear();
    draw(1);
    for (y = 0; y < NB_LOGO_H; y++)
        for (x = 0; x < NB_LOGO_W; x++) {
            k = NB_LOGO_MAP[NB_LOGO_W * y + x];
            CHECK(k < NB_LOGO_NT);
            CHECK(host_ch[AB_LOGO_Y + y][AB_LOGO_X + x] == HM_TLOGO + k);
            CHECK(host_pal[AB_LOGO_Y + y][AB_LOGO_X + x] == HM_LOGO_PAL);
        }
    for (t = 0; t < NB_LOGO_NT; t++)
        CHECK(memcmp(host_tdef[HM_TLOGO + t], NB_LOGO_TILES + 32 * t, 32) == 0);
    for (y = AB_LOGO_Y; y < AB_LOGO_Y + NB_LOGO_H; y++)
        for (x = AB_LOGO_X + NB_LOGO_W; x < AB_NAME_X; x++)
            CHECK(host_ch[y][x] == 0);
    for (x = 0; x < SCR_W; x++)
        CHECK(host_ch[AB_LOGO_Y + NB_LOGO_H][x] == 0 || x >= AB_NAME_X);
    /* its colours, in its style after the styles of the theme (the palette writes, scr_host.c host_nr) */
    for (k = 0; k < NB_LOGO_NCOL; k++)
        CHECK(host_palx_on[HM_LOGO_PAL << 4 | k] && host_palx[HM_LOGO_PAL << 4 | k] == NB_LOGO_RGB[k]);
}

/* The tiles of ABOUT: NEXTBOX the app font doubled across and down (24 tiles, X drawn twice from one set), the logo
 * after it, both within 163..255 and apart; every tile of the screen past the app tiles one of them, and ABOUT
 * defines no other (not the quadrants of the big text, nor the knob bar) */
static void test_about_tiles(void)
{
    static uint8_t keep[256][32];
    uint8_t x, y, t, used[256];
    uint16_t n = 0, i;

    CHECK(AB_NAME_NT == 6);
    CHECK(HM_TNAME >= TL_COUNT && HM_TNAME + 4 * AB_NAME_NT <= HM_TLOGO && HM_TLOGO + NB_LOGO_NT <= 256);
    CHECK(4 * AB_NAME_NT + NB_LOGO_NT <= 93);
    fresh_view();
    app_screen = SCREEN_ABOUT;
    clear();
    memset(host_tdef, 0xA5, sizeof host_tdef);
    memcpy(keep, host_tdef, sizeof keep);
    draw(1);
    CHECK(name_is(AB_NAME_X, AB_NAME_Y, "NEXTBOX", PAL_WHITE));
    CHECK(host_ch[AB_NAME_Y][AB_NAME_X + 4] == host_ch[AB_NAME_Y][AB_NAME_X + 12]);   /* the two X: one set */
    memset(used, 0, sizeof used);
    for (y = 0; y < SCR_H; y++)
        for (x = 0; x < SCR_W; x++) {
            t = host_ch[y][x];
            if (t < TL_COUNT)
                continue;
            CHECK((t >= HM_TNAME && t < HM_TNAME + 4 * AB_NAME_NT) ||
                  (t >= HM_TLOGO && (int)t - HM_TLOGO < NB_LOGO_NT));
            used[t] = 1;
        }
    for (i = HM_TNAME; i < HM_TNAME + 4 * AB_NAME_NT; i++)
        n += used[i];
    CHECK(n == 24);
    for (i = TL_COUNT; i < 256; i++)
        if (!(i >= HM_TNAME && i < HM_TNAME + 4 * AB_NAME_NT) && !(i >= HM_TLOGO && i < HM_TLOGO + NB_LOGO_NT))
            CHECK(memcmp(host_tdef[i], keep[i], 32) == 0);
}

/* The drawing hook of a switch between HOME and ABOUT (row 174): at each row write, a cell that still shows the tile
 * it showed before the draw, a tile the screen defines (TL_COUNT and up), whose definition changed since, is marked
 * (hk_sus); it is a wrong glyph shown when the cell is then rewritten with another tile (hk_end). A cell that keeps
 * its tile shows the new definition, which is the new screen. */
static uint8_t hk_ch0[SCR_H][SCR_W], hk_sus[SCR_H][SCR_W], hk_t0[256][32];

static void hk(void)
{
    uint8_t x, y, t;

    for (y = 0; y < SCR_H; y++)
        for (x = 0; x < SCR_W; x++) {
            t = host_ch[y][x];
            if (t >= TL_COUNT && t == hk_ch0[y][x] && memcmp(host_tdef[t], hk_t0[t], 32))
                hk_sus[y][x] = 1;
        }
}

/* The cells of the screen before that use tiles lo .. hi - 1 */
static uint32_t hk_start(uint8_t lo, uint8_t hi)
{
    uint8_t x, y;
    uint32_t n = 0;

    memcpy(hk_ch0, host_ch, sizeof hk_ch0);
    memcpy(hk_t0, host_tdef, sizeof hk_t0);
    memset(hk_sus, 0, sizeof hk_sus);
    for (y = 0; y < SCR_H; y++)
        for (x = 0; x < SCR_W; x++)
            n += host_ch[y][x] >= lo && host_ch[y][x] < hi;
    host_hook = hk;
    return n;
}

static uint32_t hk_end(void)
{
    uint8_t x, y;
    uint32_t n = 0;

    hk();
    host_hook = 0;
    for (y = 0; y < SCR_H; y++)
        for (x = 0; x < SCR_W; x++)
            n += hk_sus[y][x] && host_ch[y][x] != hk_ch0[y][x];
    return n;
}

/* HOME and ABOUT share tiles 164..187 (the quadrants and the first medium glyphs of HOME, NEXTBOX of ABOUT): on a
 * switch either way, no cell of the screen before shows one of them redefined before it is rewritten */
static void test_switch_shows_no_wrong_glyph(void)
{
    live();
    key(ACT_TEMPO, -1);                                   /* SYSTEM: the tab line in tiles 179.. */
    draw(0);
    CHECK(tall_is(HM_TAB_X, HM_TAB_Y, "SCREEN", PAL_G3));
    CHECK(hk_start(HM_TNAME, HM_TNAME + 4 * AB_NAME_NT) > 0);
    CHECK(key(ACT_OCT_UP, 0) == 1 && app_screen == SCREEN_ABOUT);
    home_leave();
    draw(1);
    CHECK(hk_end() == 0);
    CHECK(name_is(AB_NAME_X, AB_NAME_Y, "NEXTBOX", PAL_WHITE));
    CHECK(hk_start(HM_TNAME, HM_TNAME + 4 * AB_NAME_NT) == 4 * 7);   /* NEXTBOX */
    CHECK(key(ACT_OCT_DN, 0) == 1 && app_screen == SCREEN_HOME);
    home_leave();
    draw(1);                                              /* ABOUT stays until the image */
    post();
    draw(0);
    CHECK(hk_end() == 0);
    CHECK(tall_is(HM_TAB_X, HM_TAB_Y, "SCREEN", PAL_G3) && at(69, LC_BAR_Y, "SYSTEM 4/4"));
    /* a theme on HOME draws in full with its own tiles: nothing to hide, nothing blanked meanwhile */
    v.theme = TH_GREEN;
    hk_start(0, 0);
    draw(0);
    CHECK(hk_end() == 0 && tall_is(HM_TAB_X, HM_TAB_Y, "SCREEN", PAL_G3) && host_styles != scr_styles_m2);
}

/* The note keys do not play on HOME and ABOUT (HOME_KL): the ISR notes off, and 1 and 0 still close and open */
static void test_notes_off_in_home(void)
{
    act_t a;

    kbd_flags = KBD_F_NOTES;
    keys_layer(HOME_KL);
    CHECK(!(kbd_flags & KBD_F_NOTES));
    a = keys_action(KC_1, 0, 0);
    CHECK(a.k == ACT_OCT_DN);
    a = keys_action(KC_0, 0, 0);
    CHECK(a.k == ACT_OCT_UP);
    a = keys_action(KC_SPACE, 0, 0);
    CHECK(a.k == ACT_PLAY);
    a = keys_action(KC_Z, 0, 0);
    CHECK(a.k == ACT_PIANO);                              /* a note key: no note, and HOME takes nothing */
    live();
    CHECK(home_tab_key(a, 0) == 0 && sent_n == 0 && app_screen == SCREEN_HOME);
    keys_layer(KL_NONE);
    CHECK(kbd_flags & KBD_F_NOTES);
}

/* A new value writes only its cells; the same image again writes nothing */
static void test_value_change_rewrites_only_its_cells(void)
{
    uint8_t y = (uint8_t)(HM_ROW_Y(0) + HM_VAL_DY);

    live();
    snap();
    post();
    draw(0);
    CHECK(host_cells == 0);
    home_image("GREEN");
    post();
    draw(0);
    CHECK(big_is(HM_K_X, y, "GREEN", PAL_WHITE));
    CHECK(host_cells > 0 && host_cells == changed() && changed_inside(HM_K_X, y, HM_FRAME_X1 - 1, (uint8_t)(y + 3)));
    snap();
    draw(0);
    CHECK(host_cells == 0);
}

/* COLOR: a full draw loads the styles of the theme of the state; a new theme draws again with them; the labels move
 * to the style of step 2; leaving for a screen without a theme loads scr_styles_m2 */
static void test_theme_follows_state(void)
{
    live();
    CHECK(host_styles == scr_styles_m2);
    key(ACT_TEMPO, 1);
    key(ACT_TEMPO, 1);
    draw(0);
    CHECK(at_pal(HM_NAME_X, HM_ROW_Y(1), "DRUM PREVIEW", PAL_G3));
    v.theme = TH_GREEN;
    draw(0);
    CHECK(host_styles != scr_styles_m2 && host_styles[PAL_G4].ink == SCR_RGB(3, 7, 4));
    CHECK(at_pal(HM_NAME_X, HM_ROW_Y(1), "DRUM PREVIEW", TH_S2) && at_pal(72, LC_BAR_Y, "SEQ 3/4", TH_S2));
    app_screen = SCREEN_ABOUT;                            /* to ABOUT: the theme stays */
    home_leave();
    CHECK(host_styles != scr_styles_m2);
    app_screen = SCREEN_TRACKS;
    home_leave();
    CHECK(host_styles == scr_styles_m2);
}

/* The messages (NOT YET, DRUM TRACK, SLOOP, the file job) over row 0 for 1.5 s, NO PI until it goes, on both */
static void test_messages(void)
{
    uint8_t i;

    live();
    home_help("NOT YET");
    draw(0);
    CHECK(row_is(LC_BAR_Y, "NOT YET") && host_pal[LC_BAR_Y][1] == PAL_WHITE);
    for (i = 0; i < 80; i++)
        draw(0);
    CHECK(at(HM_TITLE_X, LC_BAR_Y, "HOME"));
    home_status("NO PI: NEXTBOXD NOT RUNNING");
    draw(0);
    CHECK(row_is(LC_BAR_Y, "NO PI: NEXTBOXD NOT RUNNING"));
    app_screen = SCREEN_ABOUT;
    draw(1);
    CHECK(row_is(LC_BAR_Y, "NO PI: NEXTBOXD NOT RUNNING"));
    home_status(0);
    home_help("DRUM TRACK");
    draw(0);
    CHECK(row_is(LC_BAR_Y, "DRUM TRACK"));
    home_help(0);
    draw(0);
    CHECK(at(HM_TITLE_X, LC_BAR_Y, "ABOUT"));
}

int main(void)
{
    RUN(test_tabs_and_rows_from_image);
    RUN(test_tab_keys);
    RUN(test_row_step_sends_page_cmd);
    RUN(test_usb_row_marks_the_flip);
    RUN(test_about_opens_and_returns);
    RUN(test_about_text_order);
    RUN(test_about_shows_version);
    RUN(test_logo_tiles_placed);
    RUN(test_about_tiles);
    RUN(test_switch_shows_no_wrong_glyph);
    RUN(test_notes_off_in_home);
    RUN(test_value_change_rewrites_only_its_cells);
    RUN(test_theme_follows_state);
    RUN(test_messages);
    T_DONE();
}
