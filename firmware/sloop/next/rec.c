/* SPDX-License-Identifier: GPL-3.0-only */
/* rec: see rec.h; the cells are those of layout.h (LR_*, and LY_* for the header and the dials). The layout, the
 * texts and which dials apply are ported from SLOOP ui_studio.c:806 rec_screen_draw, the digit from
 * ui_studio.c:751 te_digit, on the cells of the mockup m3-rec.html. No apostrophes in this file (z88dk pragma
 * pre-pass).
 *
 * What is on the screen is remembered here (the c_* copies), as in tracks.c, so a frame draws again only what
 * changed. Each large character cell and disc cell is a tile of the pool (rec.h). The donut and the
 * free take disc are made first on a full draw, so their tiles are the run d0..d1, which blink recolours in place:
 * ART_RED and ART_DIM (in PAL_T4 the dim orange, SLOOP TE_DIM[3]) differ in all four bits, so a blink is an
 * exclusive or.
 *
 * Time (plan 3 task 12, O1: a full draw of 521 ms let the heartbeat stop and nextboxd detach). A full draw must
 * stay under 100 ms on the KS3, so the pool is looked up by what a cell is made of, before it is drawn: a cell of
 * text at 2 x is the 4 x 4 font bits under it, 16 bits (a cell at 4 x is the same, each bit doubled), and gh
 * finds the tile of those bits; only bits not seen yet are drawn, from a table (EXP). The disc cells (at most 40 a
 * draw) are drawn a row of pixels at a time and compared by their pixels, a checksum first (keep). The 8 tiles of
 * the red frame and the rule are all different, made without a look-up, and are not in the pool: they are tiles
 * 102..109 (TR_FRAME), the single-tile quarter rings of scr.h, which no screen of the app draws since T13 (task
 * 13G: in unscii-8 the text of FREE TAKE takes 40 tiles, and its numbers up to 25, which the pool could not hold
 * beside the frame). A row of cells goes to the screen in one call (scr_tiles, scr_tfill). tests/test_rec.c
 * test_full_draw_work bounds the work of a full draw.
 *
 * The pool has three parts. A full draw fills the first with what stays (the discs, the title and the
 * other text, from p_txt); on REC READY the three lines have the next P_LINES tiles, from p_lin, drawn again there
 * when START or MODE gives another text (relook); the numbers that change (the BPM of the header, the bars and
 * tempo of the free take) take the tiles after, from p_var on. When those run out, that part alone is emptied and
 * the numbers drawn again (renew). The numbers do not look up the tiles of the lines, nor the lines those of the
 * numbers, so each part is drawn again without touching a cell of another: neither a tempo nor another text
 * draws the screen in full (O1: a full draw shows as a flicker). */
#include <stdint.h>
#include <string.h>
#include "scr.h"
#include "layout.h"
#include "rec.h"
#include "tracks.h"
#include "cards.h"
#include "names.h"
#include "shared.h"
#include "screens.h"
#include "kbd.h"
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
#ifndef __SDCC
rec_work_t rec_work;
#define WORK(f) (rec_work.f++)
#else
#define WORK(f)
#endif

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
 * edge, a side, and the corners top left, top right, bottom left, bottom right; tile TR_FRAME + FR_*. The rule
 * (vrule) is tile TR_FRAME + FR_RULE. */
#define TR_FRAME TL_RING_0
#define FR_RULE 7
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

/* A nibble of font bits (the left bit first) as the 4 bytes of a row of a cell at 2 x: each bit 2 pixels */
#define X2(n) { ((n) & 8) ? INK2 : 0, ((n) & 4) ? INK2 : 0, ((n) & 2) ? INK2 : 0, ((n) & 1) ? INK2 : 0 }
static const uint8_t EXP[16][4] = {
    X2(0), X2(1), X2(2), X2(3), X2(4), X2(5), X2(6), X2(7),
    X2(8), X2(9), X2(10), X2(11), X2(12), X2(13), X2(14), X2(15),
};

/* What is on the screen */
#define P_N    (256 - TRK_POOL0)
#define GH_N   128                /* the hash of the text cells: a power of 2, over P_N */
/* The tiles of the lines of REC READY, the most of the three texts in unscii-8 (task 13G): COUNT takes 23, FREE 20,
 * NOTE 18. With the donut (22) and the title (21) from tile 173, the numbers have 239..255: 17, where a BPM of 3
 * digits takes at most 12 (145, 154, 415, 451, 514, 541). FREE TAKE: the disc (15) and its text (40), so the
 * numbers have 228..255: 28, where the BPM, the bars and the tempo of the take take at most 25 together.
 * COUNT-IN: the disc (19) and its text (31), so 223..255. (tests/test_rec.c test_pool_fits, which tries every BPM,
 * and test_relook) */
#define P_LINES 23
static uint8_t pool_n;            /* the next tile of the pool, 0 when it has run out */
static uint8_t p_txt, p_lin, p_var; /* the first tile of text, of the lines of REC READY, of the numbers */
static uint8_t p_end;             /* new tiles stop here (0: at 255) */
static uint8_t s0, sn;            /* tiles s0 .. s0 + sn - 1 are not looked up: the lines for the numbers */
static uint8_t gkh[P_N], gkl[P_N]; /* a text tile: its font bits (high, low); a disc tile: gkl is its checksum */
static uint8_t gh[GH_N];          /* pool tiles of text by their font bits, 0 where none */
static uint8_t d0, d1;            /* the blinking tiles */
static uint8_t blink_t;
static uint8_t c_mode = NONE, c_look, c_trk, c_beat, c_secs, c_bars, c_btrk, c_play, c_click, c_solo, c_dpos;
static int8_t c_hpos;
static int16_t c_bpm, c_ftbpm;

/* ---- the pool ---- */

/* The definition the next pool tile would get, or 0 when the pool has run out */
static uint8_t *slot(void)
{
    if (pool_n != p_end)
        return scr_tiledef(pool_n);
    rec_pool_out = 1;
    return 0;
}

/* The tile for what slot() was given, a disc or ring cell of checksum sum: a pool tile with the same pixels, else
 * that one. Called while a full draw makes the discs, before any other pool tile, so every tile before pool_n is
 * one of these. */
static uint8_t keep(uint8_t sum)
{
    uint8_t *d = scr_tiledef(pool_n), *u = gkl, t;

    WORK(keeps);
    for (t = TRK_POOL0; t != pool_n; t++, u++)
        if (*u == sum) {
            WORK(cmps);
            if (!memcmp(scr_tiledef(t), d, 32))
                return t;
        }
    *u = sum;
    return pool_n++;              /* past 255 it is 0: run out */
}

/* Two rows of a cell at 2 x from the nibble n */
static void rows2(uint8_t *d, uint8_t n)
{
    const uint8_t *e = EXP[n];

    d[0] = d[4] = e[0];
    d[1] = d[5] = e[1];
    d[2] = d[6] = e[2];
    d[3] = d[7] = e[3];
}

/* A new tile for the text cell of font bits hi, lo (not 0), into slot h of gh; 0 (a space) when the pool has run
 * out */
static uint8_t glyph_new(uint8_t hi, uint8_t lo, uint8_t h)
{
    uint8_t *d, i;

    if (pool_n == p_end) {
        rec_pool_out = 1;
        return 0;
    }
    WORK(glyphs);
    d = scr_tiledef(pool_n);
    rows2(d, hi >> 4);
    rows2(d + 8, hi & 0x0F);
    rows2(d + 16, lo >> 4);
    rows2(d + 24, lo & 0x0F);
    gh[h] = pool_n;
    i = pool_n - TRK_POOL0;
    gkh[i] = hi;
    gkl[i] = lo;
    return pool_n++;              /* past 255 it is 0: run out */
}

/* The tile of a text cell of font bits hi, lo (4 nibbles, the top row first): 0 (a space) when they are 0 or the
 * pool has run out. gh finds it (open addressing; not one of s0.., which may hold the same bits twice), else
 * glyph_new makes it. */
static uint8_t glyph(uint8_t hi, uint8_t lo)
{
    uint8_t h, t, i;

    WORK(text);
    if (!(hi | lo))
        return 0;
    h = (hi ^ (uint8_t)(lo << 1) ^ (lo >> 3)) & (GH_N - 1);
    while ((t = gh[h]) != 0) {
        i = t - TRK_POOL0;
        if (gkl[i] == lo && gkh[i] == hi && (uint8_t)(t - s0) >= sn)
            return t;
        WORK(probes);
        h = (h + 1) & (GH_N - 1);
    }
    return glyph_new(hi, lo, h);
}

/* The text tiles from t to e (not e; e 0: to 255) into gh */
static void rehash(uint8_t t, uint8_t e)
{
    uint8_t h, i;

    for (; t != e; t++) {
        i = t - TRK_POOL0;
        h = (gkh[i] ^ (uint8_t)(gkl[i] << 1) ^ (gkl[i] >> 3)) & (GH_N - 1);
        while (gh[h])
            h = (h + 1) & (GH_N - 1);
        gh[h] = t;
    }
}

/* Pixels r[0]..r[2] across, r[1]..r[3] down of d in colour c */
static void rect(uint8_t *d, const uint8_t *r, uint8_t c)
{
    uint8_t x, y;

    for (y = r[1]; y <= r[3]; y++)
        for (x = r[0]; x <= r[2]; x++)
            d[y * 4 + (x >> 1)] |= (x & 1) ? c : (uint8_t)(c << 4);
}

/* Tile TR_FRAME + i as up to two rectangles (FRAME[i]), colour c (a full draw: no cell shows it yet) */
static void rect_tile(uint8_t i, const uint8_t *r, uint8_t c)
{
    uint8_t *d = scr_tiledef((uint8_t)(TR_FRAME + i));

    memset(d, 0, 32);
    rect(d, r, c);
    rect(d, r + 4, c);
}

/* The top 2 bits of b, each doubled, as the two equal nibbles of a font row at 2 x (a cell at 4 x) */
static uint8_t dbl(uint8_t b)
{
    return (uint8_t)(((b & 0x80) ? 0xCC : 0) | ((b & 0x40) ? 0x33 : 0));
}

/* s from (x, y) at 2 x (sh 1: 2 x 2 cells a character) or 4 x (sh 2: 4 x 4 cells), in text style pal: each
 * glyph pixel 2 or 4 pixels across and down, a row of cells at a time (scr_tiles). A cell at 2 x is a nibble of
 * 4 font rows; at 4 x, 2 bits of 2 rows, each doubled (dbl) into the nibbles of 2 x, which has them twice. */
static void big(uint8_t x, uint8_t y, const char *s, uint8_t sh, uint8_t pal)
{
    const uint8_t *r;
    const char *c;
    uint8_t row[SCR_W], n = sh == 1 ? 2 : 4, cx, cy, i;

    for (cy = 0; cy < n; cy++) {
        for (c = s, i = 0; *c && i <= SCR_W - n; c++) {
            r = scr_font8((uint8_t)*c);
            if (sh == 1) {
                r += cy * 4;
                row[i++] = glyph((r[0] & 0xF0) | (r[1] >> 4), (r[2] & 0xF0) | (r[3] >> 4));
                row[i++] = glyph((uint8_t)(r[0] << 4) | (r[1] & 0x0F), (uint8_t)(r[2] << 4) | (r[3] & 0x0F));
            } else {
                r += cy * 2;
                for (cx = 0; cx < 8; cx += 2)
                    row[i++] = glyph(dbl((uint8_t)(r[0] << cx)), dbl((uint8_t)(r[1] << cx)));
            }
        }
        scr_tiles(x, y + cy, row, i, pal);
    }
}

/* The pixels of a cell row of a ring at 1 bit each, the left one in bit 7, as 2 pixels a byte in colour c (pix) */
#define RING_W 10                 /* cells across a ring, at most: 2 ro / 8 + 2 for ro up to 31 */
#if LR_DONUT_RO > 31 || LR_CI_DISC_R > 31 || LR_FT_DISC_R > 31
#error "a disc wider than RING_W cells"
#endif
/* Pixels s0..s1 of a row of bits (masks by shifts: a table indexed in a byte made zsdcc take the high byte of the
 * banked address, next-memory.md) */
static void bits_on(uint8_t *row, uint8_t s0, uint8_t s1)
{
    uint8_t i = s0 >> 3, j = s1 >> 3, l = (uint8_t)(0xFF >> (s0 & 7)), r = (uint8_t)(0xFF << (7 - (s1 & 7)));

    if (i == j) {
        row[i] |= l & r;
        return;
    }
    row[i] |= l;
    for (i++; i < j; i++)
        row[i] = 0xFF;
    row[j] |= r;
}

/* A ring round (cx, cy) pixels, radii ri..ro (ri 0: a disc, ro at most 31), colour index c, its cells in text
 * style pal; the pixels of tracks.c ring_cell. Pixel px of the row Y = 4 (py - cy) + 2 is in when the odd square
 * (2 k + 1)^2 lies within i2 - Y^2 .. o2 - Y^2, k = px - cx right of the centre, cx - 1 - px left of it: so a row
 * is two spans, from the inner k (b) to the outer (a), found from those of the row before by adding or taking odd
 * squares (qa, qb). Y stays within 180 (as ring_cell asks) for ro up to 31. A row of cells at a time: the bits of
 * its 8 rows, then each cell from them. */
static void ring(int16_t cx, int16_t cy, uint8_t ro, uint8_t ri, uint8_t c, uint8_t pal)
{
    uint8_t bits[8][RING_W], pix[4], row[RING_W], x, y, py, a = 0, b = 0, m, sum, *d, *p;
    uint8_t x0 = (uint8_t)((cx - ro) >> 3), x1 = (uint8_t)((cx + ro) >> 3);
    uint8_t y0 = (uint8_t)((cy - (ro >> 1) - 1) >> 3), y1 = (uint8_t)((cy + (ro >> 1) + 1) >> 3);
    uint16_t o2 = (uint16_t)(4 * ro * ro), i2 = (uint16_t)(4 * ri * ri), y2, lim, qa = 1, qb = 1;
    int16_t Y, l = (int16_t)(cx - 8 * x0);    /* the centre in the bits */

    pix[0] = 0;
    pix[1] = c;
    pix[2] = (uint8_t)(c << 4);
    pix[3] = (uint8_t)(c << 4 | c);
    for (y = y0; y <= y1; y++) {
        memset(bits, 0, sizeof bits);
        for (py = 0, Y = (int16_t)(4 * (8 * y - cy) + 2); py < 8; py++, Y += 4) {
            m = (uint8_t)(Y < 0 ? -Y : Y);
            y2 = (uint16_t)m * m;
            if (y2 >= o2)
                continue;         /* not even k = 0 */
            for (lim = o2 - y2; qa > lim; a--)
                qa -= 8 * a;
            for (; qa + 8 * a + 8 <= lim; a++)
                qa += 8 * a + 8;
            lim = i2 > y2 ? i2 - y2 : 0;
            for (; b && qb - 8 * b >= lim; b--)
                qb -= 8 * b;
            for (; qb < lim; b++)
                qb += 8 * b + 8;
            if (b <= a) {
                bits_on(bits[py], (uint8_t)(l - a - 1), (uint8_t)(l - b - 1));
                bits_on(bits[py], (uint8_t)(l + b), (uint8_t)(l + a));
            }
        }
        for (x = 0; x <= x1 - x0; x++) {
            row[x] = 0;
            if ((d = slot()) == 0)
                continue;
            for (py = 0, p = &bits[0][x], m = sum = 0; py < 8; py++, p += RING_W) {
                m |= *p;
                sum = (uint8_t)((uint8_t)(sum << 1 | sum >> 7) ^ *p);
                *d++ = pix[*p >> 6];
                *d++ = pix[(*p >> 4) & 3];
                *d++ = pix[(*p >> 2) & 3];
                *d++ = pix[*p & 3];
            }
            if (m)
                row[x] = keep(sum);   /* no pixels: a space */
        }
        scr_tiles(x0, y, row, x, pal);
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

/* The digit dig (0..9; NONE blank) in seven segments of white cells, w x LR_DIG_H from (x, LR_DIG_Y), the sides
 * two cells wide (as tall on the screen as a row) */
static void digit(uint8_t x, uint8_t w, uint8_t dig)
{
    uint8_t m = dig < 10 ? SEG[dig] : 0, y = LR_DIG_Y, h = LR_DIG_H / 2;

    scr_fill(x, y, w, LR_DIG_H, CH_SPACE, PAL_WHITE);
    if (m & 0x01)
        scr_tfill(x, y, w, 1, SEG_CELL, PAL_WHITE);                  /* a */
    if (m & 0x02)
        scr_tfill(x + w - 2, y, 2, h + 1, SEG_CELL, PAL_WHITE);      /* b */
    if (m & 0x04)
        scr_tfill(x + w - 2, y + h, 2, h + 1, SEG_CELL, PAL_WHITE);  /* c */
    if (m & 0x08)
        scr_tfill(x, y + 2 * h, w, 1, SEG_CELL, PAL_WHITE);          /* d */
    if (m & 0x10)
        scr_tfill(x, y + h, 2, h + 1, SEG_CELL, PAL_WHITE);          /* e */
    if (m & 0x20)
        scr_tfill(x, y, 2, h + 1, SEG_CELL, PAL_WHITE);              /* f */
    if (m & 0x40)
        scr_tfill(x, y + h, w, 1, SEG_CELL, PAL_WHITE);              /* g */
}

/* A rule down column x, LR_DIG_H rows from LR_DIG_Y, in ART_G2 */
static void vrule(uint8_t x)
{
    rect_tile(FR_RULE, FRAME[FR_SIDE], ART_G2);
    scr_tfill(x, LR_DIG_Y, 1, LR_DIG_H, (uint8_t)(TR_FRAME + FR_RULE), PAL_WHITE);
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

/* The BPM, at 2 x in the tiles of the numbers */
static void bpm(const sl_view_t *v)
{
    char b[7];

    if (v->bpm == c_bpm)
        return;
    c_bpm = v->bpm;
    scr_fill(LY_BPM_X, LY_BPM_Y, LY_BPM_W, 2, CH_SPACE, PAL_WHITE);
    big(LY_BPM_X, LY_BPM_Y, sh_int(b, v->bpm < 0 ? 0 : v->bpm > 999 ? 999 : v->bpm), 1, PAL_G4);
}

static void head(const sl_view_t *v, uint8_t m)
{
    uint8_t play = v->flags & SLS_F_PLAYING, k;
    int8_t h;

    bpm(v);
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

/* The red frame round the track row y (on), or nothing there again (off), in the tiles TR_FRAME + FR_* */
static void frame(uint8_t y, uint8_t on)
{
    if (!on) {
        scr_fill(0, y - 1, SCR_W, 1, CH_SPACE, PAL_WHITE);
        scr_fill(0, y + 1, SCR_W, 1, CH_SPACE, PAL_WHITE);
        scr_put(0, y, CH_SPACE, PAL_WHITE);
        scr_put(LR_FRAME_X1, y, CH_SPACE, PAL_WHITE);
        return;
    }
    scr_tfill(1, y - 1, LR_FRAME_X1 - 1, 1, TR_FRAME + FR_TOP, PAL_RED);
    scr_tfill(1, y + 1, LR_FRAME_X1 - 1, 1, TR_FRAME + FR_BOT, PAL_RED);
    scr_tile(0, y - 1, TR_FRAME + FR_TL, PAL_RED);
    scr_tile(LR_FRAME_X1, y - 1, TR_FRAME + FR_TR, PAL_RED);
    scr_tile(0, y, TR_FRAME + FR_SIDE, PAL_RED);
    scr_tile(LR_FRAME_X1, y, TR_FRAME + FR_SIDE, PAL_RED);
    scr_tile(0, y + 1, TR_FRAME + FR_BL, PAL_RED);
    scr_tile(LR_FRAME_X1, y + 1, TR_FRAME + FR_BR, PAL_RED);
}

/* Track k on row y, armed (on) in its full colour, else dim (SLOOP rec_rows): the box, the name (10 characters),
 * the 64 steps, blank beyond the length */
static void row(const sl_view_t *v, uint8_t k, uint8_t y, uint8_t on)
{
    const sl_track_t *t = &v->trk[k];
    const char *s = nm_sound(k, t->sound);
    uint8_t j, bits = 0, pal = PAL_T(k), up = on ? TL_STEP_ON : TL_STEP_MID;
    uint8_t len = t->slen < 0 ? 0 : t->slen > 64 ? 64 : (uint8_t)t->slen, st[64];
    char b[LR_NAME_W + 1];

    scr_tfill(LR_BOX_X, y, 2, 1, (uint8_t)(TL_SOLID + (on ? ART_FULL : ART_DIM)), pal);
    for (j = 0; j < LR_NAME_W && s[j]; j++)
        b[j] = s[j];
    b[j] = 0;
    scr_fill(LR_NAME_X, y, LR_NAME_W, 1, CH_SPACE, PAL_WHITE);
    scr_text(LR_NAME_X, y, b, on ? PAL_WHITE : PAL_G3);
    for (j = 0; j < len; j++, bits >>= 1) {
        if ((j & 7) == 0)
            bits = t->occ[j >> 3];
        st[j] = (bits & 1) ? up : TL_STEP_OFF;
    }
    scr_tiles(LR_STEP_X(0), y, st, len, pal);
    scr_fill(LR_STEP_X(len), y, 64 - len, 1, CH_SPACE, PAL_WHITE);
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
 * REC screen is a full draw; another text on REC READY draws the lines again (relook). */
static uint8_t look(const sl_view_t *v, uint8_t m)
{
    if (m != REC_READY)
        return m;
    return ((v->rec & SLS_R_EMPTY) && !v->rec_mode) ? 3 : v->rec_start ? 9 : 6;
}

/* FREE TAKE: the seconds, and the bars and tempo the loop would make (a dash while there is none), these in the
 * tiles of the numbers */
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

/* The tiles of the numbers ran out: that part of the pool is emptied (gh keeps the text p_txt..p_lin; the numbers
 * do not look up the lines), and the numbers are drawn again into it. What does not fit even so shows blank,
 * rec_pool_out still set. */
static void renew(const sl_view_t *v, uint8_t m)
{
    WORK(renews);
    memset(gh, 0, sizeof gh);
    rehash(p_txt, p_lin);
    pool_n = p_var;
    rec_pool_out = 0;
    c_bpm = -1;
    bpm(v);
    if (m == REC_FREE) {
        c_ftbpm = -1;
        free_take(v);
    }
}

/* SLOOP three lines for the start of look l (REC READY), at 2 x, in the tiles p_lin..p_var (P_LINES: the most
 * any look takes) */
static void lines(uint8_t l)
{
    uint8_t i, n = pool_n;

    pool_n = p_lin;
    p_end = p_var;
    for (i = 0; i < 3; i++)
        big(LR_LINE_X, LR_LINE_Y(i), LINES[l - 3 + i], 1, LINE_PAL[i]);
    p_end = 0;
    pool_n = n;
}

/* Another text on REC READY (START, or MODE in an empty project; O1: a full draw flickered): the lines go blank
 * first, so no cell shows a tile while it is drawn again, then the new ones take the tiles of the lines. They
 * look up the text before them, not the numbers, which keep their tiles (and do not look up the lines). */
static void relook(uint8_t l)
{
    uint8_t i;

    for (i = 0; i < 3; i++)
        scr_fill(LR_LINE_X, LR_LINE_Y(i), (uint8_t)(2 * strlen(LINES[c_look - 3 + i])), 2, CH_SPACE, PAL_WHITE);
    memset(gh, 0, sizeof gh);
    rehash(p_txt, p_lin);
    rehash(p_var, pool_n);
    s0 = p_var;
    sn = (uint8_t)(0 - p_var);    /* to 255 */
    lines(l);
    s0 = p_lin;
    sn = p_var - p_lin;
    c_look = l;
}

/* ---- the whole screen ---- */

static void draw_full(uint8_t m, uint8_t l)
{
    const char *title = TITLE[m];
    const uint8_t *r;
    uint8_t i;

    WORK(fulls);
    c_mode = m;
    c_look = l;
    pool_n = TRK_POOL0;
    p_end = sn = 0;
    memset(gh, 0, sizeof gh);
    blink_t = 0;
    scr_fill(0, 0, SCR_W, SCR_H, CH_SPACE, PAL_WHITE);
    d0 = pool_n;                  /* the blinking discs first: their tiles are d0..d1 */
    if (m == REC_READY)
        ring(LR_DONUT_X, LR_DONUT_Y, LR_DONUT_RO, LR_DONUT_RI, ART_RED, PAL_T4);
    else if (m == REC_FREE)
        ring(LR_FT_DISC_X, LR_FT_DISC_Y, LR_FT_DISC_R, 0, ART_RED, PAL_T4);
    d1 = pool_n;
    if (m == REC_COUNT)
        ring(LR_CI_DISC_X, LR_CI_DISC_Y, LR_CI_DISC_R, 0, ART_RED, PAL_WHITE);
    for (i = 0, r = FRAME[0]; i < 7; i++, r += 8)    /* the red frame, drawn by rows (a pointer walk: FRAME[i] */
        rect_tile(i, r, ART_INK);                    /* made zsdcc take FRAME / 256, which z80asm warns of) */
    if (m == REC_COUNT)
        vrule(LR_CI_RULE_X);
    if (m == REC_FREE)
        vrule(LR_FT_RULE_X);
    p_txt = pool_n;                   /* the text from here */
    trk_head_static();
    big((uint8_t)(LR_TITLE_END - 2 * strlen(title)), 0, title, 1, PAL_RED);
    c_bpm = c_ftbpm = -1;
    c_hpos = -2;
    c_play = c_click = c_solo = c_trk = c_beat = c_secs = c_bars = c_btrk = c_dpos = NONE;
    if (m == REC_READY) {
        p_lin = pool_n;
        p_var = (uint8_t)(p_lin + P_LINES);
        lines(l);
    }
    if (m == REC_COUNT) {
        big(LR_CI_TEXT_X, LR_CI_TEXT_Y(0), "COUNT-IN", 1, PAL_G4);
        big(LR_CI_TEXT_X, LR_CI_TEXT_Y(1), "ENTER: CANCEL", 1, PAL_G3);
    }
    if (m == REC_FREE) {
        scr_text(LR_FT_S_X, LR_FT_S_Y, "S", PAL_G3);
        big(LR_FT_PRESS_X, LR_FT_PRESS_Y, "PRESS ENTER ON THE 1", 1, PAL_RED);
        scr_tfill(0, LR_FT_RULE_Y, SCR_W, 1, TL_RULE, PAL_WHITE);
        big(LR_FT_CLOSE_X, LR_FT_FOOT_Y, "ENTER: CLOSE", 1, PAL_G3);
        big(LR_FT_DROP_X, LR_FT_FOOT_Y, "SPACE: DROP", 1, PAL_G3);
    } else {
        scr_tfill(0, LY_DRULE_Y, SCR_W, 1, TL_RULE, PAL_WHITE);
    }
    if (m != REC_READY)
        p_lin = p_var = pool_n;
    pool_n = p_var;                   /* the numbers from here, drawn by rec_draw */
    s0 = p_lin;
    sn = p_var - p_lin;
    trk_help_on(HELP[m]);
}

void rec_draw(const sl_view_t *v, sl_diff_t diff, uint8_t full)
{
    uint8_t m, l;

    rec_pool_out = 0;
    if (!v)
        return;                   /* REC shows only from a state */
    m = rec_mode(v->rec);
    if (m == REC_NONE)            /* the last frame before the screen goes back: as it was */
        m = c_mode == NONE ? REC_READY : c_mode;
    l = look(v, m);
    if (m != c_mode)
        full = 1;
    if (full) {
        draw_full(m, l);
        diff = SLD_ALL;
    } else if (l != c_look) {
        relook(l);
    }
    trk_help_tick();
    blink();
    if (diff & (SLD_HEAD | SLD_POS | SLD_REC))
        head(v, m);
    if (diff & SLD_SONG)
        trk_head_sect(v);
    if (m == REC_COUNT && v->rec_beat != c_beat) {
        c_beat = v->rec_beat;
        digit(LR_CI_DIG_X, LR_CI_DIG_W, (c_beat >= 1 && c_beat <= 4) ? c_beat : NONE);
    }
    if (m == REC_FREE && (diff & SLD_REC))
        free_take(v);
    if (rec_pool_out)
        renew(v, m);
    if (diff & (SLD_REC | SLD_ROWS))
        rows(v, diff, m);
    if (m != REC_FREE)
        dials(v, &app_vals, m, (diff & (SLD_REC | SLD_HEAD | SLD_TRK(v->sel & 3))) != 0);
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
    case ACT_LAYER:
    case ACT_HOME:
        return 1;                 /* REC stays while armed (SLOOP: it is drawn over the other screens) */
    default:
        return 0;
    }
}

/* ---- its row of screen_tab (screens.h) ---- */

uint8_t rec_tab_key(act_t a, uint8_t rep)
{
    (void)rep;
    return rec_key(a, &app_view, &app_vals, kbd_track, app_link.send);
}
