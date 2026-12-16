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
#include "../../../../platform/proto/nbnx.h"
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

/* Card c continues the card before it (SLG_CF_JOIN), of the family of button b (SLG_C_FAM) */
static void join(uint8_t c)
{
    cd(c)[SLG_C_FLAGS] |= SLG_CF_JOIN;
}

static void fam(uint8_t c, uint8_t b)
{
    cd(c)[SLG_C_FAM] = b;
}

/* A value with its widths (as val, then wide) */
static void valw(uint8_t c, uint8_t i, const char *l, const char *t, const char *u, uint8_t tm, uint8_t um)
{
    val(c, i, l, t, u);
    wide(c, i, tm, um);
}

/* The screens of the mockup (m5b-pages-o2.html), with the widths the Pi sends (o2-fix3-report.md) */

/* ENV + LFO (C+N, C+L): ENV and ENV DEST as one card with the ENV curve (a ramp up and down), LFO and LFO 2 as one
 * with the wave, LFO DEST */
static void env(void)
{
    uint8_t j, *g;

    mk(SLG_B_ENV, 5);
    title(0, "ENV", SLG_GR_CURVE, 0);
    valw(0, 0, "ATK", "1.0", "MS", 4, 2);
    valw(0, 1, "DEC", "78", "MS", 4, 2);
    valw(0, 2, "SUS", "55", "%", 3, 1);
    valw(0, 3, "REL", "4.3", "MS", 4, 2);
    g = cd(0) + SLG_C_GDATA;
    for (j = 0; j < SLG_GDATA_LEN; j++)
        g[j] = (uint8_t)(j < 16 ? 4 * j : 4 * (31 - j));
    title(1, "ENV DEST", SLG_GR_NONE, 0);
    join(1);
    valw(1, 0, "FLT", "+68", "%", 4, 1);
    valw(1, 1, "PIT", "0", "%", 4, 1);
    valw(1, 2, "SHP", "0", "%", 4, 1);
    valw(1, 3, "ESYNC", "OFF", "", 3, 0);
    title(2, "LFO", SLG_GR_CURVE, 0);
    valw(2, 0, "RATE", "2.21", "HZ", 4, 2);
    valw(2, 1, "WAVE", "TRI", "", 3, 0);
    valw(2, 2, "PHS", "0", "", 3, 0);
    valw(2, 3, "FADE", "1.0", "MS", 4, 2);
    g = cd(2) + SLG_C_GDATA;
    for (j = 0; j < SLG_GDATA_LEN; j++)
        g[j] = (uint8_t)((j & 8) ? 63 : 0);
    title(3, "LFO 2", SLG_GR_CURVE, 0);
    join(3);
    memcpy(cd(3) + SLG_C_GDATA, g, SLG_GDATA_LEN);
    valw(3, 0, "SYNC", "OFF", "", 4, 0);
    valw(3, 1, "TRIG", "NOTE", "", 4, 0);
    valw(3, 2, "POL", "BI", "", 3, 0);
    title(4, "LFO DEST", SLG_GR_NONE, 0);
    valw(4, 0, "PIT", "0", "%", 4, 1);
    valw(4, 1, "FLT", "+25", "%", 4, 1);
    valw(4, 2, "SHP", "0", "%", 4, 1);
    valw(4, 3, "AMP", "0", "%", 3, 1);
    for (j = 0; j < 5; j++)
        fam(j, j < 2 ? SLG_B_ENV : SLG_B_LFO);
}

/* SEL + ARP (C+K, C+A): SEL and SEL 2 with the keys of A minor, ARP and ARP 2 */
static void selarp(void)
{
    uint8_t *g;

    mk(SLG_B_SEL, 4);
    title(0, "SEL", SLG_GR_SCALE, 0);
    valw(0, 0, "ROOT", "A", "", 2, 0);
    valw(0, 1, "SCL", "MIN", "", 5, 0);
    valw(0, 2, "QNT", "SNAP", "", 5, 0);
    valw(0, 3, "CHORD", "OFF", "", 5, 0);
    g = cd(0) + SLG_C_GDATA;
    g[0] = 0xAD;
    g[1] = 0x05;
    g[2] = 9;
    title(1, "SEL 2", SLG_GR_SCALE, 0);
    join(1);
    memcpy(cd(1) + SLG_C_GDATA, g, 3);
    valw(1, 0, "TRN", "-24", "ST", 3, 2);
    valw(1, 1, "STRUM", "0", "", 3, 0);
    valw(1, 2, "VLEAD", "OFF", "", 3, 0);
    title(2, "ARP", SLG_GR_NONE, 0);
    valw(2, 0, "MODE", "UP", "", 5, 0);
    valw(2, 1, "RATE", "1/16", "", 4, 0);
    valw(2, 2, "OCT", "1", "", 1, 0);
    valw(2, 3, "GATE", "50", "%", 3, 1);
    title(3, "ARP 2", SLG_GR_NONE, 0);
    join(3);
    valw(3, 0, "SWG", "0", "", 3, 0);
    valw(3, 1, "PROB", "100", "%", 3, 1);
    valw(3, 2, "HOLD", "OFF", "", 3, 0);
    valw(3, 3, "ORD", "NOTE", "", 4, 0);
    fam(0, SLG_B_SEL);
    fam(1, SLG_B_SEL);
    fam(2, SLG_B_ARP);
    fam(3, SLG_B_ARP);
}

/* Every card titled T0, T1 ... with four values (L0 .. L3, 12 MS); the cards of the bits of join continue the card
 * before them; all of the family of btn */
static void fillj(uint8_t btn, uint8_t n, uint8_t joins)
{
    char t[3] = "T0", l[3] = "L0";
    uint8_t c, i;

    mk(btn, n);
    for (c = 0; c < n; c++) {
        t[1] = (char)(48 + c);
        title(c, t, SLG_GR_NONE, 0);
        if ((joins >> c) & 1)
            join(c);
        fam(c, btn);
        for (i = 0; i < 4; i++) {
            l[1] = (char)(48 + i);
            val(c, i, l, "12", "MS");
        }
    }
}

/* The joins of each screen of the Pi: ENV DEST and LFO 2, SEL 2 and ARP 2, INSERT 2 (card 4, on the drum track 3),
 * VOICE 2 (card 4 on ANALOG, else 3), TEXTURE 2 */
#define J_ENV  0x0A
#define J_SEL  0x0A
#define J_FX7  0x10
#define J_FX6  0x08
#define J_ED5  0x10
#define J_ED4  0x08
#define J_GLO  0x10

static void fill(uint8_t btn, uint8_t n)
{
    const uint8_t j = btn == SLG_B_ENV ? J_ENV : btn == SLG_B_SEL ? J_SEL : btn == SLG_B_FX ? (n == 7 ? J_FX7 : J_FX6) :
                btn == SLG_B_EDIT ? (n == 5 ? J_ED5 : J_ED4) : btn == SLG_B_GLO ? J_GLO : 0;

    uint8_t c;

    fillj(btn, n, j);
    for (c = 2; c < n; c++)
        if (btn == SLG_B_ENV || btn == SLG_B_SEL)
            fam(c, btn == SLG_B_ENV ? SLG_B_LFO : SLG_B_ARP);
}

/* Card c with only its first value (FILTER) */
static void one(uint8_t c)
{
    uint8_t i;

    for (i = 1; i < 4; i++) {
        memset(cd(c) + SLG_C_VAL(i), 0, SLG_VAL_LEN);
        cd(c)[SLG_C_VAL(i) + SLG_V_FLAGS] = SLG_VF_EMPTY;
    }
    cd(c)[SLG_C_NVALS] = 1;
}

/* fill, with the narrow cards of the Pi: FX FILTER one value; GLO DRUMS its first place empty, its values without a
 * unit */
static void fill_real(uint8_t btn, uint8_t n)
{
    uint8_t i;

    fill(btn, n);
    if (btn == SLG_B_FX)
        one(n == 7 ? 1 : 0);
    if (btn == SLG_B_GLO) {
        memset(cd(2) + SLG_C_VAL(0), 0, SLG_VAL_LEN);
        cd(2)[SLG_C_VAL(0) + SLG_V_FLAGS] = SLG_VF_EMPTY;
        for (i = 1; i < 4; i++)
            text(cd(2) + SLG_C_VAL(i) + SLG_V_UNIT, "", SLG_UNIT_LEN);
    }
}

/* FX on a synth track: FX with its sends, FILTER, SLICER with its pattern, INSERT and INSERT 2, DLY and REV/CHO of
 * the song */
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
    title(4, "INSERT 2", SLG_GR_NONE, SLG_CF_JOIN);
    memset(cd(4) + SLG_C_VAL(1), 0, 3 * SLG_VAL_LEN);
    cd(4)[SLG_C_VAL(1) + SLG_V_FLAGS] = cd(4)[SLG_C_VAL(2) + SLG_V_FLAGS] = SLG_VF_EMPTY;
    cd(4)[SLG_C_VAL(3) + SLG_V_FLAGS] = SLG_VF_EMPTY;
    cd(4)[SLG_C_NVALS] = 1;
    val(4, 0, "MIX", "100", "%");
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
    host_bulk1[NBNX_SLOT_SEQ] = (uint8_t)(host_bulk1[NBNX_SLOT_SEQ] + 1);   /* the Pi started writing again */
}

static void test_fetch_rejects_odd_and_moved(void)
{
    static uint8_t dst[SLG_MAX];
    uint8_t seq = 0, y;
    pg_rect_t r;

    env();
    post();
    host_bulk1[NBNX_SLOT_SEQ] |= 1;                       /* being written */
    memset(dst, 0xAA, sizeof dst);
    CHECK(pg_fetch(dst, SLG_MAX, &seq) == 0);
    CHECK(seq == 0 && dst[0] == 0xAA);
    host_bulk1[NBNX_SLOT_SEQ] &= 0xFE;                    /* done */
    CHECK(pg_fetch(dst, SLG_MAX, &seq) == 1);
    CHECK(seq == host_bulk1[NBNX_SLOT_SEQ] && memcmp(dst, im, im_len()) == 0);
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
    valw(0, 1, "DEC", "99", "MS", 4, 2);
    post();
    bk_test_mid = tear;
    draw();
    bk_test_mid = 0;
    CHECK(host_cells == 0 && changed() == 0);
    host_bulk1[NBNX_SLOT_SEQ] &= 0xFE;                    /* the Pi finished it: drawn now */
    host_bulk1[NBNX_SLOT_SEQ] = (uint8_t)(host_bulk1[NBNX_SLOT_SEQ] + 2);
    draw();
    CHECK(host_cells > 0 && changed_inside(&r));
}

static void test_fetch_ignores_seq0(void)
{
    static uint8_t dst[SLG_MAX];
    uint8_t seq = 0;

    env();
    post();
    host_bulk1[NBNX_SLOT_SEQ] = 0;                        /* cleared at attach */
    memset(dst, 0xAA, sizeof dst);
    CHECK(pg_fetch(dst, SLG_MAX, &seq) == 0 && dst[0] == 0xAA);
    fresh_view();
    open_on_clear(SLG_B_ENV);
    pages_draw(&v, 1);
    host_cells = 0;                                       /* the frame of the first draw */
    draw();
    CHECK(host_cells == 0);
    /* an empty image (the Pi on a view with no page) copies nothing, and nothing is drawn */
    post();
    host_bulk1[NBNX_SLOT_LEN] = host_bulk1[NBNX_SLOT_LEN + 1] = 0;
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
    host_cells = 0;                                       /* the frame of the first draw */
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

static void test_first_draw_frames_before_image(void)
{
    uint8_t before[TL_COUNT][32];

    memset(host_tdef, 0x5A, sizeof host_tdef);
    memcpy(before, host_tdef, sizeof before);
    fresh_view();
    host_bulk1[NBNX_SLOT_SEQ] = 0;
    open_on_clear(SLG_B_ENV);
    memset(host_ch, 7, sizeof host_ch);                   /* the screen before */
    snap();
    pages_draw(&v, 1);
    draw();
    draw();
    CHECK(host_cells > 0 && host_ch[10][40] == 0);            /* the screen before is gone */
    CHECK(host_ch[LC_RULE_Y][0] == TL_RULE && at(PG_HINT_X, PG_HINT_Y, "UP DOWN PICK") && !at(2, 2, "ENV"));
    CHECK(memcmp(host_tdef[PG_TBOX3], before[0], 32) == 0);   /* the frame defines no image tiles */
    pages_status("NO PI");
    draw();
    CHECK(at(1, LC_BAR_Y, "NO PI"));
    pages_status(0);
    env();
    post();
    draw();
    CHECK(host_cells > 0 && at(2, 2, "ENV"));
    CHECK(memcmp(host_tdef, before, sizeof before) == 0);     /* nothing below TL_COUNT */
}

/* ---- the layouts (owner, O2: every card 11 rows, packed from row 2, the key hints on row 29) ---- */

/* Each layout: the image (button, cards; the joins of fill), the cards drawn (x0, y0, x1), the name in the footer */
typedef struct {
    uint8_t btn, n, nd, xy[6][3];
    const char *name;
} lay_t;
static const lay_t LAYS[] = {
    { SLG_B_ENV, 5, 3, { { 0, 2, 79 }, { 0, 13, 61 }, { 62, 13, 79 } }, "ENV LFO" },
    { SLG_B_SEL, 4, 2, { { 0, 2, 49 }, { 50, 2, 79 } }, "SEL ARP" },
    { SLG_B_FX, 7, 6, { { 0, 2, 28 }, { 29, 2, 39 }, { 40, 2, 79 }, { 0, 13, 39 }, { 40, 13, 57 }, { 58, 13, 79 } },
      "FX" },
    { SLG_B_FX, 6, 5, { { 0, 2, 10 }, { 11, 2, 79 }, { 0, 13, 39 }, { 40, 13, 57 }, { 58, 13, 79 } }, "FX" },
    { SLG_B_EDIT, 5, 4, { { 0, 2, 28 }, { 29, 2, 57 }, { 58, 2, 79 }, { 0, 13, 79 } }, "EDIT" },
    { SLG_B_EDIT, 4, 3, { { 0, 2, 39 }, { 40, 2, 79 }, { 0, 13, 79 } }, "EDIT" },
    { SLG_B_GLO, 5, 4, { { 0, 2, 17 }, { 18, 2, 35 }, { 36, 2, 47 }, { 48, 2, 79 } }, "GLO" },
};
#define NLAYS (sizeof LAYS / sizeof LAYS[0])

static const char *const BTN[] = { "ENV", "LFO", "FX", "SEL", "EDIT", "ARP", "GLO" };

/* The image card of value idx is in card drawn d (the cards of im), and its row of places there */
static uint8_t drawn_of(uint8_t idx, uint8_t *row)
{
    uint8_t c = (uint8_t)(idx >> 2), d = 0, k;

    for (k = 1; k <= c; k++)
        d += !(cd(k)[SLG_C_FLAGS] & SLG_CF_JOIN);
    *row = (cd(c)[SLG_C_FLAGS] & SLG_CF_JOIN) ? 1 : (c + 1 < im[SLG_H_NCARDS] &&
                                                    (cd((uint8_t)(c + 1))[SLG_C_FLAGS] & SLG_CF_JOIN)) ? 0 :
                                                   (uint8_t)((idx & 3) >> 1);
    return d;
}

/* The cards of each screen at their places, 11 rows each (their box: the title on the top border, the corners, the
 * sides), every value in its card on its row of places (a page continued: the second row), the rows under the last
 * card row empty, the key hints on row 29, the footer and the bar; every cell drawn */
static void test_layouts_per_screen(void)
{
    char t[3] = "T0", pg[32];
    uint8_t k, d, c, x, y, x0, y0, x1, t0, last, row;
    uint16_t left, idx;
    pg_rect_t r;

    fresh_view();
    for (k = 0; k < NLAYS; k++) {
        open_on_clear(LAYS[k].btn);
        memset(host_ch, 95, sizeof host_ch);              /* every cell a square in PAL_MSG: what is not drawn */
        memset(host_pal, PAL_MSG, sizeof host_pal);
        fill_real(LAYS[k].btn, LAYS[k].n);
        post();
        draw();
        for (last = 0, c = 0, d = 0; d < LAYS[k].nd; d++, c++) {
            while (c && c < LAYS[k].n && (cd(c)[SLG_C_FLAGS] & SLG_CF_JOIN))
                c++;
            x0 = LAYS[k].xy[d][0];
            y0 = LAYS[k].xy[d][1];
            x1 = LAYS[k].xy[d][2];
            t[1] = (char)(48 + c);
            t0 = d ? PG_TBOX2 : PG_TBOX3;                 /* the card with the frame: its box G3 */
            CHECK(at((uint8_t)(x0 + 2), y0, t));
            CHECK(host_pal[y0][x0 + 2] == (d ? PAL_G4 : PAL_WHITE));
            CHECK(host_ch[y0][x0] == t0 && host_ch[y0][x1] == t0 + 1);
            CHECK(host_ch[y0 + PG_CARD_H - 1][x0] == t0 + 2 && host_ch[y0 + PG_CARD_H - 1][x1] == t0 + 3);
            for (y = (uint8_t)(y0 + 1); y < y0 + PG_CARD_H - 1; y++)
                CHECK(host_ch[y][x0] == t0 + 5 && host_ch[y][x1] == t0 + 5);
            if (y0 + PG_CARD_H - 1 > last)
                last = (uint8_t)(y0 + PG_CARD_H - 1);
        }
        for (idx = 0; idx < 4u * LAYS[k].n; idx++) {     /* each value in its card, on its row */
            d = drawn_of((uint8_t)idx, &row);
            if (cd((uint8_t)(idx >> 2))[SLG_C_VAL(idx & 3) + SLG_V_FLAGS] & SLG_VF_EMPTY) {
                CHECK(!pages_rect((uint8_t)idx, &r));
                continue;
            }
            CHECK(d < LAYS[k].nd && pages_rect((uint8_t)idx, &r));
            if (d >= LAYS[k].nd)
                continue;
            CHECK(r.x > LAYS[k].xy[d][0] + 1 && r.x + r.w < LAYS[k].xy[d][2] && r.h == 3);
            CHECK(r.y == LAYS[k].xy[d][1] + (cd((uint8_t)(idx >> 2))[SLG_C_NVALS] == 1 ? PG_ONE_DY :
                                              PG_PLACE_DY + PG_ROW_DY * row));
        }
        CHECK(!pages_rect((uint8_t)(4 * LAYS[k].n), &r));
        CHECK(last == (LAYS[k].btn == SLG_B_SEL || LAYS[k].btn == SLG_B_GLO ? 12 : 23));   /* rows of cards */
        for (y = (uint8_t)(last + 1); y < PG_HINT_Y; y++)
            for (x = 0; x < SCR_W; x++)
                CHECK(host_ch[y][x] == 0);
        CHECK(at(PG_HINT_X, PG_HINT_Y, PG_HINT) && host_pal[PG_HINT_Y][PG_HINT_X] == PAL_G3);
        /* the footer: the screen, its pages and the title of the card with the frame; the bar: the button */
        snprintf(pg, sizeof pg, "%s  %u PAGES  T0", LAYS[k].name, LAYS[k].n);
        CHECK(at(LC_FPAGE_X, LC_FTEXT_Y, pg));
        CHECK(at(LC_BUTTON_X, LC_BAR_Y, BTN[LAYS[k].btn]));
        for (left = 0, y = 0; y < SCR_H; y++)
            for (x = 0; x < SCR_W; x++)
                left += host_ch[y][x] == 95 && host_pal[y][x] == PAL_MSG;
        CHECK(left == 0);
    }
}

static int is_tall(uint8_t t)
{
    return t >= PG_TTALL;                                 /* to 255 */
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

/* The column of the first character of the tall text s on row y (its top halves; the bottom halves under them), from
 * x0 to x1, in style pal; 0xFF when it is not there */
static uint8_t tall_at(uint8_t y, uint8_t x0, uint8_t x1, const char *s, uint8_t pal)
{
    uint8_t x, i, n = (uint8_t)strlen(s), ok;

    for (x = x0; x + n <= x1 + 1; x++) {
        for (ok = 1, i = 0; i < n && ok; i++) {
            uint8_t t = host_ch[y][x + i];
            ok = is_tall(t) && !((t - PG_TTALL) & 1) && tall_def(t, (uint8_t)s[i], 0) &&
                 host_ch[y + 1][x + i] == t + 1 && host_pal[y][x + i] == pal && host_pal[y + 1][x + i] == pal;
        }
        if (ok)
            return x;
    }
    return 0xFF;
}

/* Place idx shows label (small, its knob colour) on its first row, text (tall, G4 or white in the frame) on the next
 * two and unit (small, G3) on the last, all in its cells */
static int place_is(uint8_t idx, const char *label, const char *txt, const char *unit, uint8_t framed)
{
    pg_rect_t r;
    const char *row, *p;
    uint8_t x1;

    if (!pages_rect(idx, &r))
        return 0;
    x1 = (uint8_t)(r.x + r.w - 1);
    row = host_row(r.y);
    p = strstr(row + r.x, label);
    if (!p || p - row + strlen(label) > x1 + 1u || host_pal[r.y][p - row] != PAL_T(idx & 3))
        return 0;
    if (tall_at((uint8_t)(r.y + 1), r.x, x1, txt, framed ? PAL_WHITE : PAL_G4) == 0xFF)
        return 0;
    if (*unit) {
        row = host_row((uint8_t)(r.y + 2));
        p = strstr(row + r.x, unit);
        if (!p || p - row + strlen(unit) > x1 + 1u || host_pal[r.y + 2][p - row] != PAL_G3)
            return 0;
    }
    return 1;
}

/* Every value tall, labels and units small: ENV + LFO as the mockup, the first value in the frame */
static void test_values_tall(void)
{
    fresh_view();
    open_on_clear(SLG_B_ENV);
    env();
    post();
    draw();
    CHECK(place_is(0, "ATK", "1.0", "MS", 1));
    CHECK(place_is(1, "DEC", "78", "MS", 0));
    CHECK(place_is(2, "SUS", "55", "%", 0));
    CHECK(place_is(4, "FLT", "+68", "%", 0));
    CHECK(place_is(7, "ESYNC", "OFF", "", 0));
    CHECK(place_is(8, "RATE", "2.21", "HZ", 0));
    CHECK(place_is(13, "TRIG", "NOTE", "", 0));
    CHECK(place_is(17, "FLT", "+25", "%", 0));
    /* no big text: none of the quadrant cells of before, every tile of the screen in the tiles it defines */
    CHECK(PG_TTALL + 2 * PG_NTALL == 256);
}

/* A place keeps its cells while its value steps: a number to the right of a field as wide as its widest, its unit
 * after the field; a word without a unit in the middle of the field */
static void test_place_fixed(void)
{
    pg_rect_t r, s;
    uint8_t a, b;

    fresh_view();
    open_on_clear(SLG_B_SEL);
    selarp();
    post();
    draw();
    CHECK(pages_rect(11, &r) && place_is(11, "GATE", "50", "%", 0));   /* GATE 0..100 %: three digits wide */
    a = tall_at((uint8_t)(r.y + 1), r.x, (uint8_t)(r.x + r.w - 1), "50", PAL_G4);
    CHECK(strncmp(host_row((uint8_t)(r.y + 2)) + a + 3, "%", 1) == 0);
    valw(2, 3, "GATE", "5", "%", 3, 1);
    post();
    draw();
    b = tall_at((uint8_t)(r.y + 1), r.x, (uint8_t)(r.x + r.w - 1), "5", PAL_G4);
    CHECK(b == a + 1 && strncmp(host_row((uint8_t)(r.y + 2)) + a + 3, "%", 1) == 0);
    valw(2, 3, "GATE", "100", "%", 3, 1);
    post();
    draw();
    b = tall_at((uint8_t)(r.y + 1), r.x, (uint8_t)(r.x + r.w - 1), "100", PAL_G4);
    CHECK(b == a - 1 && pages_rect(11, &s) && s.x == r.x && s.w == r.w);
    /* MODE, its widest five letters (PINKY): UP in the middle of them */
    CHECK(pages_rect(8, &r));
    a = tall_at((uint8_t)(r.y + 1), r.x, (uint8_t)(r.x + r.w - 1), "UP", PAL_G4);
    valw(2, 0, "MODE", "PINKY", "", 5, 0);
    post();
    draw();
    b = tall_at((uint8_t)(r.y + 1), r.x, (uint8_t)(r.x + r.w - 1), "PINKY", PAL_G4);
    CHECK(a != 0xFF && b != 0xFF && a == b + 1);
}

/* A card of two pages: the values of the first on the first row of places, those of the one it continues on the
 * second, each under the value of the same knob; the graph once, the first page one, to the right of the values */
static void test_merged_card_rows_and_graph_once(void)
{
    pg_rect_t r0, r4, r8, r12;
    uint8_t col = 0, x, y, lv;

    fresh_view();
    open_on_clear(SLG_B_ENV);
    env();
    post();
    draw();
    CHECK(pages_rect(0, &r0) && pages_rect(4, &r4) && pages_rect(8, &r8) && pages_rect(12, &r12));
    CHECK(r4.y == r0.y + PG_ROW_DY && r4.x < r0.x + r0.w && r0.x < r4.x + r4.w);
    CHECK(r12.y == r8.y + PG_ROW_DY && r8.y == 13 + PG_PLACE_DY);
    for (lv = 0, y = 14; y < 23; y++)                     /* the wave of LFO beside its values */
        for (x = (uint8_t)(r8.x + 20); x < 61; x++)
            lv |= host_ch[y][x] >= PG_TLEVEL && host_ch[y][x] < PG_TLEVEL + 8;
    CHECK(lv);
    snap();
    host_cells = 0;
    memset(cd(3) + SLG_C_GDATA, 7, SLG_GDATA_LEN);       /* LFO 2: its graph is not drawn */
    post();
    draw();
    CHECK(host_cells == 0 && changed() == 0);
    cd(2)[SLG_C_GDATA + 12] = 30;                         /* LFO: it is */
    post();
    draw();
    CHECK(host_cells > 0 && changed_cols(&col) <= 2 && col > r8.x + r8.w);
}

/* The white frame round the value framed: a box of white lines in the cells round its place, which no other part
 * takes; it goes with the frame */
static void test_frame_ring(void)
{
    pg_rect_t r;
    uint8_t x, y, w;

    env();
    fresh_view();
    open_on_clear(SLG_B_ENV);
    post();
    draw();
    CHECK(pages_rect(0, &r));
    x = (uint8_t)(r.x - 1);
    y = (uint8_t)(r.y - 1);
    w = (uint8_t)(r.w + 1);
    CHECK(host_ch[y][x] == PG_TBOXW && host_ch[y][x + w] == PG_TBOXW + 1);
    CHECK(host_ch[y + 4][x] == PG_TBOXW + 2 && host_ch[y + 4][x + w] == PG_TBOXW + 3);
    CHECK(host_ch[y][x + 1] == PG_TBOXW + 4 && host_ch[y + 4][x + w - 1] == PG_TBOXW + 4);
    CHECK(host_ch[y + 2][x] == PG_TBOXW + 5 && host_ch[y + 2][x + w] == PG_TBOXW + 5);
    CHECK(host_pal[y][x] == PAL_WHITE && host_pal[y + 2][x + w] == PAL_WHITE);
    CHECK(pages_point(4, 0) == 1);                        /* under it: the ring shares the row between them */
    draw();
    CHECK(host_ch[y][x] == 0 && host_ch[y + 2][x] == 0 && host_ch[y][x + 1] == 0);
    CHECK(host_ch[y + 4][x + 1] == PG_TBOXW + 4 && pages_rect(4, &r) && host_ch[r.y + 3][r.x] == PG_TBOXW + 4);
}

static void test_value_change_rewrites_only_its_cells(void)
{
    pg_rect_t r;
    uint8_t i;
    static const char *const TXT[] = { "+100", "-7", "50", "1/8" };
    static const char *const LBL[] = { "FLT", "PIT", "SHP", "ESYNC" };

    fresh_view();
    open_on_clear(SLG_B_ENV);
    env();
    post();
    draw();
    for (i = 0; i < 4; i++) {
        snap();
        host_cells = host_calls = 0;
        valw(1, i, LBL[i], TXT[i], i == 3 ? "" : "%", i == 3 ? 3 : 4, i == 3 ? 0 : 1);
        post();
        draw();
        CHECK(pages_rect((uint8_t)(4 + i), &r));
        CHECK(host_cells > 0 && host_cells == changed());
        CHECK(changed_inside(&r));
        CHECK(host_calls == r.h + 3u);                    /* a call a row of its place, and the bar and footer */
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
    CHECK(pages_rect(3, &r) && col > r.x + r.w && col < 28);   /* in the graph, right of the values */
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
    CHECK(host_cells > 0 && changed_cols(&col) <= 3);
}

/* ---- the scale: the piano keyboard of the O2 mockup, option A (docs/mockups/m5b-scale-o2.html) ---- */

/* The SEL card's graph area on the screen of selarp(): from 2 past the last column of places (columns as wide as
 * their widest place, 2 apart, from x0 + 2; no spare width on a card with a graph) to two short of x1 = 49, rows
 * 3..11 */
static void scale_area(uint8_t *gx, uint8_t *iw)
{
    pg_rect_t a, b;
    uint8_t j, x = 0 + 2, w;

    for (j = 0; j < 4; j++) {
        w = 0;
        if (pages_rect(j, &a))
            w = a.w;
        if (pages_rect((uint8_t)(4 + j), &b) && b.w > w)
            w = b.w;
        if (w)
            x = (uint8_t)(x + w + 2);
    }
    *gx = x;
    *iw = (uint8_t)(49 - 1 - x);
}

/* The model, as the mockup draws it: cell (c, r) of the 14 x 9 keyboard owned by a key (-1 none), the 7 white keys
 * two cells each down all 9 rows, the black keys two cells each over the joins in the top 5 rows */
static int owner(int c, int r)
{
    static const uint8_t WHITE[7] = { 0, 2, 4, 5, 7, 9, 11 };
    int i;

    if (c < 0 || c >= 14 || r < 0 || r >= 9)
        return -1;
    if (r < 9 * 5 / 9) {
        for (i = 0; i < 6; i++)
            if ((0x54A >> (WHITE[i] + 1)) & 1 && (c == 2 * i + 1 || c == 2 * i + 2))
                return WHITE[i] + 1;
    }
    return WHITE[c >> 1];
}

/* The tile and the style the model gives cell (cx, r) of the graph area (iw columns): a level tile 8 or 7 at a key's
 * right (the gap), a solid cell where it goes on, the top row empty under a black key; the root white, the scale in
 * the track colour, the rest dim */
static void scale_cell(uint8_t cx, uint8_t r, uint8_t iw, uint16_t mask, uint8_t root, uint8_t *t, uint8_t *pal)
{
    int c = (int)cx - (iw - 14) / 2, k = owner(c, r), gr, gt;

    *t = 0;
    *pal = 0;
    if (k < 0)
        return;
    gr = owner(c + 1, r) != k;
    gt = r > 0 && owner(c, r - 1) != k;
    *t = gr ? (uint8_t)(PG_TLEVEL + (gt ? 6 : 7)) : (uint8_t)(PG_TKEY + (gt ? 1 : 0));
    *pal = k == root ? PAL_WHITE : (mask >> k) & 1 ? PAL_T(0) : PAL_G3;
}

/* 1 when every cell of the graph area shows what the model gives for mask and root */
static int scale_shows(uint16_t mask, uint8_t root)
{
    uint8_t gx, iw, cx, r, t, pal;

    scale_area(&gx, &iw);
    if (iw < 14)
        return 0;
    for (r = 0; r < 9; r++)
        for (cx = 0; cx < iw; cx++) {
            scale_cell(cx, r, iw, mask, root, &t, &pal);
            if (host_ch[3 + r][gx + cx] != t || (t && host_pal[3 + r][gx + cx] != pal))
                return 0;
        }
    return 1;
}

static void set_scale(uint16_t mask, uint8_t root, const char *rt)
{
    uint8_t c, *g;

    for (c = 0; c < 2; c++) {
        g = cd(c) + SLG_C_GDATA;
        g[0] = (uint8_t)mask;
        g[1] = (uint8_t)(mask >> 8);
        g[2] = root;
    }
    valw(0, 0, "ROOT", rt, "", 2, 0);
}

#define D_MAJOR ((uint16_t)(1 << 2 | 1 << 4 | 1 << 6 | 1 << 7 | 1 << 9 | 1 << 11 | 1 << 1))
#define E_MAJOR ((uint16_t)(1 << 4 | 1 << 6 | 1 << 8 | 1 << 9 | 1 << 11 | 1 << 1 | 1 << 3))
#define C_MINOR ((uint16_t)(1 << 0 | 1 << 2 | 1 << 3 | 1 << 5 | 1 << 7 | 1 << 8 | 1 << 10))

static void test_scale_piano_keys(void)
{
    uint8_t gx, iw, x, y, t;

    fresh_view();
    open_on_clear(SLG_B_SEL);
    selarp();
    set_scale(D_MAJOR, 2, "D");
    post();
    draw();
    scale_area(&gx, &iw);
    CHECK(iw == 17);                                      /* 17 x 9 cells, as built */
    CHECK(scale_shows(D_MAJOR, 2));
    CHECK(host_pal[3 + 8][gx + 1 + 2] == PAL_WHITE);       /* D, the root: white */
    CHECK(host_pal[3][gx + 1 + 3] == PAL_G3);             /* D#: not in D major, dim */
    CHECK(host_pal[3][gx + 1 + 1] == PAL_T(0));           /* C#: in it, the track colour */
    open_on_clear(SLG_B_SEL);
    selarp();
    set_scale(C_MINOR, 0, "C");
    post();
    draw();
    CHECK(scale_shows(C_MINOR, 0));
    CHECK(host_pal[3 + 8][gx + 1] == PAL_WHITE && host_ch[3 + 8][gx + 1] == PG_TKEY);   /* C, the root */
    CHECK(host_pal[3 + 8][gx + 1 + 4] == PAL_G3);          /* E: not in C minor */
    for (y = 3; y < 12; y++)                              /* no other tile in the area */
        for (x = gx; x < gx + iw; x++) {
            t = host_ch[y][x];
            CHECK(t == 0 || t == PG_TKEY || t == PG_TKEY + 1 || t == PG_TLEVEL + 6 || t == PG_TLEVEL + 7);
        }
}

/* A ROOT step (D major to E major): only the cells whose tile or colour changed are written, in the graph area,
 * and the place of ROOT */
static void test_scale_root_step_diff_only(void)
{
    uint8_t gx, iw, cx, r, t0, p0, t1, p1;
    uint32_t want = 0, inside = 0;
    pg_rect_t pr;

    fresh_view();
    open_on_clear(SLG_B_SEL);
    selarp();
    set_scale(D_MAJOR, 2, "D");
    post();
    draw();
    scale_area(&gx, &iw);
    for (r = 0; r < 9; r++)
        for (cx = 0; cx < iw; cx++) {
            scale_cell(cx, r, iw, D_MAJOR, 2, &t0, &p0);
            scale_cell(cx, r, iw, E_MAJOR, 4, &t1, &p1);
            want += t0 != t1 || (t0 && p0 != p1);
        }
    CHECK(want > 0);
    snap();
    host_cells = 0;
    set_scale(E_MAJOR, 4, "E");
    post();
    draw();
    CHECK(scale_shows(E_MAJOR, 4));
    CHECK(pages_rect(0, &pr));
    for (r = 0; r < 9; r++)
        for (cx = 0; cx < iw; cx++)
            inside += host_ch[3 + r][gx + cx] != snap_ch[3 + r][gx + cx] ||
                      host_pal[3 + r][gx + cx] != snap_pal[3 + r][gx + cx];
    CHECK(inside == want);
    CHECK(host_cells == changed());                       /* each cell written was a change */
    for (r = 0; r < SCR_H; r++)                           /* outside the graph: the place of ROOT only */
        for (cx = 0; cx < SCR_W; cx++)
            if ((host_ch[r][cx] != snap_ch[r][cx] || host_pal[r][cx] != snap_pal[r][cx]) &&
                !(r >= 3 && r < 12 && cx >= gx && cx < gx + iw))
                CHECK(cx >= pr.x && cx < pr.x + pr.w && r >= pr.y && r < pr.y + pr.h);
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

/* EDIT on ANALOG (5 pages, 4 cards) to FM6 (4 pages, 3 cards): the screen as the 3 cards drawn on a clear one */
static void test_layout_change_full_redraw(void)
{
    static uint8_t a_ch[SCR_H][SCR_W], a_pal[SCR_H][SCR_W], a_def[256][32];

    fresh_view();
    open_on_clear(SLG_B_EDIT);
    fill(SLG_B_EDIT, 5);
    post();
    draw();
    CHECK(at(60, 2, "T2") && at(2, 13, "T3"));
    fill(SLG_B_EDIT, 4);                                  /* S+2: FM6, no FILTER card */
    title(2, "VOICE", SLG_GR_NONE, 0);
    title(3, "VOICE 2", SLG_GR_NONE, SLG_CF_JOIN);
    post();
    draw();
    memcpy(a_ch, host_ch, sizeof a_ch);
    memcpy(a_pal, host_pal, sizeof a_pal);
    memcpy(a_def, host_tdef, sizeof a_def);
    CHECK(!at(60, 2, "T2") && at(42, 2, "T1") && at(2, 13, "VOICE") && !strstr(host_row(13), "VOICE 2"));
    /* the same as the 3 cards drawn on a clear screen */
    open_on_clear(SLG_B_EDIT);
    post();
    draw();
    CHECK(same_screen(a_ch, a_pal, a_def));
}

/* More characters than the cache holds: the ones past it are drawn in the app font, on the bottom row of the two */
static void test_tall_cache_fallback(void)
{
    static const char *const V[9] = { "ABCD", "EFGH", "IJKL", "MNOP", "QRST", "UVWX", "YZ01", "2345", "6789" };
    uint8_t i, x, y, used[2 * PG_NTALL] = { 0 }, n = 0, small = 0;

    fresh_view();
    open_on_clear(SLG_B_EDIT);
    fill(SLG_B_EDIT, 5);
    for (i = 0; i < 9; i++)
        valw((uint8_t)(i >> 2), (uint8_t)(i & 3), "L", V[i], "", 4, 0);
    post();
    draw();
    for (y = 2; y < 24; y++)
        for (x = 0; x < SCR_W; x++) {
            if (is_tall(host_ch[y][x]) && !used[host_ch[y][x] - PG_TTALL]) {
                used[host_ch[y][x] - PG_TTALL] = 1;
                n++;
            }
            if (host_ch[y][x] >= '0' - 32 && host_ch[y][x] <= 'Z' - 32 && host_ch[y - 1][x] == 0 &&
                host_pal[y][x] == PAL_G4)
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
    static const char *const B[4] = { "YZ0", "345", "678", "9+-" };
    uint8_t c, i, x, y, small = 0;

    fresh_view();
    open_on_clear(SLG_B_EDIT);
    fill(SLG_B_EDIT, 5);
    for (c = 2; c < 4; c++)                               /* 24 characters, and 1 and 2 of the other values */
        for (i = 0; i < 4; i++)
            valw(c, i, "L", A[4 * (c - 2) + i], "", 3, 0);
    post();
    draw();
    hk_start();
    for (i = 0; i < 4; i++)                               /* 12 new characters, 4 pairs free */
        valw(3, i, "L", B[i], "", 3, 0);
    post();
    draw();
    CHECK(hk_end() == 0);
    for (y = 3; y < 24; y++)
        for (x = 0; x < SCR_W; x++)
            small |= host_ch[y][x] >= '+' - 32 && host_ch[y][x] <= 'Z' - 32 && host_ch[y - 1][x] == 0 &&
                     host_pal[y][x] == PAL_G4;
    CHECK(!small);                                        /* every value tall: none past the cache */
}

static void test_global_tag(void)
{
    uint8_t x;

    fresh_view();
    open_on_clear(SLG_B_FX);
    fx();
    post();
    draw();
    CHECK(at(57 - 7, 13, "GLOBAL") && host_pal[13][57 - 7] == PAL_HELP);   /* DLY 40..57 */
    CHECK(at(79 - 7, 13, "GLOBAL"));                                        /* REV/CHO 58..79 */
    CHECK(strstr(host_row(13), "GLOBAL") - host_row(13) == 57 - 7);         /* not on INSERT */
    for (x = 0; x < 40; x++)
        CHECK(host_pal[13][x] != PAL_HELP);
    /* every GLO card is of the song: no tag there */
    open_on_clear(SLG_B_GLO);
    fill(SLG_B_GLO, 5);
    for (x = 0; x < 5; x++)
        cd(x)[SLG_C_FLAGS] |= SLG_CF_GLOBAL;
    post();
    draw();
    CHECK(!strstr(host_row(2), "GLOBAL") && at(2, 2, "T0"));
}

/* COLOR (theme.h): a full draw loads the styles of the theme of the state, the titles of the cards without the frame
 * and the labels of the bar in the style of step 2; a new theme draws in full again; leaving for a screen without a
 * theme loads scr_styles_m2, for HOME it keeps them */
static void test_theme_on_full_draw(void)
{
    fresh_view();
    v.theme = TH_GREEN;
    open_on_clear(SLG_B_ENV);
    env();
    post();
    draw();
    CHECK(host_styles != scr_styles_m2 && host_styles[PAL_G4].ink == SCR_RGB(3, 7, 4));
    CHECK(at(2, 13, "LFO") && host_pal[13][2] == TH_S2 && at(2, 2, "ENV") && host_pal[2][2] == PAL_WHITE);
    CHECK(at(LC_TRACK_X, LC_BAR_Y, "TRACK") && host_pal[LC_BAR_Y][LC_TRACK_X] == TH_S2);
    CHECK(host_pal[LC_BAR_Y][LC_BPM_X] == TH_S2);
    v.theme = TH_MONO;
    draw();
    CHECK(host_styles == scr_styles_m2 && host_pal[13][2] == PAL_G4 && host_pal[LC_BAR_Y][LC_TRACK_X] == PAL_G3);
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
    uint8_t k, x, y, t;

    memset(host_tdef, 0, sizeof host_tdef);
    memset(host_tdef, 0x5A, TL_COUNT * 32);
    memcpy(mark, host_tdef, sizeof mark);
    CHECK(PG_TBOX3 >= TL_COUNT && PG_TKEY + 2 <= PG_TTALL && PG_TTALL + 2 * PG_NTALL - 1 == PG_TLAST);
    fresh_view();
    v.flags = SLS_F_PLAYING;
    v.trk[0].pos = 3;
    for (k = 0; k < NLAYS; k++) {
        open_on_clear(LAYS[k].btn);
        if (LAYS[k].btn == SLG_B_FX && LAYS[k].n == 7)
            fx();
        else if (LAYS[k].btn == SLG_B_ENV)
            env();
        else if (LAYS[k].btn == SLG_B_SEL)
            selarp();
        else
            fill_real(LAYS[k].btn, LAYS[k].n);
        post();
        draw();
        for (y = 0; y < SCR_H; y++)
            for (x = 0; x < SCR_W; x++) {
                t = host_ch[y][x];
                if (t >= TL_COUNT)
                    CHECK(t >= PG_TBOX3);   /* PG_TLAST is 255: no tile byte passes it */
            }
    }
    CHECK(memcmp(host_tdef, mark, sizeof mark) == 0);     /* none below TL_COUNT redefined */
    for (k = 0; k < 32; k++) {                            /* the keys: a solid cell, then its top row empty */
        CHECK(host_tdef[PG_TKEY][k] == 0x11);
        CHECK(host_tdef[PG_TKEY + 1][k] == (k < 4 ? 0 : 0x11));
    }
    for (t = PG_TBOX3; t < PG_TKEY + 2; t++) {            /* each fixed tile of the screen defined (the tall */
        for (k = 0, x = 0; x < 32; x++)                   /* ones as the characters come) */
            k |= host_tdef[t][x];
        CHECK(k != 0);
    }
}


/* ---- the live screen (task 5; the keys of O2) ---- */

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

/* 1 when value idx shows white (the frame): a cell of its place drawn in PAL_WHITE */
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

/* 1 when (x, y) is in the place of value idx or the ring round it */
static int in_ring(uint8_t idx, uint8_t x, uint8_t y)
{
    pg_rect_t r;

    return pages_rect(idx, &r) && x + 1 >= r.x && x <= r.x + r.w && y + 1 >= r.y && y <= r.y + 3;
}

/* 1 when every cell that differs from the snapshot is in place a or b (with their rings), on a border of their cards
 * (rows y0 and y0 + 10, columns x0 and x1: the box of the card framed is G3), or on the bar or the footer */
static int changed_in(uint8_t a, uint8_t b)
{
    uint8_t x, y;

    for (y = 0; y < SCR_H; y++)
        for (x = 0; x < SCR_W; x++)
            if ((host_ch[y][x] != snap_ch[y][x] || host_pal[y][x] != snap_pal[y][x]) && y != LC_BAR_Y &&
                y != LC_FSTEP_Y && y != LC_FTEXT_Y && !in_ring(a, x, y) && !in_ring(b, x, y) &&
                !(host_ch[y][x] >= PG_TBOX3 && host_ch[y][x] < PG_TBOX3 + 12) &&
                !(snap_ch[y][x] >= PG_TBOX3 && snap_ch[y][x] < PG_TBOX3 + 12) && host_pal[y][x] != PAL_WHITE &&
                snap_pal[y][x] != PAL_WHITE && host_pal[y][x] != TH_TITLE(TH_MONO))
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

/* Each key opens its screen framed on the first value of its family: C+N ENV, C+L LFO (ENV + LFO), C+K SEL, C+A ARP
 * (SEL + ARP); the status bar names the key, the footer the screen */
static void test_open_frames_family(void)
{
    env();
    live(LET_N);
    CHECK(frame_is(0) && lit(0) && at(LC_BUTTON_X, LC_BAR_Y, "ENV "));
    CHECK(strstr(host_row(LC_FTEXT_Y), "ENV LFO  5 PAGES  ENV") != 0);
    env();
    live(LET_L);
    CHECK(frame_is(8) && lit(8) && !lit(0) && at(LC_BUTTON_X, LC_BAR_Y, "LFO"));
    CHECK(strstr(host_row(LC_FTEXT_Y), "ENV LFO  5 PAGES  LFO") != 0);
    CHECK(host_ch[13][0] == PG_TBOX3 && host_ch[2][0] == PG_TBOX2);
    selarp();
    live(LET_K);
    CHECK(frame_is(0) && at(LC_BUTTON_X, LC_BAR_Y, "SEL"));
    selarp();
    live(LET_A);
    CHECK(frame_is(8) && lit(8) && at(LC_BUTTON_X, LC_BAR_Y, "ARP"));
    CHECK(strstr(host_row(LC_FTEXT_Y), "SEL ARP  4 PAGES  ARP") != 0);
    fx();
    live(LET_F);
    CHECK(frame_is(0));
}

/* The same key again: the first value of the next card of its own family, round; a card of two pages once. ENV has
 * one card (back to its first value), LFO two (LFO, LFO DEST); on GLO every card (DRUMS: CH4 is empty); another page
 * key of another screen is main's */
static void test_same_key_own_family(void)
{
    uint8_t i;

    env();
    live(LET_N);
    for (i = 0; i < 5; i++)
        key(ACT_DIAL_NEXT, 0);
    CHECK(frame_is(5));
    CHECK(key(ACT_PAGES, LET_N) == 1 && frame_is(0));
    CHECK(key(ACT_PAGES, LET_N) == 1 && frame_is(0));
    CHECK(key(ACT_PAGES, LET_L) == 1 && pages_btn == SLG_B_LFO && frame_is(8));
    CHECK(key(ACT_PAGES, LET_L) == 1 && frame_is(16));
    CHECK(key(ACT_PAGES, LET_L) == 1 && frame_is(8));
    for (i = 0; i < 5; i++)
        key(ACT_DIAL_NEXT, 0);
    CHECK(frame_is(13));                                  /* LFO 2: the second row of LFO */
    CHECK(key(ACT_PAGES, LET_L) == 1 && frame_is(16));
    selarp();
    live(LET_K);
    CHECK(key(ACT_PAGES, LET_K) == 1 && frame_is(0));
    CHECK(key(ACT_PAGES, LET_A) == 1 && pages_btn == SLG_B_ARP && frame_is(8));
    CHECK(key(ACT_PAGES, LET_A) == 1 && frame_is(8));
    fill(SLG_B_GLO, 5);
    empty(2, 0);
    live(LET_G);
    key(ACT_DIAL_NEXT, 0);
    CHECK(key(ACT_PAGES, LET_G) == 1 && frame_is(4));
    CHECK(key(ACT_PAGES, LET_G) == 1 && frame_is(9));
    CHECK(key(ACT_PAGES, LET_G) == 1 && frame_is(12));
    CHECK(key(ACT_PAGES, LET_G) == 1 && frame_is(0));
    CHECK(pages_point(17, 0) == 1);                       /* TEXTURE 2: the second row of TEXTURE */
    CHECK(key(ACT_PAGES, LET_G) == 1 && frame_is(0));
    CHECK(key(ACT_PAGES, LET_N) == 0 && key(ACT_PAGES, LET_P) == 0);
    CHECK(app_screen == SCREEN_PAGES && pages_btn == SLG_B_GLO);
}

/* C+L on the ENV + LFO screen opened with C+N: the frame to the first value of LFO, the image drawn kept (no full
 * draw, nothing to wait for), the bar LFO, the steps for LFO; the image the Pi writes for LFO (the same) draws
 * nothing; C+N back. Before the first image: the frame goes there when it comes. */
static void test_switch_family_keeps_image(void)
{
    env();
    live(LET_N);
    snap();
    host_cells = 0;
    CHECK(key(ACT_PAGES, LET_L) == 1 && pages_btn == SLG_B_LFO && app_screen == SCREEN_PAGES);
    draw();
    CHECK(lit(8) && !lit(0) && at(LC_BUTTON_X, LC_BAR_Y, "LFO"));
    CHECK(changed_in(0, 8));
    CHECK(frame_is(8) && sent_a[0] == SLG_B_LFO);
    sent_n = 0;
    post();                                               /* the Pi: the same image (its button ENV) */
    snap();
    host_cells = 0;
    draw();
    CHECK(host_cells == 0 && lit(8));
    CHECK(key(ACT_PAGES, LET_N) == 1 && pages_btn == SLG_B_ENV && frame_is(0) && lit(0) && !lit(8));
    /* not drawn yet */
    link();
    clear();
    app_screen = SCREEN_TRACKS;
    CHECK(pages_go(LET_N) == 0);
    CHECK(key(ACT_PAGES, LET_L) == 1 && pages_btn == SLG_B_LFO);
    post();
    draw();
    CHECK(frame_is(8) && lit(8));
}

/* UP and DOWN walk every value in reading order: a card of two pages its first row, then its second, then the next
 * card; past the empty places; round */
static void test_walk_merged_rows(void)
{
    static const uint8_t ORDER[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 18, 19, 0 };
    uint8_t i;

    env();
    live(LET_N);
    for (i = 1; i < sizeof ORDER; i++) {
        key(ACT_DIAL_NEXT, 0);
        CHECK(frame_is(ORDER[i]));
    }
    key(ACT_DIAL_PREV, 0);
    CHECK(frame_is(19));
    for (i = 0; i < 4; i++)
        key(ACT_DIAL_PREV, 0);
    CHECK(frame_is(14));
}

/* UP and DOWN on FX, past the empty places; the frame moves with only the two places drawn again (and the borders
 * of the two cards when the card changes) */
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
    snap();
    key(ACT_DIAL_NEXT, 0);
    draw();
    CHECK(changed_in(3, 4));
    CHECK(frame_is(4) && lit(4) && !lit(3));              /* FILTER, one value */
    CHECK(host_ch[2][29] == PG_TBOX3 && host_ch[2][0] == PG_TBOX2 && host_pal[2][31] == PAL_WHITE);
    CHECK(strstr(host_row(LC_FTEXT_Y), "FX  7 PAGES  FILTER") != 0);
    key(ACT_DIAL_NEXT, 0);
    CHECK(frame_is(8));                                   /* past the places FILTER does not have: SLICER */
    CHECK(pages_point(16, 0) == 1 && frame_is(16));       /* INSERT 2: the card is INSERT */
    CHECK(strstr(host_row(LC_FTEXT_Y), "FX  7 PAGES  INSERT ") != 0);
    key(ACT_DIAL_NEXT, 0);
    CHECK(frame_is(20));                                  /* DLY */
    key(ACT_DIAL_PREV, 0);
    key(ACT_DIAL_PREV, 0);
    CHECK(frame_is(15));
    CHECK(pages_point(4, 0) == 1);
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

/* The frame stays on a value that exists when the card set changes (EDIT ANALOG to FM6: 5 pages to 4), or when its
 * place empties: the value before it */
static void test_frame_clamped_when_cards_shrink(void)
{
    uint8_t i;

    fill(SLG_B_EDIT, 5);
    live(LET_E);
    for (i = 0; i < 3; i++)
        key(ACT_PAGES, LET_E);
    CHECK(frame_is(12));                                  /* VOICE */
    for (i = 0; i < 6; i++)
        key(ACT_DIAL_NEXT, 0);
    CHECK(frame_is(18) && lit(18));                       /* VOICE 2, its third */
    fill(SLG_B_EDIT, 4);
    post();
    draw();
    CHECK(frame_is(15) && lit(15));                       /* VOICE 2 is card 3 now: its last */
    CHECK(host_ch[13][0] == PG_TBOX3 && host_ch[2][0] == PG_TBOX2);
    key(ACT_DIAL_PREV, 0);
    CHECK(frame_is(14));
    empty(3, 2);
    post();
    draw();
    CHECK(frame_is(13) && lit(13) && !lit(14));
}

/* S+4 under ENV + LFO or SEL + ARP (opened by any of their keys): back to the screen it was opened from, with DRUM
 * TRACK (main says it); the steps of the frame still go (pages_leave, main draws the switch) */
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
    key(ACT_PAGES, LET_L);                                /* the other key of the screen: still closes */
    key(ACT_DIAL_CHANGE, 1);
    kbd_track = SLC_DRUMS;
    CHECK(pages_follow() == PG_F_BACK && app_screen == SCREEN_TRACKS && sent_n == 0);
    pages_leave();
    CHECK(sent_n == 0);                                   /* the step of track 0 does not go to the drum track */
    kbd_track = 0;
}

/* A track key in the frame of a step (S+2 under a held RIGHT): the step made on track 0 does not go once track 1 is
 * selected, nor a step made on the image of track 0 still shown; the image of track 1 takes them again */
static void test_step_not_sent_to_new_track(void)
{
    env();
    live(LET_N);
    key(ACT_DIAL_CHANGE, 1);
    kbd_track = 1;                                        /* main: select_track */
    draw();
    CHECK(sent_n == 0);
    key(ACT_DIAL_CHANGE, 1);                              /* the image of track 0 is still shown */
    draw();
    CHECK(sent_n == 0);
    im[SLG_H_TRACK] = 1;
    post();
    draw();
    CHECK(sent_n == 0);
    key(ACT_DIAL_CHANGE, 1);
    draw();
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

/* S+4 under FX: it stays, and the image of the drum track (six pages, five cards) draws it again; GLO stays too */
static void test_drum_select_fx_stays(void)
{
    fx();
    live(LET_F);
    CHECK(at(31, 2, "FILTER"));
    kbd_track = SLC_DRUMS;
    CHECK(pages_follow() == PG_F_NONE && app_screen == SCREEN_PAGES);
    fill(SLG_B_FX, 6);
    im[SLG_H_TRACK] = SLC_DRUMS;
    im[SLG_H_FLAGS] = SLG_HF_DRUM;
    post();
    draw();
    CHECK(at(2, 2, "T0") && at(13, 2, "T1") && at(2, 13, "T2") && at(42, 13, "T4"));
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

/* The mouse: a cell of a place frames its value (an empty place, a border, the bar: none), a drag or the wheel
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
    RUN(test_first_draw_frames_before_image);
    RUN(test_layouts_per_screen);
    RUN(test_values_tall);
    RUN(test_place_fixed);
    RUN(test_merged_card_rows_and_graph_once);
    RUN(test_frame_ring);
    RUN(test_value_change_rewrites_only_its_cells);
    RUN(test_graph_column_only);
    RUN(test_scale_piano_keys);
    RUN(test_scale_root_step_diff_only);
    RUN(test_layout_change_full_redraw);
    RUN(test_tall_cache_fallback);
    RUN(test_tall_tiles_kept);
    RUN(test_tall_sweep);
    RUN(test_global_tag);
    RUN(test_theme_on_full_draw);
    RUN(test_tiles_within_budget);
    RUN(test_open_sends_view_with_button);
    RUN(test_open_frames_family);
    RUN(test_same_key_own_family);
    RUN(test_switch_family_keeps_image);
    RUN(test_walk_merged_rows);
    RUN(test_walk_skips_empty);
    RUN(test_steps_coalesce_per_frame);
    RUN(test_c_step_ten);
    RUN(test_frame_clamped_when_cards_shrink);
    RUN(test_drum_select_closes_env);
    RUN(test_step_not_sent_to_new_track);
    RUN(test_drum_select_edit_opens_drums);
    RUN(test_drum_select_fx_stays);
    RUN(test_drum_track_env_key_says_drum_track);
    RUN(test_break_closes);
    RUN(test_mouse_frames_value);
    T_DONE();
}
