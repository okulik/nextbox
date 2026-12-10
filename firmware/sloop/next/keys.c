/* SPDX-License-Identifier: GPL-3.0-only */
/* keys: see keys.h. No apostrophes in this file (z88dk pragma pre-pass). */
#include <stdint.h>
#include "kbd.h"
#include "../proto/sloop_cmd.h"
#include "keys.h"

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

/* The drum pads (keys.h keys_lane) */
#define DBL KEYS_DBL
const uint8_t keys_lane[8 * 5] = {
    0xFF, 12, 13, 14, 15,             /* FEFE: CAPS Z X C V */
    8, 9, 10, 11, 8 | DBL,            /* FDFE: A S D F G */
    4, 5, 6, 7, 4 | DBL,              /* FBFE: Q W E R T */
    0, 1, 2, 3, 0 | DBL,              /* F7FE: 1 2 3 4 5 */
    0xFF, 0xFF, 3 | DBL, 2 | DBL, 1 | DBL,     /* EFFE: 0 9 8 7 6 */
    0xFF, 0xFF, 7 | DBL, 6 | DBL, 5 | DBL,     /* DFFE: P O I U Y */
    0xFF, 0xFF, 11 | DBL, 10 | DBL, 9 | DBL,   /* BFFE: ENTER L K J H */
    0xFF, 0xFF, 14 | DBL, 13 | DBL, 12 | DBL,  /* 7FFE: SPACE SYMBOL M N B */
};

/* KL_TEXT: the character of each matrix key (kbd_map order: rows 0..7, bits 0..4), # none (CAPS SHIFT, ENTER,
 * SYMBOL SHIFT) */
static const char text_char[8 * 5 + 1] = "#ZXCVASDFGQWERT1234509876POIUY#LKJH #MNB";
#define CH_NONE  35               /* # */
#define CH_A     65
#define CH_MINUS 45
#define CH_UNDER 95
#define CH_DOT   46

uint8_t keys_lmode;

void keys_layer(uint8_t mode)
{
    keys_lmode = mode & (uint8_t)~KL_NOTES;
    if (keys_lmode == KL_NONE || (mode & KL_NOTES))
        kbd_flags |= KBD_F_NOTES;
    else
        kbd_flags &= (uint8_t)~KBD_F_NOTES;
}

/* A matrix key without a shift in a layer mode: a = its action (ACT_NONE: the table decides). The pad block is the
 * lanes of keys_lane without KEYS_DBL (0xFF has it too). */
static act_t layer_key(uint8_t code)
{
    act_t a;
    uint8_t key = code & (uint8_t)~KC_REL, i = (uint8_t)((key >> 3) * 5 + (key & 7)), lane, e;
    uint8_t up = code & KC_REL;

    a.k = ACT_NONE;
    a.arg = 0;
    if ((key & 7) > 4)
        return a;
    lane = keys_lane[i];
    if (keys_lmode == KL_PIANO) {
        e = kbd_map[i];
        if (e != 0xFF) {
            a.k = ACT_PIANO;
            a.arg = (int8_t)(((uint8_t)(kbd_base + e) & 0x7F) | up);
        }
    } else if (!(lane & DBL)) {
        a.k = ACT_TILE;
        a.arg = (int8_t)(lane | up);
    } else if (lane != 0xFF && keys_lmode == KL_PADS) {
        a.k = ACT_DOUBLE;
        a.arg = (int8_t)((lane & 15) | up);
    } else if (!up && keys_lmode == KL_TILES && (key == KC_5 || (key >= KC_8 && key <= KC_6))) {
        a.k = ACT_PAGE;                   /* 5 6 7 8: KC_5, then KC_6 KC_7 KC_8 count down in their row */
        a.arg = key == KC_5 ? 0 : (int8_t)(KC_6 + 1 - key);
    }
    return a;
}

/* KL_TEXT (keys.h): the character a key down types, with the shifts as keys_action has them; 0 none */
static uint8_t text_of(uint8_t code, uint8_t cs, uint8_t ss)
{
    uint8_t c;

    if (code == KC_DOT)
        return CH_DOT;
    if ((code & KC_REL) || (code & 7) > 4)
        return 0;
    if (ss)                           /* S+J, S+0 (both shifts: nothing) */
        return cs ? 0 : code == KC_J ? CH_MINUS : code == KC_0 ? CH_UNDER : 0;
    c = (uint8_t)text_char[(code >> 3) * 5 + (code & 7)];
    if (c == CH_NONE || (cs && c < CH_A))   /* C+ a letter is the letter; C+ a digit or SPACE nothing */
        return 0;
    return c;
}

act_t keys_action(uint8_t code, uint8_t cs, uint8_t ss)
{
    act_t a;
    uint8_t i;

    a.k = ACT_NONE;
    a.arg = 0;
    i = code & (uint8_t)~KC_REL;
    if (keys_lmode >= KL_TEXT && (i < KC_ROW8 || (i == KC_DOT && keys_lmode == KL_TEXT))) {   /* the text, the list */
        if (code == KC_ENTER && !(cs | ss))
            a.k = ACT_REC;
        else if (keys_lmode == KL_TEXT && (i = text_of(code, cs, ss)) != 0) {
            a.k = ACT_CHAR;
            a.arg = (int8_t)i;
        }
        return a;
    }
    if (keys_lmode && (code & (uint8_t)~KC_REL) < KC_ROW8 && ((code & KC_REL) || !(cs || ss))) {
        a = layer_key(code);
        if (a.k != ACT_NONE)
            return a;
    }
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
    case ACT_VIS:
    case ACT_MENU:
        return 0;
    case ACT_PAGES:                   /* GLO and PRESETS (T17), SEQ NOTES (plan 3 T14), DRUMS on the drum track (T15), */
        return a.arg == LET_G || a.arg == LET_P || a.arg == LET_S || a.arg == LET_O ||   /* SONG or SAVE (plan 4) */
               (a.arg == LET_E && kbd_track == SLC_DRUMS);
    default:
        return 1;                     /* every layer: S, E, O, and F, A, K, G (plan 5a T6) */
    }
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
