/* SPDX-License-Identifier: GPL-3.0-only */
/* keybed: see keybed.h; the cells are those of ERASE (layout.h LE_*): the layout of erase.c key_tile, a copy in
 * bank 30 (banks never call each other). No apostrophes in this file (z88dk pragma pre-pass).
 *
 * zsdcc and the banked addresses (as erase.c, lpunch.c): the tables of this bank are read through lp_at() (lpunch.c,
 * the same bank), which gets them as arguments, never indexed in line or kept in a local. A tile is drawn from the
 * cells of its shape (SHAPE, from K.sh) at K.x, K.y, K.w (kb_t), which keeps the calls small. */
#include <stdint.h>
#include <string.h>
#include "scr.h"
#include "layout.h"
#include "lpunch.h"                   /* lp_at, LPT_*: the same bank */
#include "kbd.h"
#include "keybed.h"
#include "../proto/sloop_cmd.h"
#include "../proto/sloop_state.h"

/* The screen bank SB_SONG (screens.h), with the layers */
#ifdef __SDCC
#pragma codeseg BANK_30
#pragma constseg BANK_30
#endif

#ifdef __SDCC
#define KB_RAM 17                 /* the bytes of kb_ram in song_ram.asm: at least sizeof (kb_t), checked here */
typedef char kb_fits[sizeof(kb_t) <= KB_RAM ? 1 : -1];
#define WORK()
#else
kb_t kb_ram;
uint16_t kb_tiles;
#define WORK() (kb_tiles++)
#endif
#define K kb_ram

static const char NN[] = "C C#D D#E F F#G G#A A#B ";
/* The letters: the piano keys (kbd_map order, key i plays kbd_base + i), then the pads */
static const char LET[] = "ZSXDCVGBHNJMQ2W3ER5T6Y7U1234QWERASDFZXCV";
/* Semitone s of a row: its white key (0..6), or 0x80 and the white key after it for a black key (erase.c KPOS) */
static const uint8_t KPOS[12] = { 0, 0x81, 1, 0x82, 2, 3, 0x84, 4, 0x85, 5, 0x86, 6 };
/* The text style of each kind (KB_*): a white key or pad, then a black key */
static const uint8_t PALS[10] = {
    PL_DIM, PAL_HELP, PAL_MSG, PAL_INV_WHITE, PAL_INV_T(1), PL_BDIM, PAL_G3, PAL_WHITE, PAL_INV_WHITE, PAL_INV_T(1),
};
/* The cells of a shape: the top row with the band (first, middle, last), without it, the sides of the text rows,
 * the bottom row; a white key or pad (0), a black key (11) */
#define SH_BLACK 11
static const uint8_t SHAPE[22] = {
    KBT_BAND, KBT_BAND, KBT_BAND_E, 0, 0, KBT_EDGE, 0, KBT_EDGE, KBT_BOT, KBT_BOT, KBT_BOT_E,
    KBT_BTL_B, KBT_BT_B, KBT_BTR_B, LPT_BTL, LPT_BT, LPT_BTR, LPT_BL, LPT_BR, LPT_BBL, LPT_BB, LPT_BBR,
};

uint8_t kb_track(const sl_view_t *v)
{
    uint8_t sel = v ? v->sel & 3 : kbd_track & 3;

    if (v ? v->trk[sel].engine == SLS_ENGINE_DRUMS : sel == SLC_DRUMS)
        sel |= KB_DRUM;
    return sel;
}

uint8_t kb_bit(const uint8_t *a, uint8_t i)
{
    return (a[i >> 3] >> (i & 7)) & 1;
}

char *kb_note(char *b, uint8_t n)
{
    n <<= 1;
    *b++ = (char)lp_at((const uint8_t *)NN, n);
    if ((*b = (char)lp_at((const uint8_t *)NN, (uint8_t)(n + 1))) != CH_SPACE)
        b++;
    *b = 0;
    return b;
}

/* Row dy of the tile: cell j of the shape, then j + 1, the last cell j + 2 */
static void row(uint8_t dy, uint8_t j, uint8_t pal)
{
    uint8_t r[LE_PAD_W];

    j += K.sh;
    memset(r, lp_at(SHAPE, j + 1), K.w);
    r[0] = lp_at(SHAPE, j);
    r[K.w - 1] = lp_at(SHAPE, j + 2);
    scr_tiles_diff(K.x, K.y + dy, r, K.w, pal);
}

/* Text row dy of the tile: s from cell dx, between the sides of the shape */
static void text(uint8_t dy, uint8_t dx, const char *s, uint8_t pal)
{
    uint8_t b[LE_PAD_W], w = K.w;

    memset(b, 0, w);
    b[0] = lp_at(SHAPE, K.sh + 6);
    for (; *s && dx < w - 1; s++, dx++)
        b[dx] = (uint8_t)(*s - CH_SPACE);
    b[w - 1] = lp_at(SHAPE, K.sh + 7);
    scr_tiles_diff(K.x, K.y + dy, b, w, pal);
}

/* The n keys (KB_NKEYS: the piano rows, from y_upper and y_lower; 16: the pads), their styles and labels from f */
static void keys(uint8_t n, uint8_t y_upper, uint8_t y_lower, kb_tile_fn f)
{
    uint8_t i, k, st, pal, ly;
    char b[KB_LABEL], c[2];

    c[1] = 0;
    for (i = 0; i < n; i++) {
        WORK();
        st = KB_GREY;
        b[0] = 0;
        f(i, &st, b);
        K.sh = 0;
        ly = LE_NOTE_DY;
        if (n == 16) {                    /* a pad: the letter above the label */
            K.x = LE_PAD_X(i);
            K.y = LE_PAD_Y(i);
            K.w = LE_PAD_W;
            ly = LE_LET_DY;
            c[0] = (char)lp_at((const uint8_t *)LET, (uint8_t)(KB_NKEYS + i));
        } else {
            K.y = i < 12 ? y_lower : y_upper;
            k = lp_at(KPOS, i < 12 ? i : (uint8_t)(i - 12));
            c[0] = (char)lp_at((const uint8_t *)LET, i);
            if (k & 0x80) {               /* a black key, over the white keys */
                K.sh = SH_BLACK;
                K.x = LE_BKEY_X(k & 7);
                K.y -= LE_KEY_H;
                K.w = LE_BKEY_W;
            } else {
                K.x = LE_WKEY_X(k);
                K.w = LE_WKEY_W;
            }
        }
        k = st & 7;
        pal = lp_at(PALS, (uint8_t)((K.sh ? 5 : 0) + k));
        if (st & 0x80)
            row(0, 0, PAL_INV_T((st >> 4) & 3));
        else
            row(0, 3, pal);
        text(ly, K.sh ? 1 : (uint8_t)((K.w - 1 - strlen(b)) >> 1), b, pal);
        text((uint8_t)(LE_NOTE_DY + LE_LET_DY - ly), K.sh ? 1 : 0, c, k >= KB_HELD ? pal : K.sh ? PAL_G3 : PAL_HELP);
        row(LE_KEY_H - 1, 8, pal);
    }
}

void kb_piano(uint8_t y_upper, uint8_t y_lower, kb_tile_fn f)
{
    keys(KB_NKEYS, y_upper, y_lower, f);
}

void kb_pads(kb_tile_fn f)
{
    keys(16, 0, 0, f);
}
