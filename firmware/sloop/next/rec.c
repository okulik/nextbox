/* SPDX-License-Identifier: GPL-3.0-only */
/* rec: see rec.h; the cells are those of layout.h (LR_*, and LY_* for the header and the dials). The layout, the
 * texts and which dials apply are ported from SLOOP ui_studio.c:806 rec_screen_draw, the digit from
 * ui_studio.c:751 te_digit, on the cells of the mockup m3-rec.html. No apostrophes in this file (z88dk pragma
 * pre-pass).
 *
 * What is on the screen is remembered here (the c_* copies), as in tracks.c, so a frame draws again only what
 * changed. Each large character cell, disc cell and frame cell is a tile of the pool (rec.h): drawing the same
 * text again finds the same tiles, so only new pixels take new tiles. The donut and the free take disc are made
 * first on a full draw, so their tiles are the run d0..d1, which blink recolours in place: ART_RED and ART_DIM (in
 * PAL_T4 the dim orange, SLOOP TE_DIM[3]) differ in all four bits, so a blink is an exclusive or. */
#include <stdint.h>
#include <string.h>
#include "scr.h"
#include "layout.h"
#include "rec.h"
#include "tracks.h"
#include "cards.h"
#include "names.h"
#include "shared.h"
#include "../proto/sloop_cmd.h"

/* The screen bank (screens.h SB_TRACKS), with tracks.c: code and rodata; the data and BSS stay resident */
#ifdef __SDCC
#pragma codeseg BANK_24
#pragma constseg BANK_24
#endif

#define NONE      0xFF
#define SEG_CELL  ((uint8_t)(TL_SOLID + ART_WHITE))
#define INK2      ((uint8_t)(ART_INK << 4 | ART_INK))
#define BLINK     12              /* frames: SLOOP blinks every 250 ms */
#define M_ALL     0x0F            /* the dials that apply, bit k dial k: an empty project with MODE TEMPO, */
#define M_FREE    0x09            /* with MODE FREE (MODE, QUANT), */
#define M_NOTES   0x0E            /* a project with notes (LENGTH, START, QUANT) */
#define SLD_ROWS  (SLD_TRK(0) | SLD_TRK(1) | SLD_TRK(2) | SLD_TRK(3) | \
                   SLD_STEPS(0) | SLD_STEPS(1) | SLD_STEPS(2) | SLD_STEPS(3))

uint8_t rec_from;
uint8_t rec_pool_out;

static const char *const TITLE[3] = { "REC READY", "COUNT-IN", "FREE TAKE" };
/* SLOOP three lines (rec_screen_draw L1..L3) for FREE, NOTE and COUNT, with the keys of the Next (spec row 56) */
static const char *const LINES[9] = {
    "PLAY FREELY", "THEN ENTER ON THE 1", "THE TEMPO FOLLOWS YOU",
    "PLAY A NOTE", "IT STARTS THE LOOP", "SPACE: GO  ENTER: CANCEL",
    "PRESS SPACE", "4 CLICKS, THEN REC", "ENTER: CANCEL",
};
static const uint8_t LINE_PAL[3] = { PAL_WHITE, PAL_G4, PAL_G3 };
static const char *const HELP[3] = {
    "ARROWS DIALS  S+1..4 ARM TRACK  KEYS: PLAY TO START  SPACE GO  ENTER CANCEL",
    "NOTES SOUND BUT ARE NOT RECORDED UNTIL THE COUNT ENDS   ENTER CANCEL",
    "NO TEMPO, NO GRID   ENTER ON THE 1 CLOSES THE LOOP   SPACE DROPS THE TAKE",
};
static const char *const LABEL[4] = { "MODE", "LENGTH", "START", "QUANT" };
/* The segments of each digit, gfedcba (te_digit) */
static const uint8_t SEG[10] = { 0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F };
/* The REC dials as values (vals.h, SLOOP rec_knobs): vi is the dial, as SLS_VAL on SLV_REC */
static const val_t V_ALL[4] = {
    { VK_EDIT, SLE_REC_MODE, 0, 0 },
    { VK_EDIT, SLE_REC_LEN, 1, 0 },
    { VK_EDIT, SLE_REC_START, 2, 0 },
    { VK_EDIT, SLE_REC_QUANT, 3, 0 },
};
static const val_t V_FREE[2] = {
    { VK_EDIT, SLE_REC_MODE, 0, 0 },
    { VK_EDIT, SLE_REC_QUANT, 3, 0 },
};
/* The red frame round the armed track: two rectangles of pixels each (x0, y0, x1, y1), the top edge, the bottom
 * edge, a side, and the corners top left, top right, bottom left, bottom right */
#define FR_TOP 0
#define FR_BOT 1
#define FR_SIDE 2
#define FR_TL 3
#define FR_TR 4
#define FR_BL 5
#define FR_BR 6
static const uint8_t FRAME[7][8] = {
    { 0, 6, 7, 6, 0, 6, 7, 6 },
    { 0, 1, 7, 1, 0, 1, 7, 1 },
    { 3, 0, 4, 7, 3, 0, 4, 7 },
    { 3, 6, 7, 6, 3, 6, 4, 7 },
    { 0, 6, 4, 6, 3, 6, 4, 7 },
    { 3, 1, 7, 1, 3, 0, 4, 1 },
    { 0, 1, 4, 1, 3, 0, 4, 1 },
};

/* What is on the screen */
static uint8_t pool_n;            /* the next tile of the pool, 0 when it has run out */
static uint8_t sums[256 - TRK_POOL0];   /* a checksum of each pool tile: a full draw looks up some 300 cells */
static uint8_t d0, d1;            /* the blinking tiles */
static uint8_t blink_t, c_over;
static uint8_t c_mode = NONE, c_look, c_trk, c_beat, c_secs, c_bars, c_btrk, c_play, c_click, c_solo, c_dpos;
static int8_t c_hpos;
static int16_t c_bpm, c_ftbpm;

/* ---- the pool ---- */

/* The definition the next pool tile would get, or 0 when the pool has run out */
static uint8_t *slot(void)
{
    if (pool_n)
        return scr_tiledef(pool_n);
    rec_pool_out = 1;
    return 0;
}

/* The tile for what slot() was given: a pool tile with the same pixels, else that one; 0 (a space) when it has
 * no pixels or the pool has run out. Only the tiles with the same checksum are compared. */
static uint8_t keep(void)
{
    uint8_t *d, t, i, sum = 0, any = 0;

    if (!pool_n)
        return 0;
    d = scr_tiledef(pool_n);
    for (i = 0; i < 32; i++) {
        any |= d[i];
        sum = (uint8_t)((uint8_t)(sum << 1 | sum >> 7) ^ d[i]);
    }
    if (!any)
        return 0;
    for (t = TRK_POOL0; t != pool_n; t++)
        if (sums[t - TRK_POOL0] == sum && !memcmp(scr_tiledef(t), d, 32))
            return t;
    sums[pool_n - TRK_POOL0] = sum;
    return pool_n++;              /* past 255 it is 0: run out */
}

static void put(uint8_t x, uint8_t y, uint8_t pal)
{
    uint8_t t = keep();

    if (t)
        scr_tile(x, y, t, pal);
    else
        scr_put(x, y, CH_SPACE, PAL_WHITE);
}

/* Pixels r[0]..r[2] across, r[1]..r[3] down of d in colour c */
static void rect(uint8_t *d, const uint8_t *r, uint8_t c)
{
    uint8_t x, y;

    for (y = r[1]; y <= r[3]; y++)
        for (x = r[0]; x <= r[2]; x++)
            d[y * 4 + (x >> 1)] |= (x & 1) ? c : (uint8_t)(c << 4);
}

/* A tile of up to two rectangles (FRAME), colour c */
static uint8_t rect_tile(const uint8_t *r, uint8_t c)
{
    uint8_t *d = slot();

    if (d) {
        memset(d, 0, 32);
        rect(d, r, c);
        rect(d, r + 4, c);
    }
    return keep();
}

/* s from (x, y) at 2 x (sh 1: 2 x 2 cells a character) or 4 x (sh 2: 4 x 4 cells), in text style pal: each
 * glyph pixel 2 or 4 pixels across and down */
static void big(uint8_t x, uint8_t y, const char *s, uint8_t sh, uint8_t pal)
{
    const uint8_t *g;
    uint8_t *d, n = (uint8_t)(1 << sh), w = (uint8_t)(8 >> sh), cx, cy, px, py, b;

    for (; *s; s++, x += n) {
        g = scr_font8((uint8_t)*s);
        for (cy = 0; cy < n; cy++)
            for (cx = 0; cx < n; cx++) {
                d = slot();
                if (d)
                    for (py = 0; py < 8; py++) {
                        b = (uint8_t)(g[cy * w + (py >> sh)] << (cx * w));
                        for (px = 0; px < 8; px += 2)
                            *d++ = ((uint8_t)(b << (px >> sh)) & 0x80) ? INK2 : 0;
                    }
                put(x + cx, y + cy, pal);
            }
    }
}

/* A ring round (cx, cy) pixels, radii ri..ro (ri 0: a disc), colour index c, its cells in text style pal */
static void ring(int16_t cx, int16_t cy, uint8_t ro, uint8_t ri, uint8_t c, uint8_t pal)
{
    uint8_t x, y, *d;
    uint8_t x0 = (uint8_t)((cx - ro) >> 3), x1 = (uint8_t)((cx + ro) >> 3);
    uint8_t y0 = (uint8_t)((cy - (ro >> 1) - 1) >> 3), y1 = (uint8_t)((cy + (ro >> 1) + 1) >> 3);

    for (y = y0; y <= y1; y++)
        for (x = x0; x <= x1; x++) {
            d = slot();
            if (d)
                trk_ring_cell(d, x, y, cx, cy, ro, ri, c);
            put(x, y, pal);
        }
}

/* The tiles that blink, red and dim in turn */
static void blink(void)
{
    uint8_t t, n, b, *d;

    if (++blink_t < BLINK)
        return;
    blink_t = 0;
    for (t = d0; t != d1; t++)
        for (d = scr_tiledef(t), n = 32; n; n--, d++) {
            b = *d;
            if (b & 0xF0)
                b ^= 0xF0;
            if (b & 0x0F)
                b ^= 0x0F;
            *d = b;
        }
}

/* ---- cells ---- */

static void cells(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint8_t tile, uint8_t pal)
{
    uint8_t i;

    for (; h; h--, y++)
        for (i = 0; i < w; i++)
            scr_tile(x + i, y, tile, pal);
}

/* The digit dig (0..9; NONE blank) in seven segments of white cells, w x LR_DIG_H from (x, LR_DIG_Y), the sides
 * two cells wide (as tall on the screen as a row) */
static void digit(uint8_t x, uint8_t w, uint8_t dig)
{
    uint8_t m = dig < 10 ? SEG[dig] : 0, y = LR_DIG_Y, h = LR_DIG_H / 2;

    scr_fill(x, y, w, LR_DIG_H, CH_SPACE, PAL_WHITE);
    if (m & 0x01)
        cells(x, y, w, 1, SEG_CELL, PAL_WHITE);                  /* a */
    if (m & 0x02)
        cells(x + w - 2, y, 2, h + 1, SEG_CELL, PAL_WHITE);      /* b */
    if (m & 0x04)
        cells(x + w - 2, y + h, 2, h + 1, SEG_CELL, PAL_WHITE);  /* c */
    if (m & 0x08)
        cells(x, y + 2 * h, w, 1, SEG_CELL, PAL_WHITE);          /* d */
    if (m & 0x10)
        cells(x, y + h, 2, h + 1, SEG_CELL, PAL_WHITE);          /* e */
    if (m & 0x20)
        cells(x, y, 2, h + 1, SEG_CELL, PAL_WHITE);              /* f */
    if (m & 0x40)
        cells(x, y + h, w, 1, SEG_CELL, PAL_WHITE);              /* g */
}

/* A rule down column x, LR_DIG_H rows from LR_DIG_Y, in ART_G2 */
static void vrule(uint8_t x)
{
    uint8_t t = rect_tile(FRAME[FR_SIDE], ART_G2);

    cells(x, LR_DIG_Y, 1, LR_DIG_H, t, PAL_WHITE);
}

/* ---- the state ---- */

uint8_t rec_mode(uint8_t rec)
{
    if (rec & SLS_R_FREE)
        return REC_FREE;
    if (rec & SLS_R_COUNT)
        return REC_COUNT;
    if (rec & SLS_R_ARMED)
        return REC_READY;
    return REC_NONE;
}

uint8_t rec_follow(uint8_t rec)
{
    if (rec_mode(rec) != REC_NONE) {
        if (app_screen == SCREEN_REC)
            return 0;
        rec_from = app_screen;
        app_screen = SCREEN_REC;
        return 1;
    }
    if (app_screen != SCREEN_REC)
        return 0;
    app_screen = rec_from;
    return 1;
}

/* The dials that apply (SLOOP: LAB_E, LAB_F, LAB_N), bit k dial k */
static uint8_t applies(const sl_view_t *v)
{
    if (!(v->rec & SLS_R_EMPTY))
        return M_NOTES;
    return v->rec_mode ? M_ALL : M_FREE;
}

/* The values of vl are those dials (the frame on the first when they change) */
static void use_vals(const sl_view_t *v, vals_t *vl)
{
    uint8_t m = applies(v), n = 4;
    const val_t *t = V_ALL;

    if (m == M_NOTES) {
        t = V_ALL + 1;
        n = 3;
    } else if (m == M_FREE) {
        t = V_FREE;
        n = 2;
    }
    if (vl->tab != t || vl->n != n)
        vals_set(vl, t, n);
}

/* ---- the header ---- */

static void head(const sl_view_t *v, uint8_t m)
{
    uint8_t play = v->flags & SLS_F_PLAYING, k;
    int8_t h;
    char b[7];

    if (v->bpm != c_bpm) {
        c_bpm = v->bpm;
        scr_fill(LY_BPM_X, LY_BPM_Y, LY_BPM_W, 2, CH_SPACE, PAL_WHITE);
        big(LY_BPM_X, LY_BPM_Y, sh_int(b, v->bpm < 0 ? 0 : v->bpm > 999 ? 999 : v->bpm), 1, PAL_G4);
    }
    if (play != c_play) {
        c_play = play;
        trk_transport(play);
    }
    /* bar.beat and the beat lights; counting in, the light of the count (4 is the first, red) */
    if (m == REC_COUNT)
        h = (int8_t)(100 + 4 - (v->rec_beat > 4 ? 4 : v->rec_beat));
    else
        h = (play && v->trk[v->sel & 3].pos < 64) ? v->trk[v->sel & 3].pos : -1;
    if (h != c_hpos) {
        c_hpos = h;
        trk_barbeat(h >= 100 ? -1 : h);
        k = (uint8_t)(h - 100);
        if (h >= 100 && k < 4)
            scr_tile(LY_BEAT_X + LY_BEAT_DX * k, LY_BEAT_Y, k ? TL_LIGHT_WHITE : TL_LIGHT_RED, PAL_WHITE);
    }
    if (v->click != c_click) {
        c_click = v->click;
        if (v->click)
            scr_text(LY_CLICK_X, LR_CLICK_Y, "CLICK", PAL_G3);
        else
            scr_fill(LY_CLICK_X, LR_CLICK_Y, 5, 1, CH_SPACE, PAL_WHITE);
    }
    if (v->solo != c_solo) {
        c_solo = v->solo;
        if (v->solo)
            scr_text(LY_SOLO_X, LR_CLICK_Y, "SOLO", PAL_WHITE);
        else
            scr_fill(LY_SOLO_X, LR_CLICK_Y, 4, 1, CH_SPACE, PAL_WHITE);
    }
}

/* ---- the track rows ---- */

/* The red frame round the track row y (on), or nothing there again (off) */
static void frame(uint8_t y, uint8_t on)
{
    const uint8_t *r = FRAME[0];
    uint8_t t[7], i;

    if (!on) {
        scr_fill(0, y - 1, SCR_W, 1, CH_SPACE, PAL_WHITE);
        scr_fill(0, y + 1, SCR_W, 1, CH_SPACE, PAL_WHITE);
        scr_put(0, y, CH_SPACE, PAL_WHITE);
        scr_put(LR_FRAME_X1, y, CH_SPACE, PAL_WHITE);
        return;
    }
    for (i = 0; i < 7; i++, r += 8)
        t[i] = rect_tile(r, ART_INK);
    cells(1, y - 1, LR_FRAME_X1 - 1, 1, t[FR_TOP], PAL_RED);
    cells(1, y + 1, LR_FRAME_X1 - 1, 1, t[FR_BOT], PAL_RED);
    scr_tile(0, y - 1, t[FR_TL], PAL_RED);
    scr_tile(LR_FRAME_X1, y - 1, t[FR_TR], PAL_RED);
    scr_tile(0, y, t[FR_SIDE], PAL_RED);
    scr_tile(LR_FRAME_X1, y, t[FR_SIDE], PAL_RED);
    scr_tile(0, y + 1, t[FR_BL], PAL_RED);
    scr_tile(LR_FRAME_X1, y + 1, t[FR_BR], PAL_RED);
}

/* Track k on row y, armed (on) in its full colour, else dim (SLOOP rec_rows): the box, the name (10 characters),
 * the 64 steps, blank beyond the length */
static void row(const sl_view_t *v, uint8_t k, uint8_t y, uint8_t on)
{
    const sl_track_t *t = &v->trk[k];
    const char *s = nm_sound(k, t->sound);
    uint8_t j, bits = 0, pal = PAL_T(k), up = on ? TL_STEP_ON : TL_STEP_MID;
    uint8_t len = t->slen < 0 ? 0 : t->slen > 64 ? 64 : (uint8_t)t->slen;
    char b[LR_NAME_W + 1];

    cells(LR_BOX_X, y, 2, 1, (uint8_t)(TL_SOLID + (on ? ART_FULL : ART_DIM)), pal);
    for (j = 0; j < LR_NAME_W && s[j]; j++)
        b[j] = s[j];
    b[j] = 0;
    scr_fill(LR_NAME_X, y, LR_NAME_W, 1, CH_SPACE, PAL_WHITE);
    scr_text(LR_NAME_X, y, b, on ? PAL_WHITE : PAL_G3);
    for (j = 0; j < 64; j++, bits >>= 1) {
        if ((j & 7) == 0)
            bits = t->occ[j >> 3];
        if (j >= len)
            scr_put(LR_STEP_X(j), y, CH_SPACE, PAL_WHITE);
        else
            scr_tile(LR_STEP_X(j), y, (bits & 1) ? up : TL_STEP_OFF, pal);
    }
}

/* The rows that changed; the frame follows the armed track */
static void rows(const sl_view_t *v, sl_diff_t diff, uint8_t m)
{
    uint8_t k, rt = v->rec_trk & 3, y0 = m == REC_FREE ? LR_FT_TRK_Y(0) : LR_TRK_Y(0);

    if (rt != c_trk) {
        if (c_trk != NONE) {
            frame((uint8_t)(y0 + 2 * c_trk), 0);
            diff |= SLD_TRK(c_trk);
        }
        c_trk = rt;
        frame((uint8_t)(y0 + 2 * rt), 1);
        diff |= SLD_TRK(rt);
    }
    for (k = 0; k < SL_NTRACKS; k++)
        if (diff & (SLD_TRK(k) | SLD_STEPS(k)))
            row(v, k, (uint8_t)(y0 + 2 * k), k == rt);
}

/* ---- the dials ---- */

/* The value of dial k, in b (12 bytes): SLOOP rec_screen_draw */
static const char *dial_text(const sl_view_t *v, uint8_t k, char *b)
{
    int16_t len;
    char *s;

    switch (k) {
    case 0:
        return v->rec_mode ? "TEMPO" : "FREE";
    case 1:
        len = v->trk[v->sel & 3].slen;
        len = len < 1 ? 1 : len > 64 ? 64 : len;
        if ((len & 15) == 0) {
            s = sh_int(b, len >> 4);
            strcpy(b + 6, " BARS");
            if (len == 16)
                b[10] = 0;        /* 1 BAR */
        } else {
            s = sh_int(b, len);
            strcpy(b + 6, " ST");
        }
        return s;
    case 2:
        return v->rec_start ? "COUNT" : "NOTE";
    default:
        return v->rec_quant ? "ON" : "OFF";
    }
}

/* The labels and values of the dials that apply, the white frame on the one vl frames (REC READY only) */
static void dials(const sl_view_t *v, vals_t *vl, uint8_t m, uint8_t redo)
{
    uint8_t k, on = applies(v), pos = NONE, cx;
    char b[12];

    use_vals(v, vl);
    if (m == REC_READY)
        pos = vl->tab[vl->sel].vi;
    if (pos != c_dpos) {
        if (c_dpos < 4)
            trk_frame(c_dpos, 0);
        if (pos < 4)
            trk_frame(pos, 1);
        c_dpos = pos;
        redo = 1;
    }
    if (!redo)
        return;
    for (k = 0; k < 4; k++) {
        cx = LY_DIAL_CX(k);
        scr_fill(cx - 7, LY_DLABEL_Y, 14, 2, CH_SPACE, PAL_WHITE);
        if (!((on >> k) & 1))
            continue;
        trk_centred(cx, LY_DLABEL_Y, LABEL[k], PAL_G3);
        trk_centred(cx, LY_DVALUE_Y, dial_text(v, k, b), k == pos ? PAL_WHITE : PAL_G4);
    }
}

/* ---- the bodies ---- */

/* The look of the screen: the REC screen, and on REC READY which of SLOOP three texts (FREE, NOTE, COUNT). Another
 * look is a full draw, so the pool holds the tiles of one text only. */
static uint8_t look(const sl_view_t *v, uint8_t m)
{
    if (m != REC_READY)
        return m;
    return ((v->rec & SLS_R_EMPTY) && !v->rec_mode) ? 3 : v->rec_start ? 9 : 6;
}

/* FREE TAKE: the seconds, and the bars and tempo the loop would make (a dash while there is none) */
static void free_take(const sl_view_t *v)
{
    uint8_t s = v->ft_secs > 99 ? 99 : v->ft_secs, rt = v->rec_trk & 3, n;
    char b[7];

    if (s != c_secs) {
        c_secs = s;
        digit(LR_FT_DIG_X(0), LR_FT_DIG_W, s >= 10 ? s / 10 : NONE);
        digit(LR_FT_DIG_X(1), LR_FT_DIG_W, s % 10);
    }
    if (v->ft_bars == c_bars && v->ft_bpm == c_ftbpm && rt == c_btrk)
        return;
    c_bars = v->ft_bars;
    c_ftbpm = v->ft_bpm;
    c_btrk = rt;
    scr_fill(LR_FT_BARS_X, LR_FT_BARS_Y, SCR_W - LR_FT_BARS_X, LR_FT_BPM_Y + 2 - LR_FT_BARS_Y, CH_SPACE, PAL_WHITE);
    if (!v->ft_bars) {
        big(LR_FT_BARS_X, LR_FT_BARS_Y, "-", 2, PAL_G3);
        return;
    }
    big(LR_FT_BARS_X, LR_FT_BARS_Y, sh_int(b, v->ft_bars), 2, PAL_T(rt));
    big(LR_FT_BUNIT_X, LR_FT_BUNIT_Y, v->ft_bars == 1 ? "BAR" : "BARS", 1, PAL_G4);
    n = (uint8_t)strlen(sh_int(b, v->ft_bpm));
    big(LR_FT_BARS_X, LR_FT_BPM_Y, sh_int(b, v->ft_bpm), 1, PAL_WHITE);
    scr_text(LR_FT_BARS_X + 2 * n + 1, LR_FT_BPM_Y + 1, "BPM", PAL_G3);
}

/* ---- the whole screen ---- */

static void draw_full(uint8_t m, uint8_t l)
{
    const char *title = TITLE[m];
    uint8_t i;

    c_mode = m;
    c_look = l;
    pool_n = TRK_POOL0;
    blink_t = 0;
    scr_fill(0, 0, SCR_W, SCR_H, CH_SPACE, PAL_WHITE);
    d0 = pool_n;                  /* the blinking discs first: their tiles are d0..d1 */
    if (m == REC_READY)
        ring(LR_DONUT_X, LR_DONUT_Y, LR_DONUT_RO, LR_DONUT_RI, ART_RED, PAL_T4);
    else if (m == REC_FREE)
        ring(LR_FT_DISC_X, LR_FT_DISC_Y, LR_FT_DISC_R, 0, ART_RED, PAL_T4);
    d1 = pool_n;
    trk_head_static();
    big((uint8_t)(LR_TITLE_END - 2 * strlen(title)), 0, title, 1, PAL_RED);
    c_bpm = c_ftbpm = -1;
    c_hpos = -2;
    c_play = c_click = c_solo = c_trk = c_beat = c_secs = c_bars = c_btrk = c_dpos = NONE;
    if (m == REC_READY)               /* SLOOP three lines for the start, at 2 x */
        for (i = 0; i < 3; i++)
            big(LR_LINE_X, LR_LINE_Y(i), LINES[l - 3 + i], 1, LINE_PAL[i]);
    if (m == REC_COUNT) {
        ring(LR_CI_DISC_X, LR_CI_DISC_Y, LR_CI_DISC_R, 0, ART_RED, PAL_WHITE);
        vrule(LR_CI_RULE_X);
        big(LR_CI_TEXT_X, LR_CI_TEXT_Y(0), "COUNT-IN", 1, PAL_G4);
        big(LR_CI_TEXT_X, LR_CI_TEXT_Y(1), "ENTER: CANCEL", 1, PAL_G3);
    }
    if (m == REC_FREE) {
        scr_text(LR_FT_S_X, LR_FT_S_Y, "S", PAL_G3);
        vrule(LR_FT_RULE_X);
        big(LR_FT_PRESS_X, LR_FT_PRESS_Y, "PRESS ENTER ON THE 1", 1, PAL_RED);
        cells(0, LR_FT_RULE_Y, SCR_W, 1, TL_RULE, PAL_WHITE);
        big(LR_FT_CLOSE_X, LR_FT_FOOT_Y, "ENTER: CLOSE", 1, PAL_G3);
        big(LR_FT_DROP_X, LR_FT_FOOT_Y, "SPACE: DROP", 1, PAL_G3);
    } else {
        cells(0, LY_DRULE_Y, SCR_W, 1, TL_RULE, PAL_WHITE);
    }
    trk_help_on(HELP[m]);
}

void rec_draw(const sl_view_t *v, vals_t *vl, sl_diff_t diff, uint8_t full)
{
    uint8_t m, l;

    rec_pool_out = 0;
    if (!v)
        return;                   /* REC shows only from a state */
    m = rec_mode(v->rec);
    if (m == REC_NONE)            /* the last frame before the screen goes back: as it was */
        m = c_mode == NONE ? REC_READY : c_mode;
    l = look(v, m);
    if (m != c_mode || l != c_look || c_over)
        full = 1;
    c_over = 0;
    if (full) {
        draw_full(m, l);
        diff = SLD_ALL;
    }
    trk_help_tick();
    blink();
    if (diff & (SLD_HEAD | SLD_POS | SLD_REC))
        head(v, m);
    if (m == REC_COUNT && v->rec_beat != c_beat) {
        c_beat = v->rec_beat;
        digit(LR_CI_DIG_X, LR_CI_DIG_W, (c_beat >= 1 && c_beat <= 4) ? c_beat : NONE);
    }
    if (m == REC_FREE && (diff & SLD_REC))
        free_take(v);
    if (diff & (SLD_REC | SLD_ROWS))
        rows(v, diff, m);
    if (m != REC_FREE)
        dials(v, vl, m, (diff & (SLD_REC | SLD_HEAD | SLD_TRK(v->sel & 3))) != 0);
    if (rec_pool_out && !full)
        c_over = 1;               /* drawn again in full on the next frame, from an empty pool */
}

uint8_t rec_key(act_t a, const sl_view_t *v, vals_t *vl, uint8_t track, rec_send_t send)
{
    uint8_t b[5] = { 0, 0, 0, 0, 0 }, m = rec_mode(v->rec);

    switch (a.k) {
    case ACT_REC:
        b[0] = m == REC_FREE ? SLR_CLOSE : SLR_TOGGLE;
        send(SLC_REC, b);
        return 1;
    case ACT_PLAY:
        if (m != REC_FREE)
            return 0;             /* the transport: on REC READY it starts the count-in or the recording */
        b[0] = SLR_DROP;
        send(SLC_REC, b);
        return 1;
    case ACT_DIAL_PREV:
    case ACT_DIAL_NEXT:
    case ACT_DIAL_CHANGE:
        if (m != REC_READY)
            return 1;             /* no dials to change counting in or on a free take */
        use_vals(v, vl);
        if (a.k == ACT_DIAL_CHANGE)
            vals_step(vl, a.arg, track, send);
        else
            vals_walk(vl, a.k == ACT_DIAL_PREV ? -1 : 1);
        return 1;
    case ACT_PAGES:
    case ACT_HOME:
        return 1;                 /* REC stays while armed (SLOOP: it is drawn over the other screens) */
    default:
        return 0;
    }
}
