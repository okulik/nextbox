/* SPDX-License-Identifier: GPL-3.0-only */
/* keys: see keys.h. No apostrophes in this file (z88dk pragma pre-pass). */
#include <stdint.h>
#include "kbd.h"
#define SL_IDS_NO_NAMES                /* sl_lane_note only */
#include "sloop_ids.h"
#include "../proto/sloop_cmd.h"
#include "keys.h"

#ifdef __SDCC
#include <z80.h>
#include <intrinsic.h>
#define IRQ_OFF(s) do { (s) = z80_get_int_state(); intrinsic_di(); } while (0)
#define IRQ_BACK(s) z80_set_int_state(s)
#else
#define IRQ_OFF(s) ((s) = 0)                /* the host test has no ISR */
#define IRQ_BACK(s) ((void)(s))
#endif

uint8_t keys_cs, keys_ss;

/* The letter keys of the S+ and C+ rows: the first N_LAYER have a layer (S+), all have pages (C+), and the
 * last three have pages with S+ too */
#define N_LAYER 7
#define N_LET   10
static const uint8_t let_code[N_LET] = { KC_F, KC_E, KC_A, KC_S, KC_K, KC_G, KC_O, KC_N, KC_L, KC_P };
static const uint8_t let_char[N_LET] = { LET_F, LET_E, LET_A, LET_S, LET_K, LET_G, LET_O, LET_N, LET_L, LET_P };

/* The extended keys, codes KC_ROW8 .. KC_ROW8 + 15 (NR 0xB0 bits 0..7, NR 0xB1 bits 0..7): the action without a
 * shift and its arg (Caps Shift makes the TEMPO and DIAL_CHANGE steps 10; BREAK and EDIT have their own
 * shifted actions). Tables, not a switch: zsdcc mis-handles that switch (warning 110). */
static const uint8_t ext_kind[16] = {
    ACT_DIAL_CHANGE, ACT_DIAL_CHANGE, ACT_DIAL_NEXT, ACT_DIAL_PREV,   /* RIGHT LEFT DOWN UP */
    ACT_SOUND, ACT_SOUND, ACT_TEMPO, ACT_TEMPO,                       /* full stop, comma, double quote, semicolon */
    ACT_NONE, ACT_NONE, ACT_VIS, ACT_NONE,                            /* EXTEND, CAPS LOCK, GRAPH, TRUE VIDEO */
    ACT_NONE, ACT_HOME, ACT_UNDO, ACT_CLEAR,                          /* INV VIDEO, BREAK, EDIT, DELETE */
};
static const int8_t ext_arg[16] = { 1, -1, 0, 0, 1, -1, 1, -1, 0, 0, 0, 0, 0, 0, 0, 0 };

act_t keys_action(uint8_t code, uint8_t cs, uint8_t ss)
{
    act_t a;
    uint8_t i;

    a.k = ACT_NONE;
    a.arg = 0;
    if (code & KC_REL)
        return a;
    if (code >= KC_ROW8) {            /* the extended keys (NR 0xB0/0xB1) */
        i = code - KC_ROW8;
        a.k = (act_kind_t)ext_kind[i];
        a.arg = ext_arg[i];
        if (cs && (a.k == ACT_TEMPO || a.k == ACT_DIAL_CHANGE))
            a.arg *= 10;
        else if (ss && a.k == ACT_HOME)
            a.k = ACT_MENU;
        else if (cs && a.k == ACT_UNDO)
            a.k = ACT_REDO;
        return a;
    }
    if (cs && ss)                     /* nothing in the table */
        return a;
    if (cs || ss) {
        if (ss && code >= KC_1 && code <= KC_4) {
            a.k = ACT_TRACK;
            a.arg = (int8_t)(code - KC_1);
            return a;
        }
        for (i = 0; i < N_LET; i++)
            if (code == let_code[i]) {
                a.k = (ss && i < N_LAYER) ? ACT_LAYER : ACT_PAGES;
                a.arg = (int8_t)let_char[i];
                break;
            }
        return a;
    }
    if (code == KC_1)
        a.k = ACT_OCT_DN;
    else if (code == KC_0)
        a.k = ACT_OCT_UP;
    else if (code == KC_SPACE)
        a.k = ACT_PLAY;
    else if (code == KC_ENTER)
        a.k = ACT_REC;
    return a;                         /* the piano keys: ACT_NONE, the ISR plays them */
}

act_t keys_feed(uint8_t code)
{
    uint8_t key = code & (uint8_t)~KC_REL, down = (code & KC_REL) ? 0 : 1;
    act_t a;

    if (key == KC_CS)
        keys_cs = down;
    else if (key == KC_SS)
        keys_ss = down;
    a = keys_action(code, keys_cs, keys_ss);   /* not return keys_action(..): zsdcc crashes on that */
    return a;
}

uint8_t keys_rep = KEYS_REP_NONE;
static uint8_t rep_cs;            /* Caps Shift at the press */
static uint16_t rep_due;          /* kbd_ticks of the next repeat */

/* The four arrows (NR 0xB0 bits 0..3) and the two tempo keys (bits 6 and 7) */
#define REPEATS(code) ((code) >= KC_ROW8 && ((code) <= KC_UP || (code) >= KC_QUOTE) && (code) <= KC_SEMI)

void keys_hold(uint8_t code, uint16_t now)
{
    if (code & KC_REL) {
        if ((uint8_t)(code & (uint8_t)~KC_REL) == keys_rep)
            keys_rep = KEYS_REP_NONE;
        return;
    }
    keys_rep = REPEATS(code) ? code : KEYS_REP_NONE;   /* any key-down replaces the key repeating */
    rep_cs = keys_cs;
    rep_due = now + KEYS_REP_FIRST;
}

act_t keys_repeat(uint16_t now, uint8_t held)
{
    act_t a;

    a.k = ACT_NONE;
    a.arg = 0;
    if (keys_rep == KEYS_REP_NONE)
        return a;
    if (!held) {                      /* its release code was dropped */
        keys_rep = KEYS_REP_NONE;
        return a;
    }
    if ((int16_t)(now - rep_due) < 0)
        return a;
    rep_due += KEYS_REP_EVERY;
    if ((int16_t)(now - rep_due) >= 0)
        rep_due = now + KEYS_REP_EVERY;   /* main code was late: no burst to catch up */
    a = keys_action(keys_rep, rep_cs, 0);
    return a;
}

uint8_t keys_ready(act_t a)
{
    switch (a.k) {
    case ACT_LAYER:
    case ACT_REC:
    case ACT_UNDO:
    case ACT_REDO:
    case ACT_CLEAR:
    case ACT_VIS:
    case ACT_MENU:
        return 0;
    case ACT_PAGES:                   /* GLO and PRESETS (T17) */
        return a.arg == LET_G || a.arg == LET_P;
    default:
        return 1;
    }
}

/* The drum pads: the lane of each key (kbd_map order: rows 0..7, bits 0..4), 0xFF none. 1234 / QWER / ASDF /
 * ZXCV are lanes 0..15; 5678 / TYUI / GHJK / BNM double lanes 0..14. */
static const uint8_t drum_lane[8 * 5] = {
    0xFF, 12, 13, 14, 15,             /* FEFE: CAPS Z X C V */
    8, 9, 10, 11, 8,                  /* FDFE: A S D F G */
    4, 5, 6, 7, 4,                    /* FBFE: Q W E R T */
    0, 1, 2, 3, 0,                    /* F7FE: 1 2 3 4 5 */
    0xFF, 0xFF, 3, 2, 1,              /* EFFE: 0 9 8 7 6 */
    0xFF, 0xFF, 7, 6, 5,              /* DFFE: P O I U Y */
    0xFF, 0xFF, 11, 10, 9,            /* BFFE: ENTER L K J H */
    0xFF, 0xFF, 14, 13, 12,           /* 7FFE: SPACE SYMBOL M N B */
};
static uint8_t drum_map[8 * 5];       /* the keymap: sl_lane_note of each lane (built on the first use) */

void keys_apply_track(uint8_t track)
{
    const uint8_t *map = kbd_map;
    uint8_t i, f, s;

    if (track == SLC_DRUMS) {
        if (drum_map[0] == 0)         /* CAPS SHIFT is never a pad: 0 means not built yet */
            for (i = 0; i < sizeof drum_map; i++)
                drum_map[i] = drum_lane[i] == 0xFF ? 0xFF : sl_lane_note[drum_lane[i]];
        map = drum_map;
    }
    /* kbd_keymap is two bytes, and the ISR reads it with the flags at each key down: with interrupts on it could
     * see one byte of the old pointer and one of the new, or the drum keymap without KBD_F_FIXED (T6 review).
     * So all three change with interrupts off. A CTC pulse inside the window is lost (pulse mode): a few
     * instructions, once per track change. */
    IRQ_OFF(s);
    f = kbd_flags & (uint8_t)~KBD_F_FIXED;
    kbd_flags = track == SLC_DRUMS ? f | KBD_F_FIXED : f;
    kbd_keymap = map;
    kbd_track = track;
    IRQ_BACK(s);
}

void keys_octave(int8_t dir)
{
    uint8_t b = kbd_base;

    if (kbd_track == SLC_DRUMS)
        return;
    if (dir > 0 && b + 12 <= KEYS_BASE_MAX)
        kbd_base = b + 12;
    else if (dir < 0 && b >= KEYS_BASE_MIN + 12)
        kbd_base = b - 12;
}
