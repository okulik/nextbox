/* SPDX-License-Identifier: GPL-3.0-only */
/* drums: see drums.h; the cells are those of layout.h (LD_*, with LY_* for the header). The grid, the values and their
 * texts are ported from SLOOP ui_studio.c:366 drum_screen_draw (GRID, KIT and SOUND), on the cells of the mockup
 * m3-drums.html canvas B. No apostrophes in this file (z88dk pragma pre-pass).
 *
 * As in notes.c, nothing of what is on the screen is copied here but a few bytes (the c_* below): each part is drawn
 * from the state, and scr_tiles_diff or scr_col_diff writes the cells of it that differ from the screen. A grid
 * column is worked out from the pattern copy each time it is drawn (column below). */
#include <stdint.h>
#include <string.h>
#include "scr.h"
#include "layout.h"
#include "drums.h"
#include "cards.h"
#include "names.h"
#include "shared.h"
#include "screens.h"
#include "applink.h"
#include "kbd.h"
#include "../proto/sloop_cmd.h"
#include "../proto/sloop_pattern.h"
#define SL_IDS_NO_NAMES
#define SL_IDS_NO_LANES
#define SL_IDS_DRUMS                  /* sl_kit_style, sl_lane_short: in this bank only */
#include "sloop_ids.h"

/* The screen bank SB_DRUMS (screens.h), with model.c: code and rodata; the data and BSS stay resident */
#ifdef __SDCC
#pragma codeseg BANK_27
#pragma constseg BANK_27
#endif

#define NONE     ((uint8_t)0xFF)
#define CH_0     48
#define CH_DOT   46
#define CH_PLUS  43
#define CH_X     88

uint8_t drums_group, drums_page;
uint16_t drums_lit;
#ifndef __SDCC
drums_work_t drums_work;
#define WORK(f) (drums_work.f++)
#define OVER() (drums_work.over = 1)
#else
#define WORK(f)
#define OVER()
#endif

/* What is on the screen: the copy (pat_ok), the length, the pen lane, the cursor step, the playhead, the page, the
 * frame, its group, the values applied, the flashing and changed lanes, the header and the kit */
static uint8_t c_ok, c_len, c_lane, c_cur, c_pos, c_page, c_fsel, c_group, c_valid, c_play, c_click, c_solo, c_rec;
static uint16_t c_lit, c_chg, c_kit;
static int16_t c_bpm;
static int8_t c_hpos;
static const uint8_t *c_pat;      /* the steps of the copy */
static uint8_t lit_t;             /* frames the lanes of drums_lit still flash */
/* The key-help line, drawn only while the screen shows (c_shown: from its full draw to drums_leave) */
static uint8_t help_t, help_dirty, c_shown;
static const char *help_msg;
static const char *status_msg;

static const char *const LABEL[DV_N] = {
    "SOUND", "STEP", "HIT", "LEVEL", "KIT", "LEVEL", "REVERB", "PAN", "SOUND", "TUNE", "DECAY", "LEVEL",
    "RATCHET", "NUDGE", "FILL", "MOVE", "COPY", "DELETE",
};
static const char *const GROUP[3] = { "GRID", "KIT", "SOUND" };
static const char *const LEVEL[4] = { "GHOST", "SOFT", "NORM", "HARD" };     /* by rank (SLS_VAL 3) */
static const char *const FILLN[3] = { "NORMAL", "FILL", "NO FILL" };
/* The values (vals.h): vi is where SLS_VALS has each on SLV_DRUMS (sloop_state.h). KIT LEVEL and SOUND LEVEL are
 * both the drums level, as on the FM-1 (ui_studio.c:723 KNOB 4). */
static const val_t V_DRUMS[DV_N] = {
    { VK_EDIT, SLE_D_SOUND, 0, 0 },
    { VK_EDIT, SLE_D_STEP, 1, 0 },
    { VK_EDIT, SLE_D_HIT, 2, 0 },
    { VK_EDIT, SLE_D_LEVEL, 3, 0 },
    { VK_SOUND, 0, 6, 0 },
    { VK_GLOBAL, SL_G_DRLVL, 7, 0 },
    { VK_GLOBAL, SL_G_DRREV, 8, 0 },
    { VK_PARAM, SL_P_PAN, 9, 0 },
    { VK_EDIT, SLE_D_SOUND, 0, 0 },
    { VK_EDIT, SLE_D_TUNE, 4, 0 },
    { VK_EDIT, SLE_D_DECAY, 5, 0 },
    { VK_GLOBAL, SL_G_DRLVL, 7, 0 },
    { VK_EDIT, SLE_D_RAT, 10, 0 },
    { VK_EDIT, SLE_D_NUDGE, 11, 0 },
    { VK_EDIT, SLE_D_FILL, 12, 0 },
    { VK_LOCAL, SLE_D_MOVE, 0, 0 },
    { VK_LOCAL, SLE_D_COPY, 0, 0 },
    { VK_LOCAL, SLE_D_DELETE, 0, 0 },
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

/* v in decimal into b */
static char *num(char *b, int16_t v)
{
    char t[7];

    strcpy(b, sh_int(t, v));
    return b;
}

/* v with its sign (+2, 0, -1) into b */
static char *sgn(char *b, int16_t v)
{
    char t[7];

    b[0] = CH_PLUS;
    b[1] = 0;
    if (v <= 0)
        b[0] = 0;
    return cat(b, sh_int(t, v));
}

static int16_t clamp(int16_t v, int16_t lo, int16_t hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

/* A level 0..127 as SLOOP shows it, 0..100 (ui_studio.c:740) */
static int16_t pct(int16_t v)
{
    return (int16_t)(clamp(v, 0, 127) * 100 / 127);
}

/* One cell, written only if it changed */
static void vcell(uint8_t x, uint8_t y, uint8_t t, uint8_t pal)
{
    scr_tiles_diff(x, y, &t, 1, pal);
}

/* ---- tiles and styles ---- */

/* A grid cell at d (drums.h): rows 0 and 7 the ink (the cursor lines), rows 1..6 colour c, pixel 7 the background;
 * n notches (black) on rows 1 and 2 at pixels 1, 3 and 5 */
static void cell_art(uint8_t *d, uint8_t c, uint8_t n)
{
    uint8_t y, e, k;

    for (y = 0; y < 8; y++, d += 4) {
        e = (y == 0 || y == 7) ? ART_INK : c;
        d[0] = d[1] = d[2] = (uint8_t)(e << 4 | e);
        d[3] = (uint8_t)(e << 4 | ART_BG);
        if (y == 1 || y == 2)
            for (k = 0; k < n; k++)
                d[k] = (uint8_t)((d[k] & 0xF0) | ART_BLACK);
    }
}

/* Pixels x0..x1 (x0 even, x1 odd) of rows y0..y1 of the tile at d in colour c */
static void rect(uint8_t *d, uint8_t x0, uint8_t x1, uint8_t y0, uint8_t y1, uint8_t c)
{
    uint8_t x;

    for (; y0 <= y1; y0++)
        for (x = x0; x < x1; x += 2)
            d[(y0 << 2) + (x >> 1)] = (uint8_t)(c << 4 | c);
}

/* DT_VRULE at d (blank before): pixels 3 and 4 of each row G2. A function of its own: in line in art, zsdcc warned
 * of an array index out of bounds (warning 346) that is not there */
static void vrule(uint8_t *d)
{
    uint8_t y;

    for (y = 0; y < 8; y++, d += 4) {
        d[1] = ART_G2;
        d[2] = ART_G2 << 4;
    }
}

/* The tiles of the screen that never change (drums.h DT_*): the grid cells (the fill of each by its index: the
 * empty G1 and G2, then the hits by rank GHOST, SOFT, NORM, HARD with 0..3 notches), the markers, the rules, the
 * section letters */
static void art(void)
{
    uint8_t *d = scr_tiledef(DT_E1), i, c;

    cell_art(d, ART_G1, 0);
    cell_art(d + 32, ART_G2, 0);
    for (i = 0, d += 64; i < 16; i++, d += 32) {
        c = ART_DIM;                  /* by rank (i / 4): dim, mid, the track colour, white */
        if (i >= 4)
            c = ART_MID;
        if (i >= 8)
            c = ART_FULL;
        if (i >= 12)
            c = ART_WHITE;
        cell_art(d, c, i & 3);
    }
    d = scr_tiledef(DT_MARK(0, 0));       /* the markers, DT_RULEW and DT_VRULE: blank, then drawn */
    memset(d, 0, 6 * 32);
    for (i = 0; i < 4; i++, d += 32) {    /* DT_MARK(s, c): the bar, the square of a changed sound */
        rect(d, 0, 3, 1, 6, (i & 2) ? ART_FULL : ART_G2);
        if (i & 1)
            rect(d, 6, 7, 1, 3, ART_FULL);
    }
    rect(d, 0, 7, 3, 3, ART_WHITE);       /* DT_RULEW */
    vrule(scr_tiledef(DT_VRULE));
    for (i = 0; i < 3; i++)
        scr_glyph_art((uint8_t)(DT_SECT + i), (uint8_t)(CH_A + 1 + i), ART_BLACK, ART_DIM);
    scr_glyph_art(DT_SECT_A, CH_A, ART_BLACK, ART_DIM);
    for (i = 0; i < 4; i++)
        scr_glyph_art((uint8_t)(DT_LIT + i), (uint8_t)(CH_A + i), ART_BLACK, ART_FULL);
}

static void style(scr_style_t *s, uint16_t bg, uint16_t ink, const scr_style_t *r)
{
    s->bg = bg;
    s->ink = ink;
    s->full = r->full;
    s->mid = r->mid;
    s->dim = r->dim;
}

/* The text styles of the screen (drums.h DS_*): the grid styles on the orange ramp of the drum track */
static void styles(void)
{
#ifdef __SDCC
    scr_style_t t[16];
#else
    static scr_style_t t[16];     /* the host screen keeps the pointer */
#endif
    const scr_style_t *r = &scr_styles_m2[PAL_T(SLC_DRUMS)];

    memcpy(t, scr_styles_m2, sizeof t);
    style(&t[DS_CELL], C_BLACK, C_BLACK, r);
    style(&t[DS_CUR], C_BLACK, C_WHITE, r);
    style(&t[DS_CELLB], C_G3, C_BLACK, r);
    style(&t[DS_CURB], C_G3, C_WHITE, r);
    scr_styles(t);
}

/* ---- the header (TRACKS: tracks.c) ---- */

/* s in large characters of 2 x 2 cells at (x, y), drawn in the tiles from tile on (4 per character, defined here)
 * in text style pal, then blank to w cells (ported from tracks.c big) */
static void big(uint8_t x, uint8_t y, const char *s, uint8_t w, uint8_t tile, uint8_t pal)
{
    for (; *s && w >= 2; s++, x += 2, w -= 2, tile += 4) {
        scr_glyph_big(tile, (uint8_t)*s, ART_INK, ART_BG);
        scr_tile(x, y, tile, pal);
        scr_tile(x + 1, y, (uint8_t)(tile + 1), pal);
        scr_tile(x, y + 1, (uint8_t)(tile + 2), pal);
        scr_tile(x + 1, y + 1, (uint8_t)(tile + 3), pal);
    }
    scr_fill(x, y, w, 2, CH_SPACE, PAL_WHITE);
}

/* The transport, 24 x 16 pixels: a white triangle when playing, a G3 square when stopped (ported from tracks.c
 * trk_transport) */
static void transport(uint8_t playing)
{
    uint8_t x, y, w, r, c = playing ? (uint8_t)(ART_WHITE << 4 | ART_WHITE) : (uint8_t)(ART_G3 << 4 | ART_G3);
    uint8_t *row;

    memset(scr_tiledef(DT_PLAY), 0, 6 * 32);
    for (y = 1; y < 15; y++) {
        if (playing) {
            r = y - 1;
            w = (uint8_t)(2 + 3 * (r < 7 ? r : 13 - r)) & 0xFE;
        } else {
            w = (y >= 2 && y <= 13) ? 20 : 0;
        }
        row = scr_tiledef((uint8_t)(DT_PLAY + (y >> 3) * LY_TRANSPORT_W)) + (y & 7) * 4;
        for (x = 2; x < 2 + w; x += 2)
            row[(x >> 3) * 32 + ((x & 7) >> 1)] = c;
    }
    for (y = 0; y < LY_TRANSPORT_H; y++)
        for (x = 0; x < LY_TRANSPORT_W; x++)
            scr_tile(LY_TRANSPORT_X + x, LY_TRANSPORT_Y + y, (uint8_t)(DT_PLAY + y * LY_TRANSPORT_W + x), PAL_WHITE);
}

/* bar.beat of the drum track and the beat lights: pos -1 when stopped (ported from tracks.c trk_barbeat) */
static void barbeat(int8_t pos)
{
    char b[10];
    uint8_t r[7], k, beat = NONE;

    if (pos < 0) {
        put(LY_BARBEAT_X, LY_BARBEAT_Y, LY_BARBEAT_W, 0, "LOOP", PAL_G3);
    } else {
        beat = (uint8_t)((pos >> 2) & 3);
        num(b, (int16_t)(pos >> 4) + 1);
        k = (uint8_t)strlen(b);
        b[k] = CH_DOT;
        b[k + 1] = (char)(CH_1 + beat);
        b[k + 2] = 0;
        put(LY_BARBEAT_X, LY_BARBEAT_Y, LY_BARBEAT_W, 0, b, PAL_WHITE);
    }
    memset(r, 0, sizeof r);
    for (k = 0; k < 4; k++)
        r[2 * k] = k != beat ? TL_LIGHT_OFF : k ? TL_LIGHT_WHITE : TL_LIGHT_RED;
    scr_tiles_diff(LY_BEAT_X, LY_BEAT_Y, r, sizeof r, PAL_WHITE);
}

/* The section badges (as tracks.c trk_head_sect): the one playing lit, the others on their DIM boxes. Lit: the song
 * entry playing while the order runs, else the live section; none with no state or none live. All in the track
 * style, the lit one in tiles of ART_FULL: styles PAL_INV_T2 and PAL_INV_T3 are the grid cells here (styles). */
static void head_sect(const sl_view_t *v)
{
    uint8_t k, lit = NONE, t[2];

    if (v) {
        lit = (uint8_t)v->sec_live;           /* -1 (none) is no k */
        if ((v->song & SLS_G_SONGRUN) && v->song_pos < 16)
            lit = v->song_e[v->song_pos][0] & 3;
    }
    for (k = 0; k < 4; k++) {
        t[0] = (uint8_t)(TL_SOLID + ART_DIM);
        t[1] = k ? (uint8_t)(DT_SECT + k - 1) : DT_SECT_A;
        if (k == lit) {
            t[0] = (uint8_t)(TL_SOLID + ART_FULL);
            t[1] = (uint8_t)(DT_LIT + k);
        }
        scr_tiles_diff((uint8_t)(LY_SECT_X + LY_SECT_DX * k), LY_SECT_Y, t, 2, PAL_T(k));
    }
}

/* The header parts that need no state (ported from tracks.c trk_head_static), and the title band ones */
static void head_static(void)
{
    scr_text(LY_BPM_UNIT_X, LY_BPM_UNIT_Y, "BPM", PAL_G3);
    scr_text(LY_SONG_X, LY_SONG_Y, "SONG", PAL_G3);
    head_sect(0);
    scr_tfill(0, LY_RULE_Y, SCR_W, 1, TL_RULE, PAL_WHITE);
    scr_fill(0, LD_BAND_Y, LD_KTILE_W, 2, CH_SPACE, PAL_INV_T(SLC_DRUMS));
    scr_text(LD_WORDS_X, LD_BAND_Y, "GRID  KIT  SOUND", PAL_WHITE);
    scr_text(LD_TRACK_X, LD_BAND_Y, "TRACK", PAL_G3);
    scr_text(LD_TTILE_X, LD_BAND_Y, " 4 ", PAL_INV_T(SLC_DRUMS));
    scr_text(LD_TNAME_X, LD_BAND_Y, "DRUMS", PAL_WHITE);
}

/* The header fields of the state: the BPM, the transport, CLICK and SOLO */
static void head(const sl_view_t *v)
{
    uint8_t play = v->flags & SLS_F_PLAYING;
    char b[7];

    if (v->bpm != c_bpm) {
        c_bpm = v->bpm;
        big(LY_BPM_X, LY_BPM_Y, sh_int(b, clamp(v->bpm, 0, 999)), LY_BPM_W, DT_BPM, PAL_G4);
    }
    if (play != c_play) {
        c_play = play;
        transport(play);
    }
    if (v->click != c_click) {
        c_click = v->click;
        if (v->click)
            put(LY_CLICK_X, LY_CLICK_Y, 5, 0, "CLICK", PAL_G3);
        else
            put(LY_CLICK_X, LY_CLICK_Y, 5, 0, "", PAL_WHITE);
    }
    if (v->solo != c_solo) {
        c_solo = v->solo;
        if (v->solo)
            put(LY_SOLO_X, LY_SOLO_Y, 4, 0, "SOLO", PAL_WHITE);
        else
            put(LY_SOLO_X, LY_SOLO_Y, 4, 0, "", PAL_WHITE);
    }
}

/* The kit k: the title (its style, right-aligned, orange), the number on the kit tile, the name at 2 x */
static void kit(uint16_t k)
{
    const char *s = "";
    char b[7];

    if (k < SL_NKITS)
        s = sl_kit_style[k];
    put(LY_TITLE_X, LY_TITLE_Y, LD_TITLE_W, (uint8_t)(LD_TITLE_W - strlen(s)), s, PAL_T(SLC_DRUMS));
    num(b, (int16_t)(k + 1));
    put(0, LD_BAND_Y, LD_KTILE_W, (uint8_t)(2 - (strlen(b) >> 1)), b, PAL_INV_T(SLC_DRUMS));
    big(LD_KNAME_X, LD_BAND_Y, nm_sound(SLC_DRUMS, k), 2 * LD_KNAME_N, DT_KIT, PAL_WHITE);
}

/* PAGE k/n under the words and the page on the rule under the band: white over its 16 steps */
static void page(void)
{
    uint8_t r[LD_SRULE_X], n = (uint8_t)((c_len + 15) >> 4);
    char b[12], t[7];

    memset(r, TL_RULE, sizeof r);
    memset(r + LD_STEP_X + 16 * drums_page, DT_RULEW, 16);
    scr_tiles_diff(0, LD_BRULE_Y, r, sizeof r, PAL_WHITE);
    strcpy(b, "PAGE ");
    cat(b, sh_int(t, drums_page + 1));
    if (n) {
        cat(b, "/");
        cat(b, sh_int(t, n));
    }
    put(LD_WORDS_X, LD_BAND_Y + 1, 12, 0, b, PAL_G3);
}

/* ---- the grid ---- */

/* Step j (a column of 16 cells) from the copy: the hits by level and ratchet, the empty cells G1 (G2 in the pen
 * lane and under the playhead), the cursor lines on the pen lane at the cursor step, the group line after steps 15,
 * 31 and 47; black past the length (ported from drum_screen_draw, GRID). The empty column first, then the pen lane
 * and the cursor, then the hits four lanes (a level byte and a ratchet byte) at a time: a quiet group costs a test */
static void column(uint8_t j)
{
    uint8_t c[2 * 16], *d = c, l, on, lv, rt, k, e = DT_E1, st = DS_CELL;
    const uint8_t *s = c_pat + ((uint16_t)j << 3) + ((uint16_t)j << 1);
    uint16_t bits;

    WORK(cols);
    if (j >= c_len) {
        e = 0;
        st = PAL_WHITE;
    } else {
        if (j == c_pos)
            e = DT_E2;
        if ((j & 15) == 15 && j != 63)
            st = DS_CELLB;
    }
    d[0] = e;                             /* the pair, doubled to 16 (a loop took twice as long) */
    d[1] = st;
    memcpy(d + 2, d, 2);
    memcpy(d + 4, d, 4);
    memcpy(d + 8, d, 8);
    memcpy(d + 16, d, 16);
    if (j < c_len) {
        if (c_lane < 16) {
            d = c + (c_lane << 1);
            d[0] = DT_E2;
            if (j == c_cur)
                d[1] = (uint8_t)(st + 1);     /* DS_CUR, DS_CURB */
        }
        bits = c_ok ? (uint16_t)(s[SLP_D_ON] | (uint16_t)s[SLP_D_ON + 1] << 8) : 0;
        for (d = c, s += SLP_D_LVL; bits; bits >>= 4, d += 8, s++) {
            on = (uint8_t)bits & 15;
            if (!on)
                continue;
            lv = s[0];
            rt = s[SLP_D_RAT - SLP_D_LVL];
            for (l = 0; l < 8; l += 2, on >>= 1, lv >>= 2, rt >>= 2) {
                if (!(on & 1))
                    continue;
                k = lv & 3;               /* the level (SLP_LV_*: NORM, GHOST, SOFT, HARD) to its rank + 1 */
                if (k == SLP_LV_NORM)     /* (no table: one indexed in line made zsdcc take the high byte of */
                    k = 3;                /* its banked address, as in notes.c) */
                else if (k == SLP_LV_HARD)
                    k = 4;
                d[l] = (uint8_t)(DT_HIT(0, 0) - 4 + 4 * k + (rt & 3));
            }
        }
    }
    scr_col_diff((uint8_t)(LD_STEP_X + j), LD_LANE_Y, c, 16);
}

/* The marker and name of lane l: orange marker and white name for the pen lane, the square of a changed sound, the
 * name black on orange while its pad flashes */
static void lane_row(uint8_t l)
{
    uint8_t y = (uint8_t)(LD_LANE_Y + l), pal = PAL_G3;

    vcell(LD_MARK_X, y, DT_MARK(l == c_lane, (c_chg >> l) & 1), PAL_T(SLC_DRUMS));
    if ((drums_lit >> l) & 1)
        pal = PAL_INV_T(SLC_DRUMS);
    else if (l == c_lane)
        pal = PAL_WHITE;
    put(LD_NAME_X, y, LD_NAME_W, 0, sl_lane_short[l], pal);
}

/* ---- frames and values ---- */

/* Row y from x0, w cells: the tiles a, then b, then c at the end, in PAL_WHITE */
static void hline(uint8_t x0, uint8_t y, uint8_t w, uint8_t a, uint8_t b, uint8_t c)
{
    uint8_t r[SCR_W];

    memset(r, b, w);
    r[0] = a;
    r[w - 1] = c;
    scr_tiles_diff(x0, y, r, w, PAL_WHITE);
}

/* The white frame round w x h cells from (x0, y0), or blank */
static void frame(uint8_t x0, uint8_t y0, uint8_t w, uint8_t h, uint8_t on)
{
    uint8_t y, y1 = (uint8_t)(y0 + h - 1);

    if (on) {
        hline(x0, y0, w, TL_FRAME_TL, TL_FRAME_T, TL_FRAME_TR);
        hline(x0, y1, w, TL_FRAME_BL, TL_FRAME_B, TL_FRAME_BR);
    } else {
        hline(x0, y0, w, 0, 0, 0);
        hline(x0, y1, w, 0, 0, 0);
    }
    for (y = y0 + 1; y < y1; y++) {
        vcell(x0, y, on ? TL_FRAME_L : 0, PAL_WHITE);
        vcell((uint8_t)(x0 + w - 1), y, on ? TL_FRAME_R : 0, PAL_WHITE);
    }
}

/* The first column of the frame of dial value k (layout.h LD_DVAL_X; a function: a table of them made zsdcc take
 * the high byte of its banked address, as in notes.c) */
static uint8_t vx(uint8_t k)
{
    return (uint8_t)LD_DVAL_X(k);
}

/* The frame of value k (the dials 0..11 share the columns between two of a group; the sheet 12..17 the rows) */
static void vframe(uint8_t k, uint8_t on)
{
    if (k < DV_SHEET)
        frame(vx(k), LD_DFRAME_Y0, LD_DVAL_W(k), LD_DFRAME_Y1 - LD_DFRAME_Y0 + 1, on);
    else
        frame(LD_SHEET_X, LD_SFRAME_Y(k - DV_SHEET), LD_SHEET_W, 4, on);
}

/* s for value k, on the row of its label (r 0) or its value (r 1): centred in its dial frame, from the left in the
 * sheet */
static void vput(uint8_t k, uint8_t r, const char *s, uint8_t pal)
{
    uint8_t n = (uint8_t)strlen(s), w;

    if (k < DV_SHEET) {
        w = (uint8_t)(LD_DVAL_W(k) - 2);
        put((uint8_t)(vx(k) + 1), (uint8_t)(LD_DLABEL_Y + r), w, n < w ? (uint8_t)((w - n) >> 1) : 0, s, pal);
    } else {
        put(LD_SHEET_X + 1, (uint8_t)(LD_SFRAME_Y(k - DV_SHEET) + 1 + r), LD_SHEET_W - 2, 0, s, pal);
    }
}

/* Value k as text, into b or a name, as SLOOP shows it (ui_studio.c:470-505 and 439-445). Each case returns at once:
 * a string chosen by ?: into a local made zsdcc store the high byte of its banked address (notes.c) */
static const char *vtext(const sl_view_t *v, uint8_t k, char *b)
{
    const int16_t *x = v->vals;

    if (!c_valid)
        return "";
    switch (k) {
    case 0:
    case 8:
        return sl_lane_short[x[0] & 15];
    case 1:
        return num(b, x[1] + 1);
    case 2:
        if (x[2])
            return "ON";
        return "--";
    case 3:
        if (x[2])
            return LEVEL[x[3] & 3];
        return "--";
    case DV_KIT:
        return num(b, x[6] + 1);
    case 5:
    case 11:
        return num(b, pct(x[7]));
    case 6:
        return num(b, pct(x[8]));
    case 7:
        return num(b, x[9]);
    case 9:
        return sgn(b, x[4]);
    case 10:
        return sgn(b, x[5]);
    case DV_SHEET:                        /* RATCHET: X1 .. X4 */
        if (!x[2])
            return "--";
        b[0] = CH_X;
        b[1] = (char)(CH_1 + (x[10] & 3));
        b[2] = 0;
        return b;
    case DV_SHEET + 1:
        return sgn(b, x[11]);
    case DV_SHEET + 2:
        return FILLN[clamp(x[12], 0, 2)];
    case DV_MOVE:
        return "< >";
    default:                              /* COPY, DELETE */
        return "--";
    }
}

static void values(const sl_view_t *v)
{
    uint8_t k;
    char b[8];

    for (k = 0; k < DV_N; k++)
        vput(k, 1, vtext(v, k, b), k == c_fsel ? PAL_WHITE : PAL_G4);
}

/* The group titles, the group of the frame white */
static void groups(void)
{
    uint8_t g;

    for (g = 0; g < 3; g++)
        put((uint8_t)(LD_GRP_X(g) + 1), LD_GTITLE_Y, 5, 0, GROUP[g], g == drums_group ? PAL_WHITE : PAL_G3);
}

/* ---- the key-help line ---- */

static void help(void)
{
    char b[SCR_W + 1];
    const char *s = b;
    uint8_t pal = PAL_MSG;

    help_dirty = 0;
    if (!c_shown)                     /* not drawn yet, or gone: nothing over another screen */
        return;
    if (help_t) {
        s = help_msg;
    } else if (status_msg) {
        s = status_msg;
    } else {
        pal = PAL_HELP;
        if (drums_group == SLV_D_GRID) {
            strcpy(b, "KEYS: STEPS OF ");
            if (c_lane < 16)
                cat(b, sl_lane_short[c_lane]);
            else
                cat(b, "THE SOUND");
            cat(b, "  5-8 PAGE");
        } else if (drums_group == SLV_D_KIT) {
            strcpy(b, "KEYS: PLAY THE PADS  , . KIT");
        } else {
            strcpy(b, "KEYS: PLAY AND PICK THE SOUND");
        }
        cat(b, "  ARROWS VALUES  C+S NEXT GROUP  BREAK TRACKS");
    }
    put(0, LD_HELP_Y, SCR_W, 1, s, pal);
}

void drums_help(const char *msg)
{
    help_msg = msg;
    help_t = msg ? DRUMS_HELP_FRAMES : 0;
    help();
}

void drums_status(const char *msg)
{
    status_msg = msg;
    help();
}

/* ---- the screen ---- */

/* The table of the screen (the rule of vals.h), passed down as notes.c does; the frame on the first value of the
 * group (a switch back from REC or STEPS keeps the group) */
static void use(vals_t *vl, const val_t *t, uint8_t n)
{
    if (vl->tab != t || vl->n != n) {
        vals_set(vl, t, n);
        vl->sel = (uint8_t)(drums_group << 2);
    }
}

/* The switch to the screen (as notes.c draw_full, O1): the clear, the styles, then what never changes */
static void draw_full(void)
{
    uint8_t k;

    WORK(fulls);
    scr_fill(0, 0, SCR_W, SCR_H, CH_SPACE, PAL_WHITE);
    styles();
    c_shown = 1;
    art();
    head_static();
    scr_tfill(LD_SRULE_X, LD_BAND_Y, 1, LD_LANE_Y + 16 - LD_BAND_Y, DT_VRULE, PAL_WHITE);
    scr_tfill(0, LD_DRULE_Y, SCR_W, 1, TL_RULE, PAL_WHITE);
    for (k = 0; k < 2; k++)
        scr_tfill(LD_GRULE_X(k), LD_GTITLE_Y, 1, LD_DFRAME_Y1 - LD_GTITLE_Y + 1, DT_VRULE, PAL_WHITE);
    for (k = 0; k < DV_N; k++)
        vput(k, 0, LABEL[k], k < DV_SHEET ? PAL_T(k & 3) : PAL_G3);
    c_fsel = c_group = c_page = c_ok = c_valid = NONE;
    c_lane = c_cur = c_pos = NONE;
    c_play = c_click = c_solo = c_rec = NONE;
    c_len = 0;
    c_lit = c_chg = 0;
    c_kit = 0xFFFF;
    c_bpm = -1;
    c_hpos = -2;
    help_dirty = 1;
}

void drums_leave(void)
{
    scr_fill(0, 0, SCR_W, SCR_H, CH_SPACE, PAL_WHITE);
    scr_styles(scr_styles_m2);
    c_shown = 0;
}

/* What the state draws (drums_draw, after the frame, the group and the page) */
static void draw_state(const sl_view_t *v, sl_diff_t diff, uint8_t full, uint8_t ok)
{
    const sl_track_t *t = &v->trk[SLC_DRUMS];
    uint8_t len, valid, lane = NONE, cur = NONE, pos = NONE, i, all = 0, r;
    uint16_t chg = 0, m;

    len = (uint8_t)clamp(t->slen, 1, SLP_NSTEP);
    valid = v->view == SLV_DRUMS;
    ok = (ok >> SLC_DRUMS) & 1;
    if (valid) {
        lane = (uint8_t)(v->vals[0] & 15);
        cur = (uint8_t)clamp(v->vals[1], 0, len - 1);
    }
    if ((v->flags & SLS_F_PLAYING) && t->pos >= 0 && t->pos < (int8_t)len)
        pos = (uint8_t)t->pos;
    c_pat = PAT(SLC_DRUMS) + SLP_STEPS;
    if (ok)
        for (i = 0, m = 1; i < 16; i++, m <<= 1)
            if (PAT(SLC_DRUMS)[SLP_TUNE + i] | PAT(SLC_DRUMS)[SLP_DECAY + i])
                chg |= m;
    if (valid != c_valid) {
        c_valid = valid;
        diff |= SLD_VALS;
    }
    /* the grid: all of it (each cell written only if it changed) for a new copy, length or pen lane; else the
     * columns the cursor or the playhead left or reached */
    if (full || ok != c_ok || len != c_len || lane != c_lane || (diff & SLD_PAT(SLC_DRUMS))) {
        if (lane != c_lane)
            help_dirty = 1;
        r = len != c_len;
        c_ok = ok;
        c_len = len;
        c_lane = lane;
        c_cur = cur;
        c_pos = pos;
        for (i = 0; i < SLP_NSTEP; i++)
            column(i);
        all = 1;
        if (r) {
            if (drums_page > ((len - 1) >> 4))
                drums_page = (uint8_t)((len - 1) >> 4);   /* a shorter pattern: its last page */
            c_page = drums_page;
            page();
        }
    } else {
        if (cur != c_cur) {
            i = c_cur;
            c_cur = cur;
            if (i != NONE)
                column(i);
            if (cur != NONE)
                column(cur);
        }
        if (pos != c_pos) {
            i = c_pos;
            c_pos = pos;
            if (i != NONE)
                column(i);
            if (pos != NONE)
                column(pos);
        }
    }
    /* the lane names: all of them after a pass, else those whose flash or marker changed */
    m = all ? 0xFFFF : (uint16_t)((chg ^ c_chg) | (drums_lit ^ c_lit));
    c_chg = chg;
    c_lit = drums_lit;
    for (i = 0; m; i++, m >>= 1)
        if (m & 1)
            lane_row(i);
    /* the header, the kit, REC */
    if (diff & SLD_HEAD)
        head(v);
    if (diff & SLD_SONG)
        head_sect(v);
    if (t->pos != c_hpos) {
        c_hpos = t->pos;
        barbeat(t->pos);
    }
    if (t->sound != c_kit) {
        c_kit = t->sound;
        kit(t->sound);
    }
    r = (v->rec & SLS_R_REC) != 0;
    if (r != c_rec) {
        c_rec = r;
        if (r)
            put(LD_REC_X, LD_REC_Y, 3, 0, "REC", PAL_RED);
        else
            put(LD_REC_X, LD_REC_Y, 3, 0, "", PAL_WHITE);
    }
    if (diff & SLD_VALS)
        values(v);
}

void drums_draw(const sl_view_t *v, vals_t *vl, sl_diff_t diff, uint8_t full, uint8_t ok)
{
    use(vl, V_DRUMS, DV_N);
    if (full) {
        draw_full();
        diff = SLD_ALL;
    }
    if (help_t && !--help_t)
        help_dirty = 1;
    if (vl->sel != c_fsel) {              /* the frame */
        if (c_fsel != NONE)
            vframe(c_fsel, 0);
        vframe(vl->sel, 1);
        c_fsel = vl->sel;
        diff |= SLD_VALS;
    }
    if (drums_group != c_group) {
        c_group = drums_group;
        groups();
        help_dirty = 1;
    }
    if (drums_page != c_page) {
        c_page = drums_page;
        page();
    }
    if (v)
        draw_state(v, diff, full, ok);
    if (help_dirty)
        help();
    if (lit_t && !--lit_t)                /* after the names: they flash DRUMS_FLASH_FRAMES frames */
        drums_lit = 0;
}

/* ---- the keys ---- */

void drums_open(void)
{
    app_screen = SCREEN_DRUMS;
    drums_group = SLV_D_GRID;
    drums_lit = 0;
    lit_t = 0;
    help_t = 0;
}

uint8_t drums_follow(uint8_t track)
{
    if (app_screen == SCREEN_NOTES && track == SLC_DRUMS) {
        drums_open();
        return 1;
    }
    if (app_screen == SCREEN_DRUMS && track != SLC_DRUMS) {
        app_screen = SCREEN_TRACKS;
        return 1;
    }
    return 0;
}

/* The group of the frame (the sheet is GRID: it is the sheet of a grid hit); another one goes to the Pi */
static void regroup(const vals_t *vl)
{
    uint8_t g = vl->sel < DV_SHEET ? (uint8_t)(vl->sel >> 2) : SLV_D_GRID;

    if (g != drums_group) {
        drums_group = g;
        al_view(&app_link, SLV_DRUMS, g);
    }
}

uint8_t drums_key(act_t a, const sl_view_t *v, vals_t *vl, uint8_t track, drums_send_t send)
{
    uint8_t b[5] = { 0, SLC_MODE_ADD, 0, 0, 0 }, k, i = (uint8_t)a.arg;

    use(vl, V_DRUMS, DV_N);
    k = vl->sel;
    switch (a.k) {
    case ACT_TILE:
    case ACT_DOUBLE:
        if (i & 0x80)                     /* an up: nothing (the GRID keys toggle on the down) */
            return 1;
        i &= 15;
        if (drums_group == SLV_D_GRID) {
            b[0] = (uint8_t)(16 * drums_page + i);
            b[1] = 0;
            if (a.k == ACT_TILE && b[0] < clamp(v->trk[SLC_DRUMS].slen, 0, SLP_NSTEP))
                send(SLC_GRID, b);
            return 1;
        }
        drums_lit |= (uint16_t)(1U << i); /* the pad plays (the ISR): its name flashes */
        lit_t = DRUMS_FLASH_FRAMES;
        if (drums_group == SLV_D_SOUND) { /* and picks the sound */
            vals_flush(vl, track, send);
            b[0] = SLE_D_SOUND;
            b[1] = SLC_MODE_SET;
            b[2] = i;
            send(SLC_EDIT, b);
        }
        return 1;
    case ACT_PAGE:                        /* a page of the pattern (past its length: nothing) */
        i &= 3;
        if (drums_group == SLV_D_GRID && 16 * i < clamp(v->trk[SLC_DRUMS].slen, 1, SLP_NSTEP))
            drums_page = i;
        return 1;
    case ACT_DIAL_PREV:
    case ACT_DIAL_NEXT:
        vals_walk(vl, a.k == ACT_DIAL_PREV ? -1 : 1);
        regroup(vl);
        return 1;
    case ACT_DIAL_CHANGE:
        if (k == DV_MOVE) {               /* one step each key, by the sign (SLE_D_MOVE takes -1 or 1 only) */
            vals_flush(vl, track, send);
            b[0] = SLE_D_MOVE;
            b[2] = b[3] = a.arg < 0 ? 0xFF : 0;
            b[2] |= 1;
            send(SLC_EDIT, b);
        } else if (k == DV_COPY || k == DV_DELETE) {
            if (a.arg > 0) {              /* SLOOP drum_sheet_do: at once */
                vals_flush(vl, track, send);
                b[0] = k == DV_COPY ? SLE_D_COPY : SLE_D_DELETE;
                send(SLC_EDIT, b);
            }
        } else {
            vals_step(vl, a.arg, track, send);
        }
        return 1;
    case ACT_PAGES:                       /* C+S, C+E: the next group, as SLOOP GRID, KIT, SOUND */
        if (a.arg != LET_S && a.arg != LET_E)
            return 0;
        k = (uint8_t)(drums_group + 1);
        if (k > SLV_D_SOUND)
            k = SLV_D_GRID;
        vl->sel = (uint8_t)(k << 2);
        regroup(vl);
        return 1;
    case ACT_HOME:
        app_screen = SCREEN_TRACKS;
        return 1;
    default:
        return 0;
    }
}

/* ---- its row of screen_tab (screens.h) ---- */

void drums_tab_draw(const sl_view_t *v, sl_diff_t diff, uint8_t full)
{
    drums_draw(v, &app_vals, diff, full, app_link.pat_ok);
}

uint8_t drums_tab_key(act_t a, uint8_t rep)
{
    uint8_t k;

    use(&app_vals, V_DRUMS, DV_N);
    k = app_vals.sel;
    if (rep && a.k == ACT_DIAL_CHANGE && (k == DV_KIT || k == DV_COPY || k == DV_DELETE))
        return 1;                         /* no repeat: a kit load is heavy; a held key copies or deletes once */
    return drums_key(a, &app_view, &app_vals, kbd_track, app_link.send);
}
