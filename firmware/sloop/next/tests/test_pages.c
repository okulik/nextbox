/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of pages.c (the generic card screen of plan 5b) and pg_fetch (applink.c) through the host screen
 * (scr_host.c) and the host second bulk page (host_bulk1: bulk slot 4 at its start). The images are made here from
 * the format of proto/sloop_page.h, as the Pi writes them. Since task 5 the screen is live: opened from the keys
 * (pages_go), its frame walked and stepped (SLC_PAGE, one a frame), the drum track rules (pages_follow). */
#include <stdint.h>
#include <string.h>
#include "t.h"
#include "scr_host.h"
#include "kbd.h"
#include "bulk.h"
#include "../../../../platform/proto/slnx.h"
#include "../../proto/sloop_page.h"
#include "../../proto/sloop_cmd.h"
#include "../pages.h"
#include "../applink.h"
#include "../layout.h"
#include "../cards.h"
#include "../mouse.h"
#include "../theme.h"

/* What kbd.asm owns on the Next: the octave the status bar shows, the selected track */
uint8_t kbd_track, kbd_base = 48;
/* What cards.c and main.c own on the Next: the screen to show, the link the steps and views go through */
uint8_t app_screen;
al_t app_link;

static sl_view_t v;

/* ---- images ---- */

static uint8_t im[SLG_MAX];

static uint16_t im_len(void)
{
    return (uint16_t)SLG_CARD(im[SLG_H_NCARDS]);
}

static uint8_t *cd(uint8_t c)
{
    return im + SLG_CARD(c);
}

static void text(uint8_t *f, const char *s, uint8_t n)
{
    memset(f, 0, n);
    memcpy(f, s, strlen(s) < n ? strlen(s) : n);
}

/* An image of button btn with n cards, every place empty */
static void mk(uint8_t btn, uint8_t n)
{
    uint8_t c, i;

    memset(im, 0, sizeof im);
    im[SLG_H_VER] = SLG_VER;
    im[SLG_H_BTN] = btn;
    im[SLG_H_NCARDS] = n;
    for (c = 0; c < n; c++)
        for (i = 0; i < SLG_NVALS_MAX; i++)
            cd(c)[SLG_C_VAL(i) + SLG_V_FLAGS] = SLG_VF_EMPTY;
}

static void title(uint8_t c, const char *t, uint8_t graph, uint8_t flags)
{
    text(cd(c) + SLG_C_TITLE, t, SLG_TITLE_LEN);
    cd(c)[SLG_C_GRAPH] = graph;
    cd(c)[SLG_C_FLAGS] = flags;
}

static void val(uint8_t c, uint8_t i, const char *l, const char *t, const char *u)
{
    uint8_t *p = cd(c) + SLG_C_VAL(i);

    text(p + SLG_V_LABEL, l, SLG_LABEL_LEN);
    text(p + SLG_V_TEXT, t, SLG_TEXT_LEN);
    text(p + SLG_V_UNIT, u, SLG_UNIT_LEN);
    p[SLG_V_FLAGS] = 0;
    if (cd(c)[SLG_C_NVALS] < i + 1)
        cd(c)[SLG_C_NVALS] = (uint8_t)(i + 1);
}

/* The widest text and unit of value i of card c (SLG_VF_TMAX, SLG_VF_UMAX), as the Pi sends them */
static void wide(uint8_t c, uint8_t i, uint8_t t, uint8_t u)
{
    uint8_t *f = cd(c) + SLG_C_VAL(i) + SLG_V_FLAGS;

    *f = (uint8_t)((*f & (SLG_VF_EMPTY | SLG_VF_ACTION)) | t << SLG_VF_TMAX_SHIFT | u << SLG_VF_UMAX_SHIFT);
}

/* Every card titled T0, T1 ... with four values (L0 .. L3, 12 MS) */
static void fill(uint8_t btn, uint8_t n)
{
    char t[3] = "T0", l[3] = "L0";
    uint8_t c, i;

    mk(btn, n);
    for (c = 0; c < n; c++) {
        t[1] = (char)(48 + c);
        title(c, t, SLG_GR_NONE, 0);
        for (i = 0; i < 4; i++) {
            l[1] = (char)(48 + i);
            val(c, i, l, "12", "MS");
        }
    }
}

/* The mockup screen 1: ENV and ENV DEST, the envelope a ramp up and down */
static void env(void)
{
    uint8_t j, *g;

    mk(SLG_B_ENV, 2);
    title(0, "ENV", SLG_GR_CURVE, 0);
    val(0, 0, "ATK", "1.0", "MS");
    val(0, 1, "DEC", "78", "MS");
    val(0, 2, "SUS", "55", "%");
    val(0, 3, "REL", "4.3", "MS");
    g = cd(0) + SLG_C_GDATA;
    for (j = 0; j < SLG_GDATA_LEN; j++)
        g[j] = (uint8_t)(j < 16 ? 4 * j : 4 * (31 - j));
    title(1, "ENV DEST", SLG_GR_NONE, 0);
    val(1, 0, "FLT", "+68", "%");
    val(1, 1, "PIT", "0", "%");
    val(1, 2, "SHP", "0", "%");
    val(1, 3, "ESYNC", "OFF", "");
}

/* The mockup screen 3: FX with its sends, SLICER with its pattern, DLY and REV/CHO of the song */
static void fx(void)
{
    uint8_t *g;

    fill(SLG_B_FX, 7);
    title(0, "FX", SLG_GR_BARS, 0);
    g = cd(0) + SLG_C_GDATA;
    g[0] = 4;
    g[1] = 5;
    g[2] = 0;
    g[3] = 12;
    g[4] = 10;
    title(1, "FILTER", SLG_GR_NONE, 0);
    memset(cd(1) + SLG_C_VAL(1), 0, 3 * SLG_VAL_LEN);
    cd(1)[SLG_C_VAL(1) + SLG_V_FLAGS] = cd(1)[SLG_C_VAL(2) + SLG_V_FLAGS] = SLG_VF_EMPTY;
    cd(1)[SLG_C_VAL(3) + SLG_V_FLAGS] = SLG_VF_EMPTY;
    cd(1)[SLG_C_NVALS] = 1;
    val(1, 0, "FILT", "LP25", "%");
    title(2, "SLICER", SLG_GR_PATTERN, 0);
    g = cd(2) + SLG_C_GDATA;
    g[0] = 0x49;
    g[1] = 0x52;
    g[2] = 5;
    g[3] = 1;
    g[4] = 95;
    title(3, "INSERT", SLG_GR_NONE, 0);
    title(4, "INSERT 2", SLG_GR_NONE, 0);
    title(5, "DLY", SLG_GR_NONE, SLG_CF_GLOBAL);
    title(6, "REV/CHO", SLG_GR_NONE, SLG_CF_GLOBAL);
}

/* ---- the slot ---- */

static uint8_t seqn;

/* The image into bulk slot 4 as the Pi writes it: data, length, version, then an even seq */
static void post(void)
{
    uint8_t *s = host_bulk1;
    uint16_t n = im_len();

    s[SLNX_SLOT_SEQ] = (uint8_t)(seqn + 1);
    memcpy(s + SLNX_BULK_HDR, im, n);
    s[SLNX_SLOT_VER] = SLG_VER;
    s[SLNX_SLOT_LEN] = (uint8_t)n;
    s[SLNX_SLOT_LEN + 1] = (uint8_t)(n >> 8);
    seqn = (uint8_t)(seqn + 2);
    if (!seqn)
        seqn = 2;
    s[SLNX_SLOT_SEQ] = seqn;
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
}

/* Cells that differ from the snapshot */
static uint32_t changed(void)
{
    uint32_t n = 0;
    uint8_t x, y;

    for (y = 0; y < SCR_H; y++)
        for (x = 0; x < SCR_W; x++)
            n += host_ch[y][x] != snap_ch[y][x] || host_pal[y][x] != snap_pal[y][x];
    return n;
}

/* 1 when every cell that differs from the snapshot is inside r */
static int changed_inside(const pg_rect_t *r)
{
    uint8_t x, y;

    for (y = 0; y < SCR_H; y++)
        for (x = 0; x < SCR_W; x++)
            if ((host_ch[y][x] != snap_ch[y][x] || host_pal[y][x] != snap_pal[y][x]) &&
                (x < r->x || x >= r->x + r->w || y < r->y || y >= r->y + r->h))
                return 0;
    return 1;
}

/* The columns that differ from the snapshot: their count, and the last in *x */
static uint8_t changed_cols(uint8_t *col)
{
    uint8_t x, y, n = 0, d;

    for (x = 0; x < SCR_W; x++) {
        for (d = 0, y = 0; y < SCR_H; y++)
            d |= host_ch[y][x] != snap_ch[y][x] || host_pal[y][x] != snap_pal[y][x];
        if (d) {
            n++;
            *col = x;
        }
    }
    return n;
}

static int at(uint8_t x, uint8_t y, const char *s)
{
    return strncmp(host_row(y) + x, s, strlen(s)) == 0;
}

static void open_on_clear(uint8_t btn)
{
    clear();
    pages_open(btn);
}

static void draw(void)
{
    pages_draw(&v, 0);
}

static void fresh_view(void)
{
    uint8_t k;

    memset(&v, 0, sizeof v);
    v.bpm = 101;
    v.theme = TH_MONO;                /* the default of SLOOP */
    for (k = 0; k < 4; k++) {
        v.trk[k].engine = k;
        v.trk[k].slen = 16;
        v.trk[k].pos = -1;
    }
}

/* ---- pg_fetch ---- */

static void tear(void)
{
    host_bulk1[SLNX_SLOT_SEQ] = (uint8_t)(host_bulk1[SLNX_SLOT_SEQ] + 1);   /* the Pi started writing again */
}

static void test_fetch_rejects_odd_and_moved(void)
{
    static uint8_t dst[SLG_MAX];
    uint8_t seq = 0, y;
    pg_rect_t r;

    env();
    post();
    host_bulk1[SLNX_SLOT_SEQ] |= 1;                       /* being written */
    memset(dst, 0xAA, sizeof dst);
    CHECK(pg_fetch(dst, SLG_MAX, &seq) == 0);
    CHECK(seq == 0 && dst[0] == 0xAA);
    host_bulk1[SLNX_SLOT_SEQ] &= 0xFE;                    /* done */
    CHECK(pg_fetch(dst, SLG_MAX, &seq) == 1);
    CHECK(seq == host_bulk1[SLNX_SLOT_SEQ] && memcmp(dst, im, im_len()) == 0);
    CHECK(pg_fetch(dst, SLG_MAX, &seq) == 0);             /* the same seq: nothing new */
    y = seq;
    post();
    bk_test_mid = tear;                                   /* the seq moves during the copy */
    CHECK(pg_fetch(dst, SLG_MAX, &seq) == 0);
    bk_test_mid = 0;
    CHECK(seq == y);                                      /* not taken: read again once written */

    /* on the screen: a torn copy keeps what was drawn */
    fresh_view();
    open_on_clear(SLG_B_ENV);
    env();
    post();
    draw();
    CHECK(at(2, 2, "ENV") && pages_rect(1, &r));
    snap();
    host_cells = 0;
    val(0, 1, "DEC", "99", "MS");
    post();
    bk_test_mid = tear;
    draw();
    bk_test_mid = 0;
    CHECK(host_cells == 0 && changed() == 0);
    host_bulk1[SLNX_SLOT_SEQ] &= 0xFE;                    /* the Pi finished it: drawn now */
    host_bulk1[SLNX_SLOT_SEQ] = (uint8_t)(host_bulk1[SLNX_SLOT_SEQ] + 2);
    draw();
    CHECK(host_cells > 0 && changed_inside(&r));
}

static void test_fetch_ignores_seq0(void)
{
    static uint8_t dst[SLG_MAX];
    uint8_t seq = 0;

    env();
    post();
    host_bulk1[SLNX_SLOT_SEQ] = 0;                        /* cleared at attach */
    memset(dst, 0xAA, sizeof dst);
    CHECK(pg_fetch(dst, SLG_MAX, &seq) == 0 && dst[0] == 0xAA);
    fresh_view();
    open_on_clear(SLG_B_ENV);
    pages_draw(&v, 1);
    draw();
    CHECK(host_cells == 0);
    /* an empty image (the Pi on a view with no page) copies nothing, and nothing is drawn */
    post();
    host_bulk1[SLNX_SLOT_LEN] = host_bulk1[SLNX_SLOT_LEN + 1] = 0;
    CHECK(pg_fetch(dst, SLG_MAX, &seq) == 1 && dst[0] == 0xAA);
    draw();
    CHECK(host_cells == 0);
}

static void test_image_of_other_button_ignored(void)
{
    fresh_view();
    open_on_clear(SLG_B_ENV);
    fx();                                                 /* FX, still in the slot from the screen before */
    post();
    pages_draw(&v, 1);
    draw();
    CHECK(host_cells == 0);
    env();
    post();
    draw();
    CHECK(host_cells > 0 && at(2, 2, "ENV"));
    snap();
    host_cells = 0;
    fx();
    post();
    draw();
    CHECK(host_cells == 0 && changed() == 0);
}

static void test_first_draw_waits_for_image(void)
{
    uint8_t before[TL_COUNT][32];

    memset(host_tdef, 0x5A, sizeof host_tdef);
    memcpy(before, host_tdef, sizeof before);
    fresh_view();
    host_bulk1[SLNX_SLOT_SEQ] = 0;
    open_on_clear(SLG_B_ENV);
    memset(host_ch, 7, sizeof host_ch);                   /* the screen before */
    snap();
    pages_draw(&v, 1);
    draw();
    draw();
    CHECK(host_cells == 0 && changed() == 0);
    CHECK(memcmp(host_tdef[PG_TBOX3], before[0], 32) == 0);   /* no tile defined yet either */
    env();
    post();
    draw();
    CHECK(host_cells > 0 && at(2, 2, "ENV"));
    CHECK(memcmp(host_tdef, before, sizeof before) == 0);     /* nothing below TL_COUNT */
}

/* The title of each card at its place, for every layout: x0 + 2 on the top border y0 */
typedef struct { uint8_t btn, n, xy[7][2]; } lay_t;
static const lay_t LAYS[] = {
    { SLG_B_ENV, 2, { { 0, 2 }, { 46, 2 } } },
    { SLG_B_LFO, 3, { { 0, 2 }, { 0, 16 }, { 54, 2 } } },
    { SLG_B_FX, 7, { { 0, 2 }, { 28, 2 }, { 42, 2 }, { 0, 15 }, { 25, 15 }, { 37, 15 }, { 57, 15 } } },
    { SLG_B_FX, 6, { { 0, 2 }, { 16, 2 }, { 0, 15 }, { 25, 15 }, { 37, 15 }, { 57, 15 } } },
    { SLG_B_SEL, 2, { { 0, 2 }, { 40, 2 } } },
    { SLG_B_EDIT, 5, { { 0, 2 }, { 40, 2 }, { 0, 19 }, { 27, 19 }, { 54, 19 } } },
    { SLG_B_EDIT, 4, { { 0, 2 }, { 40, 2 }, { 0, 19 }, { 40, 19 } } },
    { SLG_B_ARP, 2, { { 0, 2 }, { 40, 2 } } },
    { SLG_B_GLO, 5, { { 0, 2 }, { 40, 2 }, { 0, 19 }, { 27, 19 }, { 54, 19 } } },
};
#define NLAYS (sizeof LAYS / sizeof LAYS[0])

static const char *const BTN[] = { "ENV", "LFO", "FX", "SEL", "EDIT", "ARP", "GLO" };

static void test_layout_per_button(void)
{
    char t[3] = "T0", pg[16] = "0 PAGES  T0";
    uint8_t k, c, x, y;
    uint16_t left;
    pg_rect_t r;

    fresh_view();
    for (k = 0; k < NLAYS; k++) {
        open_on_clear(LAYS[k].btn);
        memset(host_ch, 95, sizeof host_ch);              /* every cell a square in PAL_MSG: what is not drawn */
        memset(host_pal, PAL_MSG, sizeof host_pal);
        fill(LAYS[k].btn, LAYS[k].n);
        post();
        draw();
        for (c = 0; c < LAYS[k].n; c++) {
            x = LAYS[k].xy[c][0];
            y = LAYS[k].xy[c][1];
            t[1] = (char)(48 + c);
            CHECK(at((uint8_t)(x + 2), y, t));
            CHECK(host_ch[y][x] == (c ? PG_TBOX2 : PG_TBOX3));          /* the top left corner: G3 on the */
            CHECK(host_pal[y][x + 2] == (c ? PAL_G4 : PAL_WHITE));      /* card with the frame, else G2 */
            CHECK(pages_rect((uint8_t)(4 * c + 3), &r));                 /* inside the box */
            CHECK(r.x > x && r.y > y && r.w && r.h);
        }
        CHECK(!pages_rect((uint8_t)(4 * LAYS[k].n), &r));
        /* the footer: the button, its pages and the title of the card with the frame */
        pg[0] = (char)(48 + LAYS[k].n);
        CHECK(at(LC_FPAGE_X, LC_FTEXT_Y, BTN[LAYS[k].btn]) && strstr(host_row(LC_FTEXT_Y), pg) != 0);
        CHECK(at(LC_BUTTON_X, LC_BAR_Y, BTN[LAYS[k].btn]));
        /* every cell drawn: the cards cover rows 2..28, the bar and the footer the rest */
        for (left = 0, y = 0; y < SCR_H; y++)
            for (x = 0; x < SCR_W; x++)
                left += host_ch[y][x] == 95 && host_pal[y][x] == PAL_MSG;
        CHECK(left == 0);
    }
}

static void test_value_change_rewrites_only_its_cells(void)
{
    pg_rect_t r;
    uint8_t i;
    static const char *const TXT[] = { "100", "7", "1/16D", "-12.0" };
    static const char *const LBL[] = { "FLT", "PIT", "SHP", "ESYNC" };

    fresh_view();
    open_on_clear(SLG_B_ENV);
    env();
    post();
    draw();
    for (i = 0; i < 4; i++) {
        snap();
        host_cells = host_calls = 0;
        val(1, i, LBL[i], TXT[i], i == 3 ? "" : "%");
        post();
        draw();
        CHECK(pages_rect((uint8_t)(4 + i), &r));
        CHECK(host_cells > 0 && host_cells == changed());
        CHECK(changed_inside(&r));
        CHECK(host_calls == r.h + 3u);                    /* a call a row of its quarter, and the bar and footer */
    }
    /* the same image again: nothing written */
    snap();
    host_cells = 0;
    post();
    draw();
    CHECK(host_cells == 0);
}

static void test_graph_column_only(void)
{
    uint8_t col = 0;
    pg_rect_t r;

    fresh_view();
    open_on_clear(SLG_B_FX);
    fx();
    post();
    draw();
    snap();
    host_cells = 0;
    cd(0)[SLG_C_GDATA + 3] = 40;                          /* the third send */
    post();
    draw();
    CHECK(host_cells > 0 && changed_cols(&col) == 1);
    CHECK(pages_rect(1, &r) && col >= r.x + r.w);          /* in the graph, right of the values */
    snap();
    host_cells = 0;
    cd(2)[SLG_C_GDATA] |= 0x02;                           /* SLICER step 1 on */
    post();
    draw();
    CHECK(host_cells > 0 && changed_cols(&col) == 1);
    /* the curve: one point to the top, the columns showing it change and no other */
    open_on_clear(SLG_B_ENV);
    env();
    post();
    draw();
    snap();
    host_cells = 0;
    cd(0)[SLG_C_GDATA + 20] = 63;
    post();
    draw();
    CHECK(host_cells > 0 && changed_cols(&col) <= 2);
}

static int is_tall(uint8_t t)
{
    return t >= PG_TTALL;                                 /* to 255 */
}

/* 1 when the screen shows what a_ch, a_pal, a_def held: the same cells, a tall tile by its glyph (its number may
 * differ: the cache keeps its pairs) */
static int same_screen(uint8_t a_ch[SCR_H][SCR_W], uint8_t a_pal[SCR_H][SCR_W], uint8_t a_def[256][32])
{
    uint8_t x, y, t, u;

    for (y = 0; y < SCR_H; y++)
        for (x = 0; x < SCR_W; x++) {
            t = a_ch[y][x];
            u = host_ch[y][x];
            if (a_pal[y][x] != host_pal[y][x])
                return 0;
            if (t != u && !(is_tall(t) && is_tall(u) && memcmp(a_def[t], host_tdef[u], 32) == 0))
                return 0;
            if (t == u && is_tall(t) && memcmp(a_def[t], host_tdef[u], 32))
                return 0;
        }
    return 1;
}

static void test_layout_change_full_redraw(void)
{
    static uint8_t a_ch[SCR_H][SCR_W], a_pal[SCR_H][SCR_W], a_def[256][32];

    fresh_view();
    open_on_clear(SLG_B_EDIT);
    fill(SLG_B_EDIT, 5);
    post();
    draw();
    CHECK(at(56, 19, "T4"));
    fill(SLG_B_EDIT, 4);                                  /* S+2: FM6, no FILTER card */
    title(2, "VOICE", SLG_GR_NONE, 0);
    title(3, "VOICE 2", SLG_GR_NONE, 0);
    post();
    draw();
    memcpy(a_ch, host_ch, sizeof a_ch);
    memcpy(a_pal, host_pal, sizeof a_pal);
    memcpy(a_def, host_tdef, sizeof a_def);
    CHECK(!at(56, 19, "T4") && at(42, 19, "VOICE 2"));
    /* the same as the 4 cards drawn on a clear screen */
    open_on_clear(SLG_B_EDIT);
    post();
    draw();
    CHECK(same_screen(a_ch, a_pal, a_def));
}

/* 1 when tile t is half h (0 the top, 1 the bottom) of the tall glyph of c: rows 4 h .. 4 h + 3 of its unscii
 * glyph (scr_font8), each twice, ink on paper */
static int tall_def(uint8_t t, uint8_t c, uint8_t h)
{
    const uint8_t *g = scr_font8(c) + 4 * h;
    uint8_t row, px, bit, nib;

    for (row = 0; row < 8; row++)
        for (px = 0; px < 8; px++) {
            bit = (uint8_t)((g[row / 2] >> (7 - px)) & 1);
            nib = (uint8_t)((host_tdef[t][row * 4 + px / 2] >> ((px & 1) ? 0 : 4)) & 15);
            if (nib != (bit ? ART_INK : 0))
                return 0;
        }
    return 1;
}

/* Medium text: the app font twice as tall, two tiles a character (top, bottom) from the cache of the screen; the
 * same character the same two tiles */
static void test_medium_tall_text(void)
{
    uint8_t x, y, n = 0, top[4] = { 0 };
    pg_rect_t r;

    fresh_view();
    open_on_clear(SLG_B_FX);
    fx();
    val(3, 1, "DRIVE", "A88", "");                        /* INSERT: a medium value */
    post();
    draw();
    CHECK(pages_rect(13, &r));
    for (y = r.y; y < r.y + r.h; y++)
        for (x = r.x; x < r.x + r.w; x++)
            if (is_tall(host_ch[y][x]) && !((host_ch[y][x] - PG_TTALL) & 1) && n < 4) {
                CHECK(host_ch[y + 1][x] == host_ch[y][x] + 1);          /* the bottom half under it */
                CHECK(host_pal[y][x] == PAL_G4 && host_pal[y + 1][x] == PAL_G4);
                top[n++] = host_ch[y][x];
            }
    CHECK(n == 3 && top[0] != top[1] && top[1] == top[2]);
    CHECK(tall_def(top[0], 'A', 0) && tall_def((uint8_t)(top[0] + 1), 'A', 1));
    CHECK(tall_def(top[1], '8', 0) && tall_def((uint8_t)(top[1] + 1), '8', 1));
    /* the label stays in the app font, one row */
    CHECK(strstr(host_row(r.y), "DRIVE") || strstr(host_row((uint8_t)(r.y + 1)), "DRIVE"));
}

/* More characters than the cache holds: the ones past it are drawn in the app font, on the bottom row of the two */
static void test_tall_cache_fallback(void)
{
    static const char *const V[12] = { "ABC", "DEF", "GHI", "JKL", "MNO", "PQR", "STU", "VWX", "YZ0", "123", "456",
                                       "789" };
    uint8_t c, i, x, y, used[2 * PG_NTALL] = { 0 }, n = 0, small = 0;

    fresh_view();
    open_on_clear(SLG_B_EDIT);
    fill(SLG_B_EDIT, 5);
    for (c = 2; c < 5; c++)                               /* the medium cards */
        for (i = 0; i < 4; i++)
            val(c, i, "L", V[4 * (c - 2) + i], "");
    post();
    draw();
    for (y = 19; y < 29; y++)
        for (x = 0; x < SCR_W; x++) {
            if (is_tall(host_ch[y][x]) && !used[host_ch[y][x] - PG_TTALL]) {
                used[host_ch[y][x] - PG_TTALL] = 1;
                n++;
            }
            if (host_ch[y][x] == '9' - 32 && host_ch[y - 1][x] == 0)
                small = 1;
        }
    CHECK(n == 2 * PG_NTALL);                             /* every tile of the cache in use */
    CHECK(small);                                         /* the last characters in the app font */
}

/* The drawing hook: per cell the tile it shows and the glyph that is (hk_def: a tall tile by both tiles of its pair,
 * the character), what it showed before the draw (hk_org); a cell not written again whose glyph was defined anew is
 * marked (hk_sus) */
static uint8_t hk_ch[SCR_H][SCR_W], hk_def[SCR_H][SCR_W][64], hk_org[SCR_H][SCR_W][64], hk_sus[SCR_H][SCR_W];

static void glyph_of(uint8_t t, uint8_t *d)
{
    memset(d, 0, 64);
    if (is_tall(t))
        memcpy(d, host_tdef[PG_TTALL + ((t - PG_TTALL) & 0xFE)], 64);
    else
        memcpy(d, host_tdef[t], 32);
}

static void hk(void)
{
    static uint8_t g[64];
    uint8_t x, y, t;

    for (y = 0; y < SCR_H; y++)
        for (x = 0; x < SCR_W; x++) {
            t = host_ch[y][x];
            glyph_of(t, g);
            if (t != hk_ch[y][x]) {
                hk_ch[y][x] = t;
                memcpy(hk_def[y][x], g, 64);
            } else if (is_tall(t) && memcmp(hk_def[y][x], g, 64)) {
                hk_sus[y][x] = 1;
                memcpy(hk_def[y][x], g, 64);
            }
        }
}

static void hk_start(void)
{
    uint8_t x, y;

    memcpy(hk_ch, host_ch, sizeof hk_ch);
    memset(hk_sus, 0, sizeof hk_sus);
    for (y = 0; y < SCR_H; y++)
        for (x = 0; x < SCR_W; x++) {
            glyph_of(host_ch[y][x], hk_def[y][x]);
            memcpy(hk_org[y][x], hk_def[y][x], 64);
        }
    host_hook = hk;
}

/* The cells that showed another character for a while though they show the same one after the draw (row 174: an
 * unchanged value is never drawn as another and back) */
static uint32_t hk_end(void)
{
    static uint8_t g[64];
    uint8_t x, y;
    uint32_t n = 0;

    hk();
    host_hook = 0;
    for (y = 0; y < SCR_H; y++)
        for (x = 0; x < SCR_W; x++) {
            glyph_of(host_ch[y][x], g);
            n += hk_sus[y][x] && memcmp(g, hk_org[y][x], 64) == 0;
        }
    return n;
}

/* A new header (another track), a new layout or a full draw from main keeps the tiles of the tall glyphs still
 * shown: no cell of an unchanged value shows another character meanwhile */
static void test_tall_tiles_kept(void)
{
    fresh_view();
    open_on_clear(SLG_B_FX);
    fx();
    post();
    draw();
    hk_start();
    im[SLG_H_TRACK] = 2;                                  /* another track: the whole screen again */
    val(0, 0, "L0", "XYZ", "MS");                         /* new characters first in the order of the draw */
    post();
    draw();
    CHECK(hk_end() == 0);
    hk_start();
    pages_draw(&v, 1);                                    /* main: a full draw */
    CHECK(hk_end() == 0);
    open_on_clear(SLG_B_EDIT);
    fill(SLG_B_EDIT, 5);
    post();
    draw();
    hk_start();
    fill(SLG_B_EDIT, 4);                                  /* a new layout */
    val(0, 0, "L0", "QW", "KHZ");
    post();
    draw();
    CHECK(hk_end() == 0);
}

/* A full cache: the new characters take the pairs of those the image no longer needs (the sweep), and the values
 * that stay keep theirs */
static void test_tall_sweep(void)
{
    static const char *const A[8] = { "ABC", "DEF", "GHI", "JKL", "MNO", "PQR", "STU", "VWX" };
    static const char *const B[4] = { "YZ0", "123", "456", "789" };
    uint8_t c, i, x, y, small = 0;

    fresh_view();
    open_on_clear(SLG_B_EDIT);
    fill(SLG_B_EDIT, 5);
    for (c = 2; c < 5; c++)                               /* the medium cards: 24 characters (M and S the units */
        for (i = 0; i < 4; i++)                           /* of the big cards too) */
            val(c, i, "L", c < 4 ? A[4 * (c - 2) + i] : "A", "");
    post();
    draw();
    hk_start();
    for (i = 0; i < 4; i++)                               /* 12 new characters, 2 pairs free */
        val(3, i, "L", B[i], "");
    post();
    draw();
    CHECK(hk_end() == 0);
    for (y = 19; y < 29; y++)
        for (x = 0; x < SCR_W; x++)
            small |= host_ch[y][x] >= '0' - 32 && host_ch[y][x] <= 'Z' - 32 && host_ch[y - 1][x] == 0 &&
                     host_pal[y][x] == PAL_G4;
    CHECK(!small);                                        /* every value tall: none past the cache */
}

/* ---- the size of a value, by its widest text (owner, O2) ---- */

/* The cells of the quarter of value idx: big ones (the quadrant tiles), the top halves of tall glyphs; the columns
 * of the first and the last big cell, of the first and the last top half, the row of the first top half */
typedef struct {
    uint8_t big, tall, bx0, bx1, tx0, tx1, ty;
} qcells_t;

static qcells_t qcells(uint8_t idx)
{
    qcells_t q = { 0, 0, 0xFF, 0, 0xFF, 0, 0 };
    pg_rect_t r;
    uint8_t x, y, t;

    CHECK(pages_rect(idx, &r));
    for (y = r.y; y < r.y + r.h; y++)
        for (x = r.x; x < r.x + r.w; x++) {
            t = host_ch[y][x];
            if (t > PG_TQUAD && t < PG_TQUAD + 16) {
                q.big++;
                if (x < q.bx0)
                    q.bx0 = x;
                q.bx1 = x > q.bx1 ? x : q.bx1;
            } else if (is_tall(t) && !((t - PG_TTALL) & 1)) {
                if (!q.tall++)
                    q.ty = y;
                if (x < q.tx0)
                    q.tx0 = x;
                q.tx1 = x > q.tx1 ? x : q.tx1;
            }
        }
    return q;
}

/* ARP (two big cards): MODE, whose widest name (PINKY) is too wide for big, is medium even on a short name, and
 * stepped to a name of five letters keeps its size and its row, whole (no step down, no cut), centred on the place
 * of the widest */
static void test_widest_sets_medium(void)
{
    qcells_t a, b;

    fresh_view();
    open_on_clear(SLG_B_ARP);
    fill(SLG_B_ARP, 2);
    val(0, 0, "MODE", "UP", "");
    wide(0, 0, 5, 0);
    post();
    draw();
    a = qcells(0);
    CHECK(a.big == 0 && a.tall == 2);
    val(0, 0, "MODE", "PINKY", "");
    wide(0, 0, 5, 0);
    post();
    draw();
    b = qcells(0);
    CHECK(b.big == 0 && b.tall == 5 && b.ty == a.ty);
    CHECK(b.tx1 == b.tx0 + 4 && a.tx0 == b.tx0 + 1 && a.tx1 == b.tx0 + 2);   /* UP in the middle of PINKY */
    /* GATE of the same card, its widest 100 %: big */
    val(0, 3, "GATE", "50", "%");
    wide(0, 3, 3, 1);
    post();
    draw();
    a = qcells(3);
    CHECK(a.big > 0);
}

/* A narrow medium quarter (SLICER, beside its pattern: 9 columns): a widest of 5 and a unit of 4 do not fit with the
 * unit, so the unit goes for good, even while the text shown (1 ST) would fit with it; an older image shows it */
static void test_widest_drops_unit(void)
{
    qcells_t a;
    pg_rect_t r;
    uint8_t x, y, unit;

    fresh_view();
    open_on_clear(SLG_B_FX);
    fx();
    val(2, 1, "L", "1", "ST");
    wide(2, 1, 5, 4);
    post();
    draw();
    CHECK(pages_rect(9, &r) && r.w == 9);
    a = qcells(9);
    CHECK(a.big == 0 && a.tall == 1);
    for (unit = 0, y = r.y; y < r.y + r.h; y++)
        for (x = r.x; x < r.x + r.w; x++)
            unit |= host_ch[y][x] == 'S' - 32 || host_ch[y][x] == 'T' - 32;
    CHECK(!unit);
    CHECK(a.tx0 == r.x + 4);                          /* 1 in the middle of the field of five, centred */
    wide(2, 1, 0, 0);
    post();
    draw();
    for (unit = 0, y = r.y; y < r.y + r.h; y++)
        for (x = r.x; x < r.x + r.w; x++)
            unit |= host_ch[y][x] == 'S' - 32;
    CHECK(unit);
}

/* A value whose widest fits stays big, its digits to the right of a field as wide as the widest and its unit after
 * that field: neither moves as the value steps */
static void test_widest_fits_stays_big(void)
{
    qcells_t a, b;

    fresh_view();
    open_on_clear(SLG_B_ARP);
    fill(SLG_B_ARP, 2);
    val(0, 3, "GATE", "5", "%");
    wide(0, 3, 3, 1);
    post();
    draw();
    a = qcells(3);
    val(0, 3, "GATE", "105", "%");
    wide(0, 3, 3, 1);
    post();
    draw();
    b = qcells(3);
    CHECK(a.big > 0 && b.big > a.big);
    CHECK(a.tall == 1 && b.tall == 1 && a.tx0 == b.tx0);                    /* the unit: medium, in its place */
    CHECK(a.bx1 == b.bx1 && b.bx0 < a.bx0 && b.tx0 > b.bx1);                /* the 5 in its place, 10 before it */
}

/* An image of an older Pi (widths 0): the size from the text shown, as before (big, then medium for a long one) */
static void test_old_image_sizes_by_text(void)
{
    qcells_t a;

    fresh_view();
    open_on_clear(SLG_B_ARP);
    fill(SLG_B_ARP, 2);
    val(0, 0, "MODE", "UP", "");
    post();
    draw();
    a = qcells(0);
    CHECK(a.big > 0 && a.tall == 0);
    val(0, 0, "MODE", "PINKY", "");
    post();
    draw();
    a = qcells(0);
    CHECK(a.big == 0 && a.tall == 5);
}

/* The sweep keeps the tall glyphs of a value drawn medium on a big card by its widest: QV on EDIT, while the cache
 * fills and frees the pairs the medium cards no longer need */
static void test_sweep_keeps_widest_medium(void)
{
    static const char *const A[8] = { "ABC", "DEF", "GHI", "JKL", "MNO", "PQR", "STU", "VWX" };
    static const char *const B[4] = { "YZ0", "123", "456", "A" };
    qcells_t a;
    uint8_t c, i;

    fresh_view();
    open_on_clear(SLG_B_EDIT);
    fill(SLG_B_EDIT, 5);
    val(0, 0, "WAVE", "QV", "");
    wide(0, 0, 5, 0);
    for (c = 2; c < 5; c++)
        for (i = 0; i < 4; i++)
            val(c, i, "L", c < 4 ? A[4 * (c - 2) + i] : "A", "");
    post();
    draw();
    a = qcells(0);
    CHECK(a.big == 0 && a.tall == 2);
    hk_start();
    for (i = 0; i < 4; i++)                               /* 9 new characters: Q and V only on the big card now */
        val(3, i, "L", B[i], "");
    post();
    draw();
    CHECK(hk_end() == 0);
    a = qcells(0);
    CHECK(a.tall == 2 && tall_def(host_ch[a.ty][a.tx0], 'Q', 0) && tall_def(host_ch[a.ty][a.tx1], 'V', 0));
}

static void test_global_tag(void)
{
    uint8_t x;

    fresh_view();
    open_on_clear(SLG_B_FX);
    fx();
    post();
    draw();
    CHECK(at(56 - 7, 15, "GLOBAL") && host_pal[15][56 - 7] == PAL_HELP);   /* DLY 37..56 */
    CHECK(at(79 - 7, 15, "GLOBAL"));                                        /* REV/CHO 57..79 */
    CHECK(strstr(host_row(15), "GLOBAL") - host_row(15) == 56 - 7);         /* not on INSERT, INSERT 2 */
    for (x = 0; x < 37; x++)
        CHECK(host_pal[15][x] != PAL_HELP);
    /* every GLO card is of the song: no tag there */
    open_on_clear(SLG_B_GLO);
    fill(SLG_B_GLO, 5);
    for (x = 0; x < 5; x++)
        cd(x)[SLG_C_FLAGS] = SLG_CF_GLOBAL;
    post();
    draw();
    CHECK(!strstr(host_row(2), "GLOBAL") && !strstr(host_row(19), "GLOBAL"));
}

/* COLOR (theme.h): a full draw loads the styles of the theme of the state, the titles of the cards without the frame
 * and the labels of the bar in the style of step 2; a new theme draws in full again; leaving for a screen without a
 * theme loads scr_styles_m2, for HOME it keeps them */
static void test_theme_on_full_draw(void)
{
    const char *r, *p;
    uint8_t x = 0;

    fresh_view();
    v.theme = TH_GREEN;
    open_on_clear(SLG_B_ENV);
    env();
    post();
    draw();
    CHECK(host_styles != scr_styles_m2 && host_styles[PAL_G4].ink == SCR_RGB(3, 7, 4));
    r = host_row(2);
    p = strstr(r, "ENV DEST");
    CHECK(p != 0);
    if (p)
        x = (uint8_t)(p - r);
    CHECK(host_pal[2][x] == TH_S2 && at(2, 2, "ENV") && host_pal[2][2] == PAL_WHITE);
    CHECK(at(LC_TRACK_X, LC_BAR_Y, "TRACK") && host_pal[LC_BAR_Y][LC_TRACK_X] == TH_S2);
    CHECK(host_pal[LC_BAR_Y][LC_BPM_X] == TH_S2);
    v.theme = TH_MONO;
    draw();
    CHECK(host_styles == scr_styles_m2 && host_pal[2][x] == PAL_G4 && host_pal[LC_BAR_Y][LC_TRACK_X] == PAL_G3);
    CHECK(host_pal[LC_BAR_Y][LC_BPM_X] == PAL_G4);
    v.theme = TH_CYAN;
    draw();
    CHECK(host_styles != scr_styles_m2);
    app_screen = SCREEN_HOME;
    pages_leave();
    CHECK(host_styles != scr_styles_m2);
    app_screen = SCREEN_TRACKS;
    pages_leave();
    CHECK(host_styles == scr_styles_m2);
}

static void test_tiles_within_budget(void)
{
    static uint8_t mark[TL_COUNT][32];
    uint8_t k, x, y, t, *g;

    memset(host_tdef, 0, sizeof host_tdef);
    memset(host_tdef, 0x5A, TL_COUNT * 32);
    memcpy(mark, host_tdef, sizeof mark);
    CHECK(PG_TLAST <= 255 && PG_TBOX3 >= TL_COUNT);
    fresh_view();
    v.flags = SLS_F_PLAYING;
    v.trk[0].pos = 3;
    for (k = 0; k < NLAYS; k++) {
        open_on_clear(LAYS[k].btn);
        if (LAYS[k].btn == SLG_B_FX && LAYS[k].n == 7) {
            fx();
        } else if (LAYS[k].btn == SLG_B_ENV) {
            env();
        } else {
            fill(LAYS[k].btn, LAYS[k].n);
            if (LAYS[k].btn == SLG_B_SEL) {               /* the scale graph */
                title(0, "SEL", SLG_GR_SCALE, 0);
                g = cd(0) + SLG_C_GDATA;
                g[0] = 0xAD;
                g[1] = 0x05;
                g[2] = 9;
            }
        }
        post();
        draw();
        for (y = 0; y < SCR_H; y++)
            for (x = 0; x < SCR_W; x++) {
                t = host_ch[y][x];
                if (t >= TL_COUNT)
                    CHECK(t <= PG_TLAST);
            }
    }
    CHECK(memcmp(host_tdef, mark, sizeof mark) == 0);     /* none below TL_COUNT redefined */
    for (t = PG_TBOX3; t < PG_TTALL; t++) {               /* each fixed tile of the screen defined (the tall */
        for (k = 0, x = 0; x < 32; x++)                   /* ones as the characters come) */
            k |= host_tdef[t][x];
        CHECK(k != 0);
    }
}


/* ---- the live screen (task 5) ---- */

static uint8_t sent_n, sent_op, sent_a[5], refuse;

/* The command ring (app_link.send): refuse set, it is full */
static uint8_t cap(uint8_t op, const uint8_t *a5)
{
    if (refuse)
        return 0;
    sent_n++;
    sent_op = op;
    memcpy(sent_a, a5, 5);
    return 1;
}

/* One command went since sent_n was cleared: op with a0, a1, a2, then zeros */
static int sent(uint8_t op, uint8_t a0, uint8_t a1, uint8_t a2)
{
    return sent_n == 1 && sent_op == op && sent_a[0] == a0 && sent_a[1] == a1 && sent_a[2] == a2 && !sent_a[3] &&
           !sent_a[4];
}

static act_t act(act_kind_t k, int arg)
{
    act_t a;

    a.k = k;
    a.arg = (int8_t)arg;
    return a;
}

static uint8_t key(act_kind_t k, int arg)
{
    return pages_tab_key(act(k, arg), 0);
}

/* The link as main has it once nextboxd attached, on TRACKS */
static void link(void)
{
    memset(&app_link, 0, sizeof app_link);
    app_link.send = cap;
    app_link.linked = 1;
    refuse = 0;
}

/* The page screen of letter let opened from TRACKS on track 0 (pages_go, as main does it), the image im posted and
 * drawn */
static void live(uint8_t let)
{
    fresh_view();
    link();
    kbd_track = 0;
    app_screen = SCREEN_TRACKS;
    clear();
    CHECK(pages_go(let) == 0 && app_screen == SCREEN_PAGES);
    post();
    draw();
    sent_n = 0;
}

/* 1 when the frame is on value idx: RIGHT, then the frame ends with one SLC_PAGE of +1 for it */
static int frame_is(uint8_t idx)
{
    sent_n = 0;
    key(ACT_DIAL_CHANGE, 1);
    draw();
    return sent(SLC_PAGE, pages_btn, idx, 1);
}

/* 1 when value idx shows white (the frame): a cell of its quarter drawn in PAL_WHITE */
static int lit(uint8_t idx)
{
    pg_rect_t r;
    uint8_t x, y;

    if (!pages_rect(idx, &r))
        return 0;
    for (y = r.y; y < r.y + r.h; y++)
        for (x = r.x; x < r.x + r.w; x++)
            if (host_ch[y][x] && host_pal[y][x] == PAL_WHITE)
                return 1;
    return 0;
}

/* 1 when every cell that differs from the snapshot is in quarter a or b, or on the bar or the footer */
static int changed_in(uint8_t a, uint8_t b)
{
    pg_rect_t ra, rb;
    uint8_t x, y;

    if (!pages_rect(a, &ra) || !pages_rect(b, &rb))
        return 0;
    for (y = 0; y < SCR_H; y++)
        for (x = 0; x < SCR_W; x++)
            if ((host_ch[y][x] != snap_ch[y][x] || host_pal[y][x] != snap_pal[y][x]) && y != LC_BAR_Y &&
                y != LC_FSTEP_Y && y != LC_FTEXT_Y && !(x >= ra.x && x < ra.x + ra.w && y >= ra.y && y < ra.y + ra.h) &&
                !(x >= rb.x && x < rb.x + rb.w && y >= rb.y && y < rb.y + rb.h))
                return 0;
    return 1;
}

static void empty(uint8_t c, uint8_t i)
{
    memset(cd(c) + SLG_C_VAL(i), 0, SLG_VAL_LEN);
    cd(c)[SLG_C_VAL(i) + SLG_V_FLAGS] = SLG_VF_EMPTY;
}

/* C+N, S+N, C+L ...: the screen of the button, SLC_VIEW SLV_PAGES with it at once, pages_from the screen it was
 * opened from (another button opened over it keeps that) */
static void test_open_sends_view_with_button(void)
{
    static const uint8_t let[7] = { LET_N, LET_L, LET_F, LET_K, LET_E, LET_A, LET_G };
    uint8_t b;

    for (b = 0; b < 7; b++) {
        link();
        kbd_track = 1;
        app_screen = SCREEN_TRACKS;
        sent_n = 0;
        CHECK(pages_go(let[b]) == 0);
        CHECK(app_screen == SCREEN_PAGES && pages_btn == b && pages_from == SCREEN_TRACKS);
        CHECK(sent(SLC_VIEW, SLV_PAGES, b, 0));
    }
    CHECK(SLG_B_ENV == 0 && SLG_B_GLO == 6);
    sent_n = 0;
    CHECK(pages_go(LET_L) == 0 && pages_btn == SLG_B_LFO && pages_from == SCREEN_TRACKS);   /* GLO to LFO */
    CHECK(sent(SLC_VIEW, SLV_PAGES, SLG_B_LFO, 0));
    app_screen = SCREEN_NOTES;
    CHECK(pages_go(LET_G) == 0 && app_screen == SCREEN_PAGES && pages_from == SCREEN_NOTES);
    kbd_track = 0;
}

/* UP and DOWN walk the values in reading order across the cards, round, skipping the empty places; the frame moves
 * with only the two quarters drawn again (and the two boxes when the card changes) */
static void test_walk_skips_empty(void)
{
    uint8_t i;

    fx();
    empty(0, 2);                                          /* FX: its third place empty */
    live(LET_F);
    CHECK(frame_is(0) && lit(0) && !lit(1));
    snap();
    CHECK(key(ACT_DIAL_NEXT, 0) == 1);
    draw();
    CHECK(changed_in(0, 1));
    CHECK(lit(1));
    CHECK(!lit(0));
    CHECK(frame_is(1));
    key(ACT_DIAL_NEXT, 0);
    CHECK(frame_is(3));                                   /* past the empty place */
    key(ACT_DIAL_NEXT, 0);
    draw();
    CHECK(frame_is(4) && lit(4) && !lit(3));              /* FILTER, one value */
    CHECK(host_ch[2][28] == PG_TBOX3 && host_ch[2][0] == PG_TBOX2 && host_pal[2][30] == PAL_WHITE);
    CHECK(strstr(host_row(LC_FTEXT_Y), "7 PAGES  FILTER") != 0);
    key(ACT_DIAL_NEXT, 0);
    CHECK(frame_is(8));                                   /* past the places FILTER does not have: SLICER */
    key(ACT_DIAL_PREV, 0);
    CHECK(frame_is(4));
    for (i = 0; i < 3; i++)
        key(ACT_DIAL_PREV, 0);
    CHECK(frame_is(0));
    key(ACT_DIAL_PREV, 0);
    CHECK(frame_is(27));                                  /* round: REV/CHO, its last */
    key(ACT_DIAL_NEXT, 0);
    CHECK(frame_is(0));
}

/* The steps of a frame go out as one SLC_PAGE at its end (a held arrow too); with the ring full they wait and go
 * as one; a step on another value first sends what was made on the one before */
static void test_steps_coalesce_per_frame(void)
{
    env();
    live(LET_N);
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && pages_tab_key(act(ACT_DIAL_CHANGE, 1), 1) == 1);
    CHECK(key(ACT_DIAL_CHANGE, 1) == 1 && sent_n == 0);
    draw();
    CHECK(sent(SLC_PAGE, SLG_B_ENV, 0, 3));
    sent_n = 0;
    draw();
    CHECK(sent_n == 0);
    refuse = 1;
    key(ACT_DIAL_CHANGE, -1);
    draw();
    key(ACT_DIAL_CHANGE, -1);
    draw();
    refuse = 0;
    CHECK(sent_n == 0);
    draw();
    CHECK(sent(SLC_PAGE, SLG_B_ENV, 0, 0xFE));
    sent_n = 0;
    key(ACT_DIAL_CHANGE, 1);
    key(ACT_DIAL_NEXT, 0);
    CHECK(sent_n == 0);
    key(ACT_DIAL_CHANGE, 1);
    CHECK(sent(SLC_PAGE, SLG_B_ENV, 0, 1));
    sent_n = 0;
    draw();
    CHECK(sent(SLC_PAGE, SLG_B_ENV, 1, 1));
}

/* C+LEFT and C+RIGHT: 10 steps; the sum of a frame stays within an i8 step (-127..127) */
static void test_c_step_ten(void)
{
    uint8_t i;

    env();
    live(LET_N);
    key(ACT_DIAL_CHANGE, -10);
    draw();
    CHECK(sent(SLC_PAGE, SLG_B_ENV, 0, 0xF6));
    sent_n = 0;
    for (i = 0; i < 13; i++)
        key(ACT_DIAL_CHANGE, 10);
    draw();
    CHECK(sent(SLC_PAGE, SLG_B_ENV, 0, 127));
    sent_n = 0;
    for (i = 0; i < 13; i++)
        key(ACT_DIAL_CHANGE, -10);
    draw();
    CHECK(sent(SLC_PAGE, SLG_B_ENV, 0, (uint8_t)-127));
}

/* The same C+ key again: the frame on the first value of the next card, round (GLO DRUMS: CH4 is empty); another
 * page key is main's (the other button) */
static void test_same_key_next_card(void)
{
    fill(SLG_B_GLO, 5);
    empty(2, 0);
    live(LET_G);
    key(ACT_DIAL_NEXT, 0);
    CHECK(key(ACT_PAGES, LET_G) == 1 && frame_is(4));
    CHECK(key(ACT_PAGES, LET_G) == 1 && frame_is(9));
    CHECK(key(ACT_PAGES, LET_G) == 1 && frame_is(12));
    CHECK(key(ACT_PAGES, LET_G) == 1 && frame_is(16));
    CHECK(key(ACT_PAGES, LET_G) == 1 && frame_is(0));
    CHECK(key(ACT_PAGES, LET_N) == 0 && key(ACT_PAGES, LET_P) == 0);
    CHECK(app_screen == SCREEN_PAGES && pages_btn == SLG_B_GLO);
    /* S+N on ENV: the same key */
    env();
    live(LET_N);
    CHECK(pages_tab_key(act(ACT_PAGES, LET_N), 0) == 1 && frame_is(4) && lit(4));
}

/* The frame stays on a value that exists when the card set changes (EDIT ANALOG to FM6: 5 cards to 4), or when its
 * place empties: the value before it */
static void test_frame_clamped_when_cards_shrink(void)
{
    uint8_t i;

    fill(SLG_B_EDIT, 5);
    live(LET_E);
    for (i = 0; i < 4; i++)
        key(ACT_PAGES, LET_E);
    key(ACT_DIAL_NEXT, 0);
    key(ACT_DIAL_NEXT, 0);
    CHECK(frame_is(18) && lit(18));
    fill(SLG_B_EDIT, 4);
    post();
    draw();
    CHECK(frame_is(15) && lit(15));
    CHECK(host_ch[19][40] == PG_TBOX3 && host_ch[2][0] == PG_TBOX2);
    key(ACT_DIAL_PREV, 0);
    CHECK(frame_is(14));
    empty(3, 2);
    post();
    draw();
    CHECK(frame_is(13) && lit(13) && !lit(14));
}

/* S+4 under ENV, LFO, SEL or ARP: back to the screen it was opened from, with DRUM TRACK (main says it); the steps
 * of the frame still go (pages_leave, main draws the switch) */
static void test_drum_select_closes_env(void)
{
    static const uint8_t let[4] = { LET_N, LET_L, LET_K, LET_A };
    uint8_t i;

    for (i = 0; i < 4; i++) {
        link();
        kbd_track = 0;
        app_screen = SCREEN_NOTES;
        CHECK(pages_go(let[i]) == 0 && pages_from == SCREEN_NOTES);
        CHECK(pages_follow() == PG_F_NONE && app_screen == SCREEN_PAGES);   /* a synth track: it stays */
        kbd_track = SLC_DRUMS;
        CHECK(pages_follow() == PG_F_BACK && app_screen == SCREEN_NOTES);
        CHECK(pages_follow() == PG_F_NONE);
    }
    env();
    live(LET_N);
    key(ACT_DIAL_CHANGE, 1);
    kbd_track = SLC_DRUMS;
    CHECK(pages_follow() == PG_F_BACK && app_screen == SCREEN_TRACKS && sent_n == 0);
    pages_leave();
    CHECK(sent(SLC_PAGE, SLG_B_ENV, 0, 1));
    kbd_track = 0;
}

/* S+4 under EDIT: DRUMS (main opens it, as C+E on the drum track) */
static void test_drum_select_edit_opens_drums(void)
{
    link();
    kbd_track = 2;
    app_screen = SCREEN_TRACKS;
    CHECK(pages_go(LET_E) == 0 && pages_btn == SLG_B_EDIT);
    kbd_track = SLC_DRUMS;
    CHECK(pages_follow() == PG_F_DRUMS && app_screen == SCREEN_PAGES);
    kbd_track = 0;
}

/* S+4 under FX: it stays, and the image of the drum track (six cards) draws it again; GLO stays too */
static void test_drum_select_fx_stays(void)
{
    fx();
    live(LET_F);
    CHECK(at(30, 2, "FILTER"));
    kbd_track = SLC_DRUMS;
    CHECK(pages_follow() == PG_F_NONE && app_screen == SCREEN_PAGES);
    fill(SLG_B_FX, 6);
    im[SLG_H_TRACK] = SLC_DRUMS;
    im[SLG_H_FLAGS] = SLG_HF_DRUM;
    post();
    draw();
    CHECK(at(18, 2, "T1") && at(2, 15, "T2"));
    CHECK(strstr(host_row(LC_FTEXT_Y), "6 PAGES") != 0);
    kbd_track = 0;
    app_screen = SCREEN_TRACKS;
    CHECK(pages_go(LET_G) == 0);
    kbd_track = SLC_DRUMS;
    CHECK(pages_follow() == PG_F_NONE && app_screen == SCREEN_PAGES);
    kbd_track = 0;
}

/* On the drum track C+N, C+L, C+K and C+A do not open (main says DRUM TRACK) and send nothing; C+F opens FX and C+G
 * GLO */
static void test_drum_track_env_key_says_drum_track(void)
{
    static const uint8_t let[4] = { LET_N, LET_L, LET_K, LET_A };
    uint8_t i;

    link();
    kbd_track = SLC_DRUMS;
    app_screen = SCREEN_DRUMS;
    sent_n = 0;
    for (i = 0; i < 4; i++)
        CHECK(pages_go(let[i]) == 1 && app_screen == SCREEN_DRUMS && sent_n == 0);
    CHECK(pages_go(LET_F) == 0 && app_screen == SCREEN_PAGES && pages_btn == SLG_B_FX && pages_from == SCREEN_DRUMS);
    CHECK(sent(SLC_VIEW, SLV_PAGES, SLG_B_FX, 0));
    CHECK(pages_go(LET_N) == 1 && app_screen == SCREEN_PAGES && pages_btn == SLG_B_FX);
    CHECK(pages_go(LET_G) == 0 && pages_btn == SLG_B_GLO && pages_from == SCREEN_DRUMS);
    kbd_track = 0;
}

/* BREAK: TRACKS; the steps of the frame go at the switch (pages_leave) */
static void test_break_closes(void)
{
    env();
    live(LET_N);
    key(ACT_DIAL_CHANGE, -1);
    CHECK(key(ACT_HOME, 0) == 1 && app_screen == SCREEN_TRACKS && sent_n == 0);
    pages_leave();
    CHECK(sent(SLC_PAGE, SLG_B_ENV, 0, 0xFF));
    CHECK(key(ACT_PLAY, 0) == 0 && key(ACT_TRACK, 3) == 0 && key(ACT_SOUND, 1) == 0 && key(ACT_REC, 0) == 0);
}

/* The mouse: a cell of a quarter frames its value (an empty place, a border, the bar: none), a drag or the wheel
 * steps it */
static void test_mouse_frames_value(void)
{
    pg_rect_t r;

    fx();
    live(LET_F);
    CHECK(pages_rect(9, &r));
    CHECK(pages_hit(r.x, r.y) == 9 && pages_hit((uint8_t)(r.x + r.w - 1), (uint8_t)(r.y + r.h - 1)) == 9);
    CHECK(pages_hit(0, 2) == HIT_NONE && pages_hit(5, LC_BAR_Y) == HIT_NONE);
    CHECK(pages_rect(4, &r) && pages_hit((uint8_t)(r.x + r.w - 1), (uint8_t)(r.y + r.h - 1)) == 4);   /* FILTER */
    CHECK(pages_point(5, 0) == 0 && pages_point(HIT_NONE, 0) == 0);
    CHECK(pages_point(9, 0) == 1 && frame_is(9) && lit(9));
    sent_n = 0;
    CHECK(pages_point(10, -2) == 1);
    draw();
    CHECK(sent(SLC_PAGE, SLG_B_FX, 10, 0xFE) && lit(10));
}

int main(void)
{
    RUN(test_fetch_rejects_odd_and_moved);
    RUN(test_fetch_ignores_seq0);
    RUN(test_image_of_other_button_ignored);
    RUN(test_first_draw_waits_for_image);
    RUN(test_layout_per_button);
    RUN(test_value_change_rewrites_only_its_cells);
    RUN(test_graph_column_only);
    RUN(test_layout_change_full_redraw);
    RUN(test_medium_tall_text);
    RUN(test_tall_cache_fallback);
    RUN(test_tall_tiles_kept);
    RUN(test_tall_sweep);
    RUN(test_widest_sets_medium);
    RUN(test_widest_fits_stays_big);
    RUN(test_widest_drops_unit);
    RUN(test_old_image_sizes_by_text);
    RUN(test_sweep_keeps_widest_medium);
    RUN(test_global_tag);
    RUN(test_theme_on_full_draw);
    RUN(test_tiles_within_budget);
    RUN(test_open_sends_view_with_button);
    RUN(test_walk_skips_empty);
    RUN(test_steps_coalesce_per_frame);
    RUN(test_c_step_ten);
    RUN(test_same_key_next_card);
    RUN(test_frame_clamped_when_cards_shrink);
    RUN(test_drum_select_closes_env);
    RUN(test_drum_select_edit_opens_drums);
    RUN(test_drum_select_fx_stays);
    RUN(test_drum_track_env_key_says_drum_track);
    RUN(test_break_closes);
    RUN(test_mouse_frames_value);
    T_DONE();
}
