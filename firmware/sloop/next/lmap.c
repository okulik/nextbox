/* SPDX-License-Identifier: GPL-3.0-only */
/* lmap: the layer map and the flags byte of the key events (keys.h: keys_apply_track, keys_flags, lmap). In a bank,
 * so the resident area keeps only the map itself, which the ISR reads. No apostrophes in this file (z88dk pragma
 * pre-pass).
 *
 * zsdcc and the banked addresses (as erase.c): a table of this bank indexed in line can make zsdcc take the high byte
 * of its banked address (sym / 256), which z80asm refuses; so the tables are read through at(). */
#include <stdint.h>
#include "kbd.h"
#include "evring.h"
#include "../../../platform/proto/nbnx.h"
#include "../proto/sloop_cmd.h"
#include "keys.h"
#include "cards.h"                    /* app_screen, SCREEN_* */

/* The screen bank SB_LMAP (screens.h): bank 27, which main.c switched maps first (drums_follow) */
#ifdef __SDCC
#pragma codeseg BANK_27
#pragma constseg BANK_27
#include <z80.h>
#include <intrinsic.h>
#define IRQ_OFF(s) do { (s) = z80_get_int_state(); intrinsic_di(); } while (0)
#define IRQ_BACK(s) z80_set_int_state(s)
#else
#define IRQ_OFF(s) ((s) = 0)                /* the host test has no ISR */
#define IRQ_BACK(s) ((void)(s))
#endif

/* The hold bits of the flags byte are those of the platform (kbd.asm adds them), and the hold keys sit on one row
 * with the same bits, so keys_flags reads them from kbd_held of that row */
typedef char lmap_holds_ok[KBD_EV_H0 == SLK_H0 && KBD_EV_H1 == SLK_H1 && KEYS_HOLD0_BIT == KBD_EV_H0 &&
                           KEYS_HOLD1_BIT == KBD_EV_H1 && KEYS_HOLD0_ROW == KEYS_HOLD1_ROW ? 1 : -1];

/* ported from drums.c:132 key_of_lane: the white key of lane l, (l / 7) * 12 + F G A B C D E */
static const uint8_t KEY_OF_LANE[16] = { 0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26 };
/* ported from punch.c:455 PUNCH_BLACK, by the lane a key of the black block doubles: 5 6 7 / T Y U / G H J / B N,
 * and 8, I, K, M none (0x7F, which SLK_KEY makes 0xFF) */
static const uint8_t PUNCH_BLACK[15] = { 1, 3, 5, 0x7F, 8, 10, 13, 0x7F, 15, 17, 20, 0x7F, 22, 25, 0x7F };
/* The layer of each screen (keys_flags) */
static const uint8_t SCREEN_LAYER[SCREEN_N] = {
    [SCREEN_ERASE] = SLK_L_ERASE, [SCREEN_PUNCH] = SLK_L_FX, [SCREEN_ROLL] = SLK_L_ROLL,
    [SCREEN_KEY] = SLK_L_SCALE, [SCREEN_MIX] = SLK_L_MIX,
};

uint8_t lmap[8 * 5];

static uint8_t at(const uint8_t *t, uint8_t i)
{
    return t[i];
}

/* The kinds of keymap (keys.h lmap) */
#define MAP_PIANO 0
#define MAP_PADS  1
#define MAP_ERASE 2
#define MAP_TILES 3

void keys_apply_track(uint8_t track)
{
    const uint8_t *map = kbd_map;
    uint8_t i, f, s, l, e, k, scr = app_screen;

    if (scr == SCREEN_PUNCH || scr == SCREEN_MIX)
        k = MAP_TILES;
    else if (track != SLC_DRUMS || scr == SCREEN_KEY)
        k = MAP_PIANO;
    else
        k = scr == SCREEN_ERASE ? MAP_ERASE : MAP_PADS;
    if (k != MAP_PIANO) {
        for (i = 0; i < sizeof lmap; i++) {
            l = keys_lane[i];
            if (!(l & KEYS_DBL) || (k == MAP_PADS && l != 0xFF))
                e = at(KEY_OF_LANE, l & 15);
            else if (l == 0xFF)
                e = 0xFF;
            else if (k == MAP_ERASE)
                e = 1;                /* F#3: MUTE mode */
            else
                e = at(PUNCH_BLACK, l & 15);
            lmap[i] = e | SLK_KEY;    /* 0xFF and 0x7F stay none */
        }
        map = lmap;
    }
    /* kbd_keymap is two bytes, and the ISR reads it with the flags at each key down: with interrupts on it could
     * see one byte of the old pointer and one of the new, or the pad keymap without KBD_F_FIXED (T6 review).
     * So all three change with interrupts off. A CTC pulse inside the window is lost (pulse mode): a few
     * instructions, once per track change or switch. */
    IRQ_OFF(s);
    f = kbd_flags & (uint8_t)~KBD_F_FIXED;
    kbd_flags = map == lmap ? f | KBD_F_FIXED : f;
    kbd_keymap = map;
    kbd_track = track;
    IRQ_BACK(s);
}

void keys_flags(void)
{
    uint8_t d = (uint8_t)(at(SCREEN_LAYER, app_screen) | (uint8_t)(kbd_base / 12 - 1) << SLK_OCT_SHIFT), s;

    if (d == kbd_ev_d2)
        return;
    kbd_ev_d2 = d;
    IRQ_OFF(s);                       /* one producer at a time: the ISR is the other */
    evr_push(NBNX_EV_CTL | kbd_track, 0, d | (kbd_held(KEYS_HOLD0_ROW) & (KBD_EV_H0 | KBD_EV_H1)),
             (uint8_t)kbd_ticks);
    IRQ_BACK(s);
}
