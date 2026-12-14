/* SPDX-License-Identifier: GPL-3.0-only */
/* steps: see steps.h; the cells are those of layout.h (LS_*). The layout and texts are ported from SLOOP
 * ui_layers.c:813 layer_screen_draw (LY_STEP) on the cells of the mockup m3-seq.html. No apostrophes in this file
 * (z88dk pragma pre-pass).
 *
 * Nothing of what is on the screen is copied here but a few bytes (the c_* below): every part is drawn from the
 * state into a row of tiles, and scr_tiles_diff writes the cells of it that differ from the screen. A part drawn
 * again with nothing changed writes no cell; a playhead moving draws the band rows of two tiles only (O1: no
 * flicker, no clear but the switch to the layer). The tiles of this screen (TS_*) are defined by the full draw
 * only, so no small change touches a tile definition either. */
#include <stdint.h>
#include <string.h>
#include "scr.h"
#include "layout.h"
#include "steps.h"
#include "cards.h"
#include "shared.h"
#include "screens.h"
#include "kbd.h"
#include "../proto/sloop_cmd.h"
#include "../proto/sloop_pattern.h"
#define SL_IDS_NO_NAMES
#define SL_IDS_NO_LANES
#include "sloop_ids.h"

/* The screen bank SB_LAYERS (screens.h): code and rodata; the data and BSS stay resident */
#ifdef __SDCC
#pragma codeseg BANK_26
#pragma constseg BANK_26
#endif

#define NONE ((uint8_t)0xFF)

uint8_t steps_page;
uint16_t steps_down;
uint8_t steps_from;
#ifndef __SDCC
steps_work_t steps_work;
#define WORK(f) (steps_work.f++)
#define OVER() (steps_work.over = 1)
#else
#define WORK(f)
#define OVER()
#endif

/* What is on the screen: the track, page, playhead, held step, step keys down and the frame it was drawn with */
static uint8_t c_trk = NONE, c_page, c_pos, c_held, c_len, c_ok, c_drum, c_lane, c_fsel, c_play, c_hk;
static uint16_t c_down;
static uint8_t lk[8];             /* bit j % 8 of lk[j / 8]: step j has a lock (from the copy of the last tiles) */
static const uint8_t *c_pat;      /* the steps of the copy of the track shown */
/* The key-help line, drawn only while the layer is on the screen (c_shown: from its full draw to steps_leave) */
static uint8_t help_t, help_dirty, c_shown;
static const char *help_msg;
static const char *status_msg;

static const char KEYS[] = "1234QWERASDFZXCV";
static const char NN[] = "C C#D D#E F F#G G#A A#B ";
static const char *const SDIV[9] = { "1/4", "1/8", "1/16", "1/32", "8T", "16T", "1/2", "1BAR", "2BAR" };
static const char *const LEVEL[4] = { "GHOST", "SOFT", "NORM", "HARD" };
static const char *const FILLN[3] = { "NORMAL", "FILL", "NO FILL" };
static const char *const LANE[16] = {
    "KICK", "KICK2", "SNARE", "CLAP", "HAT", "OPEN", "PEDAL", "RIM",
    "SNR 2", "TOM L", "TOM H", "CRASH", "RIDE", "SHAKE", "CONGA", "BELL",
};
/* The fill of a step by its level (sloop_pattern.h SLP_LV_*: NORM, GHOST, SOFT, HARD) */
static const uint8_t LVPAL[4] = { PS_NORM, PS_GHOST, PS_SOFT, PAL_INV_WHITE };
/* The values (vals.h): vi is where SLS_VALS has each on SLV_STEPS */
static const val_t V_FREE[4] = {
    { VK_EDIT, SLE_PEN, 0, 0 },
    { VK_PARAM, SL_P_SDIV, 1, 0 },
    { VK_PARAM, SL_P_SSWING, 2, 0 },
    { VK_PARAM, SL_P_SLEN, 3, 0 },
};
static const val_t V_HELD[7] = {
    { VK_EDIT, SLE_H_NOTE, 0, 0 },
    { VK_EDIT, SLE_H_VEL, 1, 0 },
    { VK_EDIT, SLE_H_RAT, 2, 0 },
    { VK_EDIT, SLE_H_NUDGE, 3, 0 },
    { VK_EDIT, SLE_H_LOCKPAR, 4, 0 },
    { VK_EDIT, SLE_H_LOCKVAL, 5, 0 },
    { VK_EDIT, SLE_H_FILL, 6, 0 },
};
/* On the drum track the first is the pen lane (SLE_PEN works with or without a step held) */
static const val_t V_HELD_D[7] = {
    { VK_EDIT, SLE_PEN, 0, 0 },
    { VK_EDIT, SLE_H_VEL, 1, 0 },
    { VK_EDIT, SLE_H_RAT, 2, 0 },
    { VK_EDIT, SLE_H_NUDGE, 3, 0 },
    { VK_EDIT, SLE_H_LOCKPAR, 4, 0 },
    { VK_EDIT, SLE_H_LOCKVAL, 5, 0 },
    { VK_EDIT, SLE_H_FILL, 6, 0 },
};

/* ---- text ---- */

/* s after the string in b (strcat, here in the bank: the library one would be resident) */
static char *cat(char *b, const char *s)
{
    char *d = b;

    while (*d)
        d++;
    while ((*d++ = *s++) != 0)
        ;
    return b;
}

/* s in a field of w cells at (x, y) from cell dx, the rest blank, all in text style pal */
static void put(uint8_t x, uint8_t y, uint8_t w, uint8_t dx, const char *s, uint8_t pal)
{
    uint8_t b[SCR_W];

    memset(b, 0, w);
    for (; *s; s++, dx++) {
        if (dx >= w) {
            OVER();
            break;
        }
        b[dx] = (uint8_t)(*s - CH_SPACE);
    }
    scr_tiles_diff(x, y, b, w, pal);
}

/* s centred on the left edge of column cx, in the 12 cells round it */
static void centred(uint8_t cx, uint8_t y, const char *s, uint8_t pal)
{
    put(cx - 6, y, 12, (uint8_t)(6 - (strlen(s) >> 1)), s, pal);
}

/* The name of note n (60: C4) into b */
static char *note_name(char *b, uint8_t n)
{
    const char *p = NN + 2 * (n % 12);
    char t[7], *e = b;

    *e++ = p[0];
    if (p[1] != CH_SPACE)
        *e++ = p[1];
    strcpy(e, sh_int(t, (int16_t)(n / 12) - 1));
    return b;
}

/* v in decimal, then s, into b */
static char *num(char *b, int16_t v, const char *s)
{
    char t[7];

    strcpy(b, sh_int(t, v));
    cat(b, s);
    return b;
}

static int16_t clamp(int16_t v, int16_t lo, int16_t hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

/* ---- tiles and styles ---- */

/* Pixels x0..x1 of row y of tile t (on into t + 1 from x 8) in colour index c: a byte (two pixels) at a time
 * where the span starts on an even pixel and ends on an odd one, as all but the rule do */
static void hspan(uint8_t t, uint8_t y, uint8_t x0, uint8_t x1, uint8_t c)
{
    uint8_t *row = scr_tiledef(t) + (y << 2), *d;

    for (; x0 <= x1; x0++) {
        d = row + ((x0 >> 3) << 5) + ((x0 & 7) >> 1);
        if (!(x0 & 1) && x0 < x1) {
            *d = (uint8_t)(c << 4 | c);
            x0++;
        } else {
            *d = (x0 & 1) ? (uint8_t)((*d & 0xF0) | c) : (uint8_t)((*d & 0x0F) | (c << 4));
        }
    }
}

/* The tiles of the screen (steps.h TS_*): the bands, dots and edges of a step tile, the rule, the transport, the
 * title */
static void art(void)
{
    uint8_t b, y, c, r;

    memset(scr_tiledef(TS_BAND(1)), 0, (TS_TITLE - TS_BAND(1)) * 32);
    for (b = 0; b < 3; b++) {
        c = b == 1 ? ART_WHITE : ART_RED;
        for (y = 0; y < 8; y++) {
            if (b && y < 2) {             /* the band on the top 2 rows */
                hspan(TS_BAND(b), y, 0, 7, c);
                hspan(TS_DOT(b), y, 0, 7, c);
                hspan(TS_EDGE(b), y, 0, 5, c);
            }
            if (y >= 3 && y < 6)          /* the dot */
                hspan(TS_DOT(b), y, 2, 5, ART_INK);
            hspan(TS_EDGE(b), y, 6, 7, ART_BLACK);
        }
    }
    for (y = 0; y < 8; y++) {
        hspan(TS_BOT_EDGE, y, 6, 7, ART_BLACK);
        hspan(TS_VRULE, y, 3, 4, ART_G2);
        r = y < 4 ? y : 7 - y;            /* the transport: a white triangle playing, a G3 square stopped */
        hspan(TS_PLAY, y, 4, (uint8_t)(5 + (r << 1)), ART_WHITE);
        if (y && y < 7)
            hspan((uint8_t)(TS_PLAY + 2), y, 4, 11, ART_G3);
    }
    for (y = 6; y < 8; y++) {
        hspan(TS_BOT, y, 0, 7, ART_BLACK);
        hspan(TS_BOT_EDGE, y, 0, 5, ART_BLACK);
    }
    for (b = 0; b < 5; b++)
        scr_glyph_big((uint8_t)(TS_TITLE + 4 * b), (uint8_t)"STEPS"[b], ART_INK, ART_BG);
}

static void style(scr_style_t *s, uint16_t bg, uint16_t ink, const scr_style_t *r)
{
    s->bg = bg;
    s->ink = ink;
    s->full = r->full;
    s->mid = r->mid;
    s->dim = r->dim;
}

/* The text styles of the layer for track k (steps.h) */
static void styles(uint8_t k)
{
#ifdef __SDCC
    scr_style_t t[16];
#else
    static scr_style_t t[16];     /* the host screen keeps the pointer */
#endif
    const scr_style_t *r = &scr_styles_m2[PAL_T(k)];

    memcpy(t, scr_styles_m2, sizeof t);
    style(&t[PS_GHOST], r->dim, C_BLACK, r);
    style(&t[PS_SOFT], r->mid, C_BLACK, r);
    style(&t[PS_NORM], r->full, C_BLACK, r);
    style(&t[PS_KEY], C_G1, C_G3, r);
    style(&t[PS_TK], C_BLACK, r->full, r);
    scr_styles(t);
}

/* ---- the steps ---- */

/* Step j has a dot: a nudge or a lock */
static uint8_t dot(uint8_t j)
{
    return c_ok && (c_pat[SLP_MICRO - SLP_STEPS + j] || ((lk[j >> 3] >> (j & 7)) & 1));
}

/* The label of a step as tiles in r[0..2] (the font from tile 0, at character 32): its number 1..64 from the
 * second cell; its first note from the second cell, or the first for three characters (D#3, C-1; C#-1 shows as
 * C#-). No division and no string: 64 of them are a large part of a full draw (O1). */
#define G(c) ((uint8_t)((c) - CH_SPACE))
#define CH_0     48
#define CH_MINUS 45

static void label_num(uint8_t *r, uint8_t n)
{
    uint8_t t = 0;

    while (n >= 10) {
        n -= 10;
        t++;
    }
    if (t) {
        r[1] = G(CH_0 + t);
        r[2] = G(CH_0 + n);
    } else {
        r[1] = G(CH_0 + n);
    }
}

static void label_note(uint8_t *r, uint8_t n)
{
    const char *p;
    uint8_t o = 0;                    /* the octave + 1 */

    while (n >= 12) {
        n -= 12;
        o++;
    }
    p = NN + 2 * n;
    if (p[1] != CH_SPACE) {
        r[0] = G(p[0]);
        r[1] = G(p[1]);
        r[2] = o ? G(CH_0 + o - 1) : G(CH_MINUS);
    } else if (o) {
        r[1] = G(p[0]);
        r[2] = G(CH_0 + o - 1);
    } else {
        r[0] = G(p[0]);
        r[1] = G(CH_MINUS);
        r[2] = G(CH_1);
    }
}

/* Tile j (block j / 16), all its rows or (all 0) the band row only (SLOOP layer_screen_draw LY_STEP) */
static void tile(uint8_t j, uint8_t all)
{
    const uint8_t *s = c_pat;
    uint8_t i = j & 15, b = j >> 4, x, y, pal = PAL_HELP, lb = 0, bd, n;
    uint8_t r[LS_TILE_W];

    x = (uint8_t)(LS_BLK_X(0) + (b << 4) + (b << 2) + ((i & 3) << 2));   /* LS_TILE_X(b, i) */
    y = (uint8_t)(LS_TILE_Y(0) + (i & 0x0C));                            /* LS_TILE_Y(i) */
    if (j >= c_len) {                 /* past the length: black */
        r[0] = r[1] = r[2] = r[3] = 0;
        for (n = 0; n < (all ? LS_TILE_H : 1); n++)
            scr_tiles_diff(x, y + n, r, LS_TILE_W, PAL_WHITE);
        return;
    }
    if (c_ok) {                       /* lb: 1 a note, 2 a tie (synth), 3 a hit (drums) */
        s = c_pat + ((uint16_t)j << 3) + ((uint16_t)j << 1);
        if (c_drum) {
            if ((s[SLP_D_ON + (c_lane >> 3)] >> (c_lane & 7)) & 1) {
                lb = 3;
                pal = LVPAL[(s[SLP_D_LVL + (c_lane >> 2)] >> ((c_lane & 3) << 1)) & 3];
            }
        } else if (s[SLP_S_TIME] == SLP_ST_NOTE && s[SLP_S_N]) {
            lb = 1;
            pal = LVPAL[s[SLP_S_LVL] & 3];
        } else if (s[SLP_S_TIME] == SLP_ST_TIE) {
            lb = 2;
        }
    }
    bd = (j == c_held || (b == steps_page && ((steps_down >> i) & 1))) ? 2 : j == c_pos ? 1 : 0;
    r[0] = r[1] = bd ? TS_BAND(bd) : TS_BG;
    r[2] = dot(j) ? TS_DOT(bd) : r[0];
    r[3] = TS_EDGE(bd);
    scr_tiles_diff(x, y, r, LS_TILE_W, pal);
    if (!all)
        return;
    WORK(tiles);
    r[0] = b == steps_page ? G(KEYS[i]) : TS_BG;
    r[1] = r[2] = TS_BG;
    r[3] = TS_EDGE(0);
    scr_tiles_diff(x, y + LS_KEY_DY, r, LS_TILE_W, (lb & 1) || b != steps_page ? pal : PS_KEY);
    r[0] = r[1] = r[2] = TS_BG;
    if (lb == 1)
        label_note(r, s[SLP_S_NOTE]);
    else if (lb == 2)
        r[1] = r[2] = G(CH_MINUS);
    else
        label_num(r, (uint8_t)(j + 1));
    scr_tiles_diff(x, y + LS_LABEL_DY, r, LS_TILE_W, pal);
    r[0] = r[1] = r[2] = TS_BOT;
    r[3] = TS_BOT_EDGE;
    scr_tiles_diff(x, y + LS_TILE_H - 1, r, LS_TILE_W, pal);
}

/* Every tile, the locks taken from the copy first */
static void tiles(void)
{
    const uint8_t *p = PAT(c_trk) + SLP_LOCKS;
    uint8_t j;

    c_pat = PAT(c_trk) + SLP_STEPS;
    memset(lk, 0, sizeof lk);
    for (j = 0; j < SLP_NLOCK; j++, p += 4)
        if (*p < SLP_NSTEP)
            lk[*p >> 3] |= (uint8_t)(1 << (*p & 7));
    for (j = 0; j < SLP_NSTEP; j++)
        tile(j, 1);
}

/* The white frame on the cells round a w x h box from (x0, y0) (on), or blanks there */
static void box(uint8_t x0, uint8_t y0, uint8_t w, uint8_t h, uint8_t on)
{
    uint8_t r[LS_BLK_W + 2], y, e;

    r[0] = on ? TL_FRAME_TL : 0;
    memset(r + 1, on ? TL_FRAME_T : 0, w - 2);
    r[w - 1] = on ? TL_FRAME_TR : 0;
    scr_tiles_diff(x0, y0, r, w, PAL_WHITE);
    for (y = y0 + 1; y < y0 + h - 1; y++) {
        e = on ? TL_FRAME_L : 0;
        scr_tiles_diff(x0, y, &e, 1, PAL_WHITE);
        e = on ? TL_FRAME_R : 0;
        scr_tiles_diff(x0 + w - 1, y, &e, 1, PAL_WHITE);
    }
    r[0] = on ? TL_FRAME_BL : 0;
    memset(r + 1, on ? TL_FRAME_B : 0, w - 2);
    r[w - 1] = on ? TL_FRAME_BR : 0;
    scr_tiles_diff(x0, y0 + h - 1, r, w, PAL_WHITE);
}

/* The labels over the four blocks, white over the page, and the frame moved from block c_page to the page */
static void blocks(void)
{
    uint8_t b, pal;
    char s[12], t[7];

    for (b = 0; b < 4; b++) {
        pal = b == steps_page ? PAL_WHITE : PAL_G3;
        num(s, 16 * b + 1, "-");
        cat(s, sh_int(t, 16 * b + 16));
        put(LS_BLK_X(b), LS_BLABEL_Y, LS_BLK_W - 5, 0, s, pal);
        strcpy(s, "KEY 5");
        s[4] = (char)(CH_1 + 4 + b);
        put(LS_BLK_X(b) + LS_BLK_W - 5, LS_BLABEL_Y, 5, 0, s, pal);
    }
    if (c_page < 4)
        box(LS_BLK_X(c_page) - 1, LS_FRAME_Y0, LS_BLK_W + 2, LS_FRAME_Y1 - LS_FRAME_Y0 + 1, 0);
    box(LS_BLK_X(steps_page) - 1, LS_FRAME_Y0, LS_BLK_W + 2, LS_FRAME_Y1 - LS_FRAME_Y0 + 1, 1);
}

/* ---- the header ---- */

static void sub(const sl_view_t *v)
{
    char b[LS_SUB_W + 1], t[7];
    uint8_t pages = (uint8_t)((c_len + 15) >> 4);

    if (v->held_n) {
        strcpy(b, "LOCK ");
        cat(b, v->txt[0]);
        cat(b, " ");
        cat(b, v->txt[1]);
        put(LS_SUB_X, LS_SUB_Y, LS_SUB_W, 0, b, PAL_G4);
        return;
    }
    strcpy(b, "TRACK ");
    cat(b, sh_int(t, c_trk + 1));
    if (pages > 1) {
        cat(b, "   PAGE ");
        cat(b, sh_int(t, steps_page + 1));
        cat(b, "/");
        cat(b, sh_int(t, pages));
    }
    put(LS_SUB_X, LS_SUB_Y, LS_SUB_W, 0, b, PAL_G3);
}

static void head(const sl_view_t *v)
{
    uint8_t r[2], play = (v->flags & SLS_F_PLAYING) ? 1 : 0, n;
    char b[12];

    if (play != c_play) {
        c_play = play;
        r[0] = (uint8_t)(TS_PLAY + 2 * !play);
        r[1] = (uint8_t)(r[0] + 1);
        scr_tiles_diff(LS_PLAY_X, 0, r, 2, PAL_WHITE);
    }
    if (c_pos == NONE) {
        put(LS_BARBEAT_X, 0, 4, 0, "LOOP", PAL_G3);
    } else {
        num(b, (c_pos >> 4) + 1, ".");
        n = (uint8_t)strlen(b);
        b[n] = (char)(CH_1 + ((c_pos >> 2) & 3));
        b[n + 1] = 0;
        put(LS_BARBEAT_X, 0, 4, 0, b, PAL_WHITE);
    }
    put(LS_BPM_X, 0, SCR_W - LS_BPM_X, 0, num(b, clamp(v->bpm, 0, 999), " BPM"), PAL_G4);
    put(LS_TTILE_X, LS_TRACK_Y, 3, 1, num(b, c_trk + 1, ""), PS_NORM);
}

/* ---- the dials and the panel ---- */

/* The text of dial k (0..3) */
static const char *dial_text(const sl_view_t *v, uint8_t k, char *b)
{
    int16_t x = v->vals[k];
    char t[7];

    if (v->held_n) {
        switch (k) {
        case 0:
            return c_drum ? LANE[x & 15] : note_name(b, (uint8_t)clamp(x, 0, 127));
        case 1:
            return c_drum ? LEVEL[x & 3] : num(b, x, "");
        case 2:
            strcpy(b, "X");               /* the ratchet X1..X4 */
            cat(b, sh_int(t, clamp(x, 0, 3) + 1));
            return b;
        default:
            strcpy(b, x > 0 ? "+" : "");  /* the nudge, signed */
            cat(b, sh_int(t, x));
            return b;
        }
    }
    switch (k) {
    case 0:  return v->txt[0];
    case 1:  return SDIV[clamp(x, 0, 8)];
    case 2:  return num(b, x, "%");
    default: return num(b, x, "");
    }
}

static const char *dial_label(uint8_t held, uint8_t k)
{
    switch (k) {
    case 0:  return c_drum ? "SOUND" : "NOTE";
    case 1:  return held ? (c_drum ? "LEVEL" : "VEL") : "DIV";
    case 2:  return held ? "RATCHET" : "SWING";
    default: return held ? "NUDGE" : "STEPS";
    }
}

static void dials(const sl_view_t *v, uint8_t frames)
{
    uint8_t k;
    char b[12];

    for (k = 0; k < 4; k++) {
        if (frames)
            box(LS_DIAL_CX(k) - 7, LS_DFRAME_Y0, 14, LS_DFRAME_Y1 - LS_DFRAME_Y0 + 1, k == c_fsel);
        centred(LS_DIAL_CX(k), LS_DLABEL_Y, dial_label(v->held_n, k), PAL_G3);
        centred(LS_DIAL_CX(k), LS_DVALUE_Y, dial_text(v, k, b), k == c_fsel ? PAL_WHITE : PAL_G4);
    }
}

/* A row of the panel: label in G3 in w cells, then the value in white to the end */
static void prow(uint8_t y, const char *label, uint8_t w, const char *val)
{
    put(LS_PANEL_X, y, w, 0, label, PAL_G3);
    put(LS_PANEL_X + w, y, LS_PANEL_W - w, 0, val, PAL_WHITE);
}

static void panel(const sl_view_t *v)
{
    uint8_t x = LS_PANEL_X, y;
    char b[20], t[7];

    if (!v->held_n) {
        put(x, LS_PANEL_Y(0) - 1, LS_PANEL_W, 0, "", PAL_WHITE);
        prow(LS_PANEL_Y(0), "LOCKS", LS_PANEL_VDX, num(b, v->vals[4], "/24"));
        put(x, LS_PANEL_Y(1) - 1, LS_PANEL_W, 0, "", PAL_WHITE);
        prow(LS_PANEL_Y(1), "FILL STEPS", LS_PANEL_VDX, num(b, v->vals[5], ""));
        put(x, LS_PANEL_Y(2) - 1, LS_PANEL_W, 0, "", PAL_WHITE);
        prow(LS_PANEL_Y(2), "NUDGED", LS_PANEL_VDX, num(b, v->vals[6], ""));
        put(x, LS_PANEL_Y(2) + 1, LS_PANEL_W, 0, "", PAL_WHITE);
        put(x, LS_PANEL_Y(2) + 2, LS_PANEL_W, 0, "", PAL_WHITE);
        return;
    }
    /* LOCK: the parameter (TXT 0) and its value (TXT 1), each boxed while framed (values 4 and 5) */
    put(x, LS_PANEL_Y(0) - 1, LS_LPAR_DX - 1, 0, "", PAL_WHITE);
    put(x, LS_PANEL_Y(0) + 1, LS_LPAR_DX - 1, 0, "", PAL_WHITE);
    put(x, LS_PANEL_Y(0), LS_LPAR_DX - 1, 0, "LOCK", PAL_G3);
    box(x + LS_LPAR_DX - 1, LS_PANEL_Y(0) - 1, LS_LPAR_W + 2, 3, c_fsel == 4);
    put(x + LS_LPAR_DX, LS_PANEL_Y(0), LS_LPAR_W, 0, v->txt[0], PS_TK);
    box(x + LS_LVAL_DX - 1, LS_PANEL_Y(0) - 1, LS_LVAL_W + 2, 3, c_fsel == 5);
    put(x + LS_LVAL_DX, LS_PANEL_Y(0), LS_LVAL_W, 0, v->txt[1], PAL_WHITE);
    /* FILL (value 6), then the step and its locks */
    for (y = LS_FILL_Y - 1; y <= LS_FILL_Y + 1; y++) {
        put(x, y, LS_LPAR_DX - 1, 0, y == LS_FILL_Y ? "FILL" : "", PAL_G3);
        put(x + LS_LPAR_DX + LS_FILL_W + 1, y, LS_PANEL_W - LS_LPAR_DX - LS_FILL_W - 1, 0, "", PAL_WHITE);
    }
    box(x + LS_LPAR_DX - 1, LS_FILL_Y - 1, LS_FILL_W + 2, 3, c_fsel == 6);
    put(x + LS_LPAR_DX, LS_FILL_Y, LS_FILL_W, 0, FILLN[clamp(v->vals[6], 0, 2)], PAL_WHITE);
    strcpy(b, "STEP ");
    cat(b, sh_int(t, v->held_step + 1));
    put(x, LS_FILL_Y + 2, LS_PANEL_W, 0, b, PAL_WHITE);
    strcpy(b, "LOCKS ON IT ");
    cat(b, sh_int(t, v->vals[7]));
    put(x, LS_FILL_Y + 3, LS_PANEL_W, 0, b, PAL_G3);
}

/* ---- the key-help line ---- */

static void help(void)
{
    char b[SCR_W];
    const char *s = b;
    uint8_t pal = PAL_MSG;

    help_dirty = 0;
    if (!c_shown)                     /* not drawn yet, or gone: nothing over another screen (it waits) */
        return;
    if (help_t) {
        s = help_msg;
    } else if (status_msg) {
        s = status_msg;
    } else {
        pal = PAL_HELP;
        if (c_hk) {
            strcpy(b, "HOLDING ");
            b[8] = (char)(c_hk & 0x7F);
            b[9] = 0;
            cat(b, (c_hk & 0x80) ? ": ARROWS SOUND LEVEL" : ": ARROWS NOTE VEL");
            cat(b, " RATCHET NUDGE LOCK FILL  DELETE CLEARS");
        } else {
            strcpy(b, "TAP: SET/CLEAR  HOLD: EDIT  5-8 PAGE  ARROWS DIAL  S+S CLOSE");
        }
    }
    put(0, LS_HELP_Y, SCR_W, 1, s, pal);
}

void steps_help(const char *msg)
{
    help_msg = msg;
    help_t = msg ? STEPS_HELP_FRAMES : 0;
    help();
}

void steps_status(const char *msg)
{
    status_msg = msg;
    help();
}

/* ---- the screen ---- */

/* The table of the layer (the rule of vals.h): passed down, not kept in a local, since zsdcc stores a banked
 * address into a stack local by its high byte (sym / 256), which z80asm warns of */
static void use(vals_t *vl, const val_t *t, uint8_t n)
{
    if (vl->tab != t || vl->n != n)
        vals_set(vl, t, n);
}

static void use_vals(const sl_view_t *v, vals_t *vl)
{
    if (!v->held_n)
        use(vl, V_FREE, 4);
    else if (v->trk[v->sel & 3].engine == SLS_ENGINE_DRUMS)
        use(vl, V_HELD_D, 7);
    else
        use(vl, V_HELD, 7);
}

/* The switch to the layer (task 13 fix round 2, owner O1: a red box flickered in the top left): first the clear,
 * so the screen before goes at once in its own colours; then the styles of the layer for track k, before any
 * cell is drawn in them (slot 13, PS_TK, is white on red in the milestone 2 table); then what never changes */
static void draw_full(uint8_t k)
{
    uint8_t r[2][10], i;

    WORK(fulls);
    scr_fill(0, 0, SCR_W, SCR_H, CH_SPACE, PAL_WHITE);
    styles(k);
    c_trk = k;
    c_shown = 1;
    art();
    for (i = 0; i < 20; i++)
        r[(i >> 1) & 1][2 * (i >> 2) + (i & 1)] = (uint8_t)(TS_TITLE + i);
    scr_tiles(LS_TITLE_X, 0, r[0], 10, PS_TK);
    scr_tiles(LS_TITLE_X, 1, r[1], 10, PS_TK);
    scr_tfill(0, LS_RULE_Y, SCR_W, 1, TL_RULE, PAL_WHITE);
    scr_tfill(0, LS_DRULE_Y, SCR_W, 1, TL_RULE, PAL_WHITE);
    scr_tfill(LS_PRULE_X, LS_DRULE_Y + 1, 1, LS_HELP_Y - LS_DRULE_Y - 1, TS_VRULE, PAL_WHITE);
    scr_text(LS_TRACK_X, LS_TRACK_Y, "TRACK", PAL_G3);
    c_page = c_fsel = c_play = NONE;
    c_pos = c_held = c_lane = NONE;
    c_hk = 0;                         /* the help of no step held (help_dirty draws it), also with no state */
    help_dirty = 1;
}

void steps_leave(void)
{
    scr_fill(0, 0, SCR_W, SCR_H, CH_SPACE, PAL_WHITE);
    scr_styles(scr_styles_m2);
    c_shown = 0;
    c_trk = NONE;
}

void steps_draw(const sl_view_t *v, vals_t *vl, sl_diff_t diff, uint8_t full, uint8_t ok)
{
    uint8_t sel, d, pg, pos, held, lane, hk, i;
    uint16_t dn;

    if (full) {
        draw_full(v ? v->sel & 3 : 0);    /* no state yet: the colours of track 1, no red slot */
        diff = SLD_ALL;
    }
    if (help_t && !--help_t)
        help_dirty = 1;
    if (!v) {
        if (help_dirty)
            help();
        return;
    }
    sel = v->sel & 3;
    if (sel != c_trk) {
        c_trk = sel;
        styles(sel);
        diff = SLD_ALL;
    }
    use_vals(v, vl);
    c_drum = v->trk[sel].engine == SLS_ENGINE_DRUMS;
    c_len = (uint8_t)clamp(v->trk[sel].slen, 0, SLP_NSTEP);
    ok = (ok >> sel) & 1;
    pos = ((v->flags & SLS_F_PLAYING) && (uint8_t)v->trk[sel].pos < SLP_NSTEP) ? (uint8_t)v->trk[sel].pos : NONE;
    held = v->held_n ? v->held_step : NONE;
    lane = c_drum ? (uint8_t)(v->vals[0] & 15) : 0;
    d = (diff & (SLD_HEAD | SLD_VALS | SLD_TRK(sel))) != 0;   /* the texts */
    pg = steps_page != c_page;
    /* the tiles: all of them (each writes only what changed) when the copy, the length, the page, the held step
     * or the pen lane of the drums changed; else the band rows of those the playhead or a step key left or
     * reached. Not for every value: a dial turned must not cost a pass of the 64 (O1). */
    if (pg || ok != c_ok || held != c_held || lane != c_lane || (diff & (SLD_PAT(sel) | SLD_TRK(sel)))) {
        c_ok = ok;
        c_pos = pos;
        c_held = held;
        c_lane = lane;
        tiles();
    } else {
        if (pos != c_pos) {           /* the playhead: the band rows of two tiles */
            i = c_pos;
            c_pos = pos;
            if (i != NONE)
                tile(i, 0);
            if (pos != NONE)
                tile(pos, 0);
        }
        dn = steps_down ^ c_down;     /* the step keys: the red bands */
        for (i = 0; i < 16; i++, dn >>= 1)
            if (dn & 1)
                tile((uint8_t)(16 * steps_page + i), 0);
    }
    c_down = steps_down;
    if (pg) {
        blocks();
        c_page = steps_page;
    }
    if (d || pg)
        sub(v);
    if (diff & (SLD_HEAD | SLD_POS))
        head(v);
    i = vl->sel != c_fsel;
    c_fsel = vl->sel;
    if (d || i)
        dials(v, i);
    if (d || (i && v->held_n))
        panel(v);
    hk = v->held_n ? (uint8_t)(KEYS[v->held_step & 15] | (c_drum ? 0x80 : 0)) : 0;
    if (hk != c_hk) {
        c_hk = hk;
        help_dirty = 1;
    }
    if (help_dirty)
        help();
}

/* ---- the keys ---- */

void steps_open(void)
{
    if (!SCREEN_IS_LAYER(app_screen))     /* over another layer: its origin stays (the layers replace each other) */
        steps_from = app_screen;
    app_screen = SCREEN_STEPS;
    steps_down = 0;
}

/* The ups lost: a step key down whose key kbd_held no longer shows gets its up now */
static void heal(steps_send_t send)
{
    uint8_t a[5] = { 0, 0, 0, 0, 0 }, i, r;

    for (i = 0; i < 16; i++) {
        if (!((steps_down >> i) & 1))
            continue;
        r = i >> 2;
        if ((kbd_held(3 - r) >> ((i & 3) + (r == 3))) & 1)
            continue;
        a[0] = (uint8_t)(16 * steps_page + i);
        if (send(SLC_STEP, a))
            steps_down &= (uint16_t)~(1U << i);
    }
}

uint8_t steps_key(act_t a, const sl_view_t *v, vals_t *vl, uint8_t track, steps_send_t send)
{
    uint8_t b[5] = { 0, 0, 0, 0, 0 }, i;
    uint16_t bit;

    heal(send);
    switch (a.k) {
    case ACT_TILE:
        i = (uint8_t)a.arg & 15;
        bit = (uint16_t)(1U << i);
        b[0] = (uint8_t)(16 * steps_page + i);
        if ((uint8_t)a.arg & 0x80) {
            if (steps_down & bit && send(SLC_STEP, b))
                steps_down &= (uint16_t)~bit;
        } else if (!(steps_down & bit) && b[0] < clamp(v->trk[v->sel & 3].slen, 0, SLP_NSTEP)) {
            b[1] = 1;
            if (send(SLC_STEP, b))
                steps_down |= bit;
        }
        return 1;
    case ACT_PAGE:
        if (!steps_down)
            steps_page = (uint8_t)a.arg & 3;
        return 1;
    case ACT_DIAL_PREV:
    case ACT_DIAL_NEXT:
    case ACT_DIAL_CHANGE:
        use_vals(v, vl);
        if (a.k == ACT_DIAL_CHANGE)
            vals_step(vl, a.arg, track, send);
        else
            vals_walk(vl, a.k == ACT_DIAL_PREV ? -1 : 1);
        return 1;
    case ACT_LAYER:
        if (a.arg != LET_S)
            return 0;
        /* fall through - S+S closes the layer, as BREAK */
    case ACT_HOME:
        app_screen = steps_from;
        steps_down = 0;
        return 1;
    default:
        return 0;
    }
}

/* ---- its row of screen_tab (screens.h) ---- */

void steps_tab_draw(const sl_view_t *v, sl_diff_t diff, uint8_t full)
{
    steps_draw(v, &app_vals, diff, full, app_link.pat_ok);
}

uint8_t steps_tab_key(act_t a, uint8_t rep)
{
    (void)rep;
    return steps_key(a, &app_view, &app_vals, kbd_track, app_link.send);
}
