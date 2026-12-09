/* SPDX-License-Identifier: GPL-3.0-only */
/* song: see song.h; the cells are those of layout.h (LG_*, the header LV_*). The entries are ported from SLOOP
 * ui_song.c song_screen_draw (all 16 instead of 5) and the keys from song_screen_input, on the cells of the mockup
 * m4-files.html (screen 2). The help line, the header and the helpers are those of savel.c (savel.h, the same
 * bank). No apostrophes in this file (z88dk pragma pre-pass).
 *
 * zsdcc and the banked addresses (as erase.c): the tables of this bank are passed as arguments, never indexed in
 * line or kept in a local. */
#include <stdint.h>
#include <string.h>
#include "scr.h"
#include "layout.h"
#include "song.h"
#include "savel.h"
#include "cards.h"
#include "shared.h"
#include "screens.h"
#include "vals.h"
#include "kbd.h"
#include "../proto/sloop_cmd.h"

/* The screen bank SB_SONG (screens.h), with savel.c */
#ifdef __SDCC
#pragma codeseg BANK_30
#pragma constseg BANK_30
#endif

#define CH_DASH 45
#define CH_GTR  62

/* The dials ENTRY SECTION BARS LENGTH (vals.h): SLC_EDIT on the song order, the values shown from the song fields */
static const val_t V_SONG[4] = {
    { VK_EDIT, SLE_S_ENTRY, 0, 0 },
    { VK_EDIT, SLE_S_SECTION, 1, 0 },
    { VK_EDIT, SLE_S_BARS, 2, 0 },
    { VK_EDIT, SLE_S_COUNT, 3, 0 },
};
static const char *const DLABEL[4] = { "ENTRY", "SECTION", "BARS", "LENGTH" };

/* The dial framed as drawn: song_fsel of song_ram.asm on the Next (bank 30, with the variables of savel.c), set by
 * each full draw before it is read */
#ifdef __SDCC
extern uint8_t song_fsel;
#else
static uint8_t song_fsel;
#endif
#define c_fsel song_fsel

/* The table of the screen (the rule of vals.h), passed down, not kept in a local (steps.c use) */
static void use(vals_t *vl, const val_t *t, uint8_t n)
{
    if (vl->tab != t || vl->n != n)
        vals_set(vl, t, n);
}

static const char *pick(const char *const *t, uint8_t i)
{
    return t[i];
}

/* v in decimal, then s, into b */
static char *num(char *b, int16_t v, const char *s)
{
    char t[7];

    strcpy(b, sh_int(t, v));
    strcpy(b + strlen(b), s);
    return b;
}

/* ---- the entries ---- */

/* Entry i (SLOOP song_screen_draw): the marker, the number, the section tile, the bar with the progress under it,
 * the bars, the marker of the entry playing */
static void entry(const sl_view_t *v, uint8_t i)
{
    uint8_t r[41], y = LG_ENTRY_Y(i), n = v->song_n, cur = v->song_cur == i, in = i < n, sec, bars, used, w = 0;
    uint8_t prog = 0, j, c;
    char b[10];

    r[0] = cur ? (uint8_t)(CH_GTR - CH_SPACE) : 0;
    scr_tiles_diff(LG_MARK_X, y, r, 1, PAL_WHITE);
    num(b, i + 1, "");
    if (i < 9) {
        b[1] = b[0];
        b[0] = CH_SPACE;
        b[2] = 0;
    }
    sv_put(LG_NUM_X, y, 2, 0, b, !in ? PG_DIM : cur ? PAL_WHITE : PAL_G3);
    if (!in) {
        sv_put(LG_SEC_X, y, LG_SEC_W, 0, "-", PG_DIM);
        sv_put(LG_BAR_X, y, 41, 0, "", PAL_WHITE);
    } else {
        sec = v->song_e[i][0] & 3;
        bars = v->song_e[i][1];
        used = (v->sec_used >> sec) & 1;
        b[0] = (char)(CH_A + sec);
        b[1] = 0;
        sv_put(LG_SEC_X, y, LG_SEC_W, 1, b, used ? PAL_INV_T(sec) : PAL_HELP);
        w = (uint8_t)((bars + 1) >> 1);   /* a cell for two bars: 1..32 */
        if (w > 32)
            w = 32;
        if (w == 0)
            w = 1;
        if (v->song_pos == i) {
            prog = (uint8_t)((v->song_bar + 2) >> 1);
            if (prog > w)
                prog = w;
        }
        c = !used ? SG_BAR_G1 : cur ? SG_BAR_FULL : SG_BAR_G2;
        for (j = 0; j < w; j++)
            r[j] = SGT_BAR(c, j < prog);
        scr_tiles_diff(LG_BAR_X, y, r, w, c == SG_BAR_FULL ? PAL_INV_T(sec) : PAL_WHITE);
        if (used)
            num(b + 1, bars, bars == 1 ? " BAR" : " BARS");
        else
            strcpy(b + 1, "EMPTY");
        b[0] = CH_SPACE;
        sv_put(LG_BAR_X + w, y, 41 - w, 0, b, cur ? PAL_WHITE : PAL_G3);
    }
    r[0] = v->song_pos == i ? SGT_SQUARE : 0;
    scr_tiles_diff(LG_PLAY_X, y, r, 1, PAL_T(1));
}

/* The sections at the right: a swatch in the colour of each, used or empty */
static void sections(const sl_view_t *v)
{
    uint8_t k, used;
    char b[8];

    for (k = 0; k < 4; k++) {
        used = (v->sec_used >> k) & 1;
        sv_put(LG_PANEL_X, LG_SW_Y(k), 2, 0, "", used ? PAL_INV_T(k) : PAL_HELP);
        b[0] = (char)(CH_A + k);
        strcpy(b + 1, used ? " USED" : " EMPTY");
        sv_put(LG_PANEL_X + 3, LG_SW_Y(k), 10, 0, b, used ? PAL_G4 : PAL_G3);
    }
}

/* The dials: label, value, the frame on sel (their frames too when frames is set) */
static void dials(const sl_view_t *v, const char *const *labels, uint8_t sel, uint8_t frames)
{
    uint8_t k, cur = v->song_cur & 15;
    char b[8];

    for (k = 0; k < 4; k++) {
        if (frames)
            sv_box(LG_DIAL_CX(k) - 7, LS_DFRAME_Y0, 14, LS_DFRAME_Y1 - LS_DFRAME_Y0 + 1, k == sel);
        sv_centred(LG_DIAL_CX(k), LS_DLABEL_Y, pick(labels, k), PAL_G3);
        if (k == 0) {
            num(b, cur + 1, "/");
            num(b + strlen(b), v->song_n, "");
        } else if (k == 1) {
            b[0] = (char)(CH_A + (v->song_e[cur][0] & 3));
            b[1] = 0;
        } else {
            num(b, k == 2 ? v->song_e[cur][1] : v->song_n, "");
        }
        sv_centred(LG_DIAL_CX(k), LS_DVALUE_Y, b, k == sel ? PAL_WHITE : PAL_G4);
    }
}

/* ---- the screen ---- */

static void draw_full(void)
{
#ifdef __SDCC
    scr_style_t t[16];
#else
    static scr_style_t t[16];     /* the host screen keeps the pointer */
#endif
    uint8_t c, y;

    memcpy(t, scr_styles_m2, sizeof t);
    t[PG_DIM].ink = C_G2;
    sv_full(SCREEN_SONG, t, SGT_TITLE);
    memset(scr_tiledef(SGT_BAR(0, 0)), 0, (SGT_TITLE - SGT_BAR(0, 0)) * 32);
    for (c = 0; c < 3; c++)
        for (y = 0; y < 2; y++) {
            sv_span(SGT_BAR(c, y), 0, 7, 0, 7, ART_BLACK);
            sv_span(SGT_BAR(c, y), 2, 5, 0, 6, c == SG_BAR_FULL ? ART_FULL : c == SG_BAR_G2 ? ART_G2 : ART_G1);
            if (y)
                sv_span(SGT_BAR(c, y), 6, 7, 0, 7, ART_WHITE);
        }
    sv_span(SGT_SQUARE, 2, 5, 1, 6, ART_FULL);
    scr_text(LG_PANEL_X, LG_PANEL_Y, "SECTIONS", PAL_G4);
    c_fsel = 0xFF;
}

void song_draw(const sl_view_t *v, sl_diff_t d, uint8_t full)
{
    uint8_t i, f;

    use(&app_vals, V_SONG, 4);
    if (full) {
        draw_full();
        d = SLD_ALL;
    }
    if (v) {
        f = app_vals.sel != c_fsel;
        c_fsel = app_vals.sel;
        if (d & SLD_SONG) {
            for (i = 0; i < 16; i++)
                entry(v, i);
            sections(v);
            sv_put(LV_SUB_X, LV_SUB_Y, LV_SUB_W, 0, (v->song & SLS_G_SONGMODE) ? "SONG MODE" : "LOOP MODE",
                   (v->song & SLS_G_SONGMODE) ? PAL_T(3) : PAL_G3);
        }
        if (f || (d & SLD_SONG))
            dials(v, DLABEL, app_vals.sel, f);
        if (d & SLD_HEAD)
            sv_head(v, PAL_T(1));
    }
    sv_tick();
}

/* ---- the keys ---- */

void song_open(void)
{
    app_screen = SCREEN_SONG;
}

uint8_t song_key(act_t a, uint8_t rep)
{
    uint8_t b[5] = { 0, 0, 0, 0, 0 };

    (void)rep;
    use(&app_vals, V_SONG, 4);
    switch (a.k) {
    case ACT_REC:                         /* ENTER: the loop into the section of the cursor entry */
        b[0] = SLG_STORE;
        break;
    case ACT_OCT_DN:                      /* 1: loop / song */
        b[0] = SLG_MODE;
        break;
    case ACT_OCT_UP:                      /* 0 (twice: the Pi asks): load the section of the cursor entry */
        b[0] = SLG_LOAD;
        break;
    case ACT_DIAL_PREV:
    case ACT_DIAL_NEXT:
        vals_walk(&app_vals, a.k == ACT_DIAL_PREV ? -1 : 1);
        return 1;
    case ACT_DIAL_CHANGE:
        vals_step(&app_vals, a.arg, kbd_track, app_link.send);
        return 1;
    case ACT_HOME:                        /* BREAK: TRACKS */
        app_screen = SCREEN_TRACKS;
        return 1;
    default:
        return 0;
    }
    app_link.send(SLC_SONG, b);
    return 1;
}

void song_help(const char *msg)
{
    savel_help(msg);
}

void song_leave(void)
{
    sv_leave();
}
