/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of keys.c: the key map of spec 10.3, row by row, the keyboard context of each track and screen (the
 * piano, the pads, the tiles: lmap) and the flags byte of the key events (keys_flags), against the keyboard
 * variables of kbd.h defined here as the ISR would see them, and an event ring that logs what keys_flags pushes. */
#include <stdint.h>
#include <string.h>
#include "t.h"
#include "kbd.h"
#include "evring.h"
#include "../../../platform/proto/nbnx.h"
#include "../../proto/sloop_cmd.h"
#include "../keys.h"
#include "../cards.h"

/* What kbd.asm owns on the Next */
uint8_t kbd_track, kbd_base = 48, kbd_flags = KBD_F_NOTES | KBD_F_CLICK, kbd_ev_d2 = KBD_VEL;
volatile uint8_t kbd_st[2 * KBD_ROWS];
volatile uint16_t kbd_ticks;
/* What cards.c owns */
uint8_t app_screen;

/* The event ring (evring.c on the Next): the events keys_flags pushed */
static uint8_t ev[16][4];
static int n_ev;

uint8_t evr_push(uint8_t status, uint8_t d1, uint8_t d2, uint8_t tick)
{
    if (n_ev < 16) {
        ev[n_ev][0] = status;
        ev[n_ev][1] = d1;
        ev[n_ev][2] = d2;
        ev[n_ev][3] = tick;
        n_ev++;
    }
    return 1;
}
const uint8_t kbd_map[8 * 5] = {
    0xFF, 0, 2, 4, 5,  0xFF, 1, 3, 0xFF, 6,  12, 14, 16, 17, 19,  0xFF, 13, 15, 0xFF, 18,
    0xFF, 0xFF, 0xFF, 22, 20,  0xFF, 0xFF, 0xFF, 23, 21,  0xFF, 0xFF, 0xFF, 10, 8,  0xFF, 0xFF, 11, 9, 7,
};
const uint8_t *kbd_keymap = kbd_map;

static int is(act_t a, act_kind_t k, int arg)
{
    return a.k == k && a.arg == arg;
}

/* One assertion (at least) per row of the table in spec 10.3, in its order */
static void test_table(void)
{
    /* the piano keys: the ISR plays them, no action */
    static const uint8_t piano[] = { KC_Z, KC_S, KC_X, KC_D, KC_C, KC_V, KC_G, KC_B, KC_H, KC_N, KC_J, KC_M,
                                     KC_Q, KC_2, KC_W, KC_3, KC_E, KC_R, KC_5, KC_T, KC_6, KC_Y, KC_7, KC_U };
    for (unsigned i = 0; i < sizeof piano; i++)
        CHECK(is(keys_action(piano[i], 0, 0), ACT_NONE, 0));
    /* 1 / 0 */
    CHECK(is(keys_action(KC_1, 0, 0), ACT_OCT_DN, 0));
    CHECK(is(keys_action(KC_0, 0, 0), ACT_OCT_UP, 0));
    /* Space, Enter */
    CHECK(is(keys_action(KC_SPACE, 0, 0), ACT_PLAY, 0));
    CHECK(is(keys_action(KC_ENTER, 0, 0), ACT_REC, 0));
    /* S+1 .. S+4 */
    CHECK(is(keys_action(KC_1, 0, 1), ACT_TRACK, 0));
    CHECK(is(keys_action(KC_2, 0, 1), ACT_TRACK, 1));
    CHECK(is(keys_action(KC_3, 0, 1), ACT_TRACK, 2));
    CHECK(is(keys_action(KC_4, 0, 1), ACT_TRACK, 3));
    CHECK(is(keys_action(KC_5, 0, 1), ACT_NONE, 0));
    /* , / . */
    CHECK(is(keys_action(KC_COMMA, 0, 0), ACT_SOUND, -1));
    CHECK(is(keys_action(KC_DOT, 0, 0), ACT_SOUND, 1));
    /* ; / " (C+: big steps) */
    CHECK(is(keys_action(KC_SEMI, 0, 0), ACT_TEMPO, -1));
    CHECK(is(keys_action(KC_QUOTE, 0, 0), ACT_TEMPO, 1));
    CHECK(is(keys_action(KC_SEMI, 1, 0), ACT_TEMPO, -10));
    CHECK(is(keys_action(KC_QUOTE, 1, 0), ACT_TEMPO, 10));
    /* up / down */
    CHECK(is(keys_action(KC_UP, 0, 0), ACT_DIAL_PREV, 0));
    CHECK(is(keys_action(KC_DOWN, 0, 0), ACT_DIAL_NEXT, 0));
    /* left / right, with C+ in big steps */
    CHECK(is(keys_action(KC_LEFT, 0, 0), ACT_DIAL_CHANGE, -1));
    CHECK(is(keys_action(KC_RIGHT, 0, 0), ACT_DIAL_CHANGE, 1));
    CHECK(is(keys_action(KC_LEFT, 1, 0), ACT_DIAL_CHANGE, -10));
    CHECK(is(keys_action(KC_RIGHT, 1, 0), ACT_DIAL_CHANGE, 10));
    /* S+F, S+E, S+A, S+S, S+K, S+G, S+O: the layers */
    CHECK(is(keys_action(KC_F, 0, 1), ACT_LAYER, LET_F));
    CHECK(is(keys_action(KC_E, 0, 1), ACT_LAYER, LET_E));
    CHECK(is(keys_action(KC_A, 0, 1), ACT_LAYER, LET_A));
    CHECK(is(keys_action(KC_S, 0, 1), ACT_LAYER, LET_S));
    CHECK(is(keys_action(KC_K, 0, 1), ACT_LAYER, LET_K));
    CHECK(is(keys_action(KC_G, 0, 1), ACT_LAYER, LET_G));
    CHECK(is(keys_action(KC_O, 0, 1), ACT_LAYER, LET_O));
    /* C+ the same letters; S+ or C+ N, L, P: the pages */
    CHECK(is(keys_action(KC_F, 1, 0), ACT_PAGES, LET_F));
    CHECK(is(keys_action(KC_E, 1, 0), ACT_PAGES, LET_E));
    CHECK(is(keys_action(KC_A, 1, 0), ACT_PAGES, LET_A));
    CHECK(is(keys_action(KC_S, 1, 0), ACT_PAGES, LET_S));
    CHECK(is(keys_action(KC_K, 1, 0), ACT_PAGES, LET_K));
    CHECK(is(keys_action(KC_G, 1, 0), ACT_PAGES, LET_G));
    CHECK(is(keys_action(KC_O, 1, 0), ACT_PAGES, LET_O));
    CHECK(is(keys_action(KC_N, 0, 1), ACT_PAGES, LET_N));
    CHECK(is(keys_action(KC_L, 0, 1), ACT_PAGES, LET_L));
    CHECK(is(keys_action(KC_P, 0, 1), ACT_PAGES, LET_P));
    CHECK(is(keys_action(KC_N, 1, 0), ACT_PAGES, LET_N));
    CHECK(is(keys_action(KC_L, 1, 0), ACT_PAGES, LET_L));
    CHECK(is(keys_action(KC_P, 1, 0), ACT_PAGES, LET_P));
    /* BREAK, S+BREAK */
    CHECK(is(keys_action(KC_BREAK, 0, 0), ACT_HOME, 0));
    CHECK(is(keys_action(KC_BREAK, 0, 1), ACT_MENU, 0));
    /* EDIT / C+EDIT */
    CHECK(is(keys_action(KC_EDIT, 0, 0), ACT_UNDO, 0));
    CHECK(is(keys_action(KC_EDIT, 1, 0), ACT_REDO, 0));
    /* DELETE, GRAPH */
    CHECK(is(keys_action(KC_DELETE, 0, 0), ACT_CLEAR, 0));
    CHECK(is(keys_action(KC_GRAPH, 0, 0), ACT_VIS, 0));
}

static void test_shift_letters_not_confused(void)
{
    /* with NR 0x68 bit 4 set, the extended keys are their own codes; S+O, S+P, S+N are letters */
    CHECK(is(keys_action(KC_O, 0, 1), ACT_LAYER, LET_O));
    CHECK(!is(keys_action(KC_O, 0, 1), ACT_TEMPO, -1));
    CHECK(is(keys_action(KC_P, 0, 1), ACT_PAGES, LET_P));
    CHECK(!is(keys_action(KC_P, 0, 1), ACT_TEMPO, 1));
    CHECK(is(keys_action(KC_N, 0, 1), ACT_PAGES, LET_N));
    CHECK(!is(keys_action(KC_N, 0, 1), ACT_SOUND, -1));
    /* C+5 .. C+8 are not the arrows (nor anything else); C+0 is not DELETE */
    CHECK(is(keys_action(KC_5, 1, 0), ACT_NONE, 0));
    CHECK(is(keys_action(KC_6, 1, 0), ACT_NONE, 0));
    CHECK(is(keys_action(KC_7, 1, 0), ACT_NONE, 0));
    CHECK(is(keys_action(KC_8, 1, 0), ACT_NONE, 0));
    CHECK(is(keys_action(KC_0, 1, 0), ACT_NONE, 0));
    /* C+EDIT is not EDIT, C+1 is not a track or the octave */
    CHECK(!is(keys_action(KC_EDIT, 1, 0), ACT_UNDO, 0));
    CHECK(is(keys_action(KC_1, 1, 0), ACT_NONE, 0));
    /* a shift turns 1, 0, Space, Enter off; both shifts give nothing on the matrix */
    CHECK(is(keys_action(KC_0, 0, 1), ACT_NONE, 0));
    CHECK(is(keys_action(KC_SPACE, 1, 0), ACT_NONE, 0));
    CHECK(is(keys_action(KC_ENTER, 0, 1), ACT_NONE, 0));
    CHECK(is(keys_action(KC_G, 1, 1), ACT_NONE, 0));
    CHECK(is(keys_action(KC_2, 1, 1), ACT_NONE, 0));
    /* shift keys, other extended keys and releases do nothing */
    CHECK(is(keys_action(KC_CS, 1, 0), ACT_NONE, 0));
    CHECK(is(keys_action(KC_SS, 0, 1), ACT_NONE, 0));
    CHECK(is(keys_action(KC_EXTEND, 0, 0), ACT_NONE, 0));
    CHECK(is(keys_action(KC_CAPSLOCK, 0, 0), ACT_NONE, 0));
    CHECK(is(keys_action(KC_TRUEVID, 0, 0), ACT_NONE, 0));
    CHECK(is(keys_action(KC_INVVID, 0, 0), ACT_NONE, 0));
    CHECK(is(keys_action(KC_SPACE | KC_REL, 0, 0), ACT_NONE, 0));
    CHECK(is(keys_action(KC_RIGHT | KC_REL, 0, 0), ACT_NONE, 0));
}

static act_t act(act_kind_t k, int arg)
{
    act_t a;

    a.k = k;
    a.arg = (int8_t)arg;
    return a;
}

static void test_not_yet(void)
{
    CHECK(keys_ready(act(ACT_LAYER, LET_S)) == 1);   /* S+S: the SEQ layer since plan 3 T13 */
    CHECK(keys_ready(act(ACT_LAYER, LET_E)) == 1);   /* S+E: the ERASE layer since plan 3 T16 */
    CHECK(keys_ready(act(ACT_LAYER, LET_O)) == 1);   /* S+O: the SAVE layer since plan 4 T9 */
    CHECK(keys_ready(act(ACT_SOUND, 1)) == 1);
    CHECK(keys_ready(act(ACT_REC, 0)) == 1);    /* ENTER: SLC_REC since plan 3 T12 */
    CHECK(keys_ready(act(ACT_UNDO, 0)) == 1);   /* EDIT, C+EDIT and DELETE since plan 3 T11 */
    CHECK(keys_ready(act(ACT_REDO, 0)) == 1);
    CHECK(keys_ready(act(ACT_CLEAR, 0)) == 1);
    CHECK(keys_ready(act(ACT_VIS, 0)) == 0);
    CHECK(keys_ready(act(ACT_PLAY, 0)) == 1);
    CHECK(keys_ready(act(ACT_OCT_DN, 0)) == 1);
    CHECK(keys_ready(act(ACT_OCT_UP, 0)) == 1);
    CHECK(keys_ready(act(ACT_TRACK, 2)) == 1);
    CHECK(keys_ready(act(ACT_TEMPO, -10)) == 1);
    CHECK(keys_ready(act(ACT_DIAL_PREV, 0)) == 1);
    CHECK(keys_ready(act(ACT_DIAL_NEXT, 0)) == 1);
    CHECK(keys_ready(act(ACT_DIAL_CHANGE, 1)) == 1);
    CHECK(keys_ready(act(ACT_HOME, 0)) == 1);
}

/* The pages: C+G (GLO) and C+P / S+P (PRESETS) are ready since T17, C+S (SEQ NOTES) on a synth track since plan 3
 * T14, C+S and C+E on the drum track (DRUMS) since T15, C+O (SONG or SAVE pages) since plan 4 T9, every other letter
 * since plan 5b T5 (test_page_keys_ready) */
static void test_pages_ready(void)
{
    CHECK(keys_ready(keys_action(KC_G, 1, 0)) == 1);
    CHECK(keys_ready(keys_action(KC_O, 1, 0)) == 1);
    CHECK(keys_ready(keys_action(KC_P, 1, 0)) == 1);
    CHECK(keys_ready(keys_action(KC_P, 0, 1)) == 1);
    CHECK(keys_ready(keys_action(KC_G, 0, 1)) == 1);   /* S+G: the MIX layer since plan 5a T6 */
    kbd_track = 3;
    CHECK(keys_ready(keys_action(KC_S, 1, 0)) == 1);
    CHECK(keys_ready(keys_action(KC_E, 1, 0)) == 1);
    kbd_track = 0;
}

/* The page screens of plan 5b T5 (spec 10.20): C+N, S+N (ENV), C+L, S+L (LFO), C+F (FX), C+K (SEL), C+E on a synth
 * track (EDIT), C+A (ARP), C+G (GLO); on the drum track main says DRUM TRACK for N, L, K and A (the key is ready) */
static void test_page_keys_ready(void)
{
    static const uint8_t cs[] = { KC_N, KC_L, KC_F, KC_K, KC_E, KC_A, KC_G };
    static const uint8_t let[] = { LET_N, LET_L, LET_F, LET_K, LET_E, LET_A, LET_G };
    unsigned i;
    uint8_t k;

    for (k = 0; k < 4; k++) {
        kbd_track = k;
        for (i = 0; i < sizeof cs; i++) {
            CHECK(is(keys_action(cs[i], 1, 0), ACT_PAGES, let[i]));
            CHECK(keys_ready(keys_action(cs[i], 1, 0)) == 1);
        }
        CHECK(is(keys_action(KC_N, 0, 1), ACT_PAGES, LET_N) && keys_ready(keys_action(KC_N, 0, 1)) == 1);
        CHECK(is(keys_action(KC_L, 0, 1), ACT_PAGES, LET_L) && keys_ready(keys_action(KC_L, 0, 1)) == 1);
    }
    kbd_track = 0;
}

/* S+BREAK: HOME (the settings menu, plan 5b T5 its screen, T6 its rows); GRAPH (the visualiser) is still to come */
static void test_menu_key_ready(void)
{
    CHECK(is(keys_action(KC_BREAK, 0, 1), ACT_MENU, 0));
    CHECK(keys_ready(keys_action(KC_BREAK, 0, 1)) == 1);
    CHECK(keys_ready(act(ACT_MENU, 0)) == 1);
    CHECK(keys_ready(act(ACT_VIS, 0)) == 0);
}

/* The note the ISR would play for a key code (kbd.asm key_down), or -1 */
static int note_of(uint8_t code)
{
    uint8_t e = kbd_keymap[(code >> 3) * 5 + (code & 7)];

    if (e == 0xFF)
        return -1;
    return (kbd_flags & KBD_F_FIXED) ? e : (uint8_t)(kbd_base + e) & 0x7F;
}

/* ported from drums.c:132 key_of_lane: the white key of lane l */
static int key_of_lane(int l)
{
    static const int K[7] = { 0, 2, 4, 6, 7, 9, 11 };

    return (l / 7) * 12 + K[l % 7];
}

static const uint8_t PADS[16] = { KC_1, KC_2, KC_3, KC_4, KC_Q, KC_W, KC_E, KC_R,
                                  KC_A, KC_S, KC_D, KC_F, KC_Z, KC_X, KC_C, KC_V };
static const uint8_t DBLS[15] = { KC_5, KC_6, KC_7, KC_8, KC_T, KC_Y, KC_U, KC_I,
                                  KC_G, KC_H, KC_J, KC_K, KC_B, KC_N, KC_M };

/* The drum track: the pads send SLOOP key numbers (key_of_lane | SLK_KEY), the doubles the same */
static void test_drum_map(void)
{
    int n15 = 0;

    app_screen = SCREEN_TRACKS;
    keys_apply_track(3);
    CHECK(kbd_track == 3);
    CHECK(kbd_flags & KBD_F_FIXED);
    CHECK(kbd_flags & KBD_F_NOTES);                    /* the other flags are kept */
    CHECK(kbd_flags & KBD_F_CLICK);
    CHECK(kbd_keymap == lmap);
    for (int i = 0; i < 16; i++)
        CHECK(note_of(PADS[i]) == (key_of_lane(i) | SLK_KEY));
    for (int i = 0; i < 15; i++)
        CHECK(note_of(DBLS[i]) == (key_of_lane(i) | SLK_KEY));
    for (uint8_t c = 0; c < 0x40; c++)
        if ((c & 7) < 5 && note_of(c) == (key_of_lane(15) | SLK_KEY))
            n15++;
    CHECK(n15 == 1 && note_of(KC_V) == (26 | SLK_KEY));
    CHECK(note_of(KC_1) == SLK_KEY && note_of(KC_Q) == (7 | SLK_KEY) && note_of(KC_A) == (14 | SLK_KEY));
    /* the rest of the keyboard plays nothing */
    CHECK(note_of(KC_CS) == -1 && note_of(KC_SS) == -1 && note_of(KC_9) == -1 && note_of(KC_0) == -1);
    CHECK(note_of(KC_O) == -1 && note_of(KC_P) == -1 && note_of(KC_L) == -1);
    CHECK(note_of(KC_ENTER) == -1 && note_of(KC_SPACE) == -1);

    /* back to the piano */
    keys_apply_track(1);
    CHECK(kbd_track == 1);
    CHECK(kbd_keymap == kbd_map);
    CHECK(!(kbd_flags & KBD_F_FIXED));
    CHECK(kbd_flags & KBD_F_NOTES);
    kbd_base = 48;
    CHECK(note_of(KC_Z) == 48 && note_of(KC_Q) == 60);   /* spec 10.3: Z = C3, Q = C4 */
    keys_apply_track(0);
    CHECK(kbd_track == 0 && kbd_keymap == kbd_map);
}

static void test_octave(void)
{
    keys_apply_track(0);
    kbd_base = 48;
    keys_octave(1);
    CHECK(kbd_base == 60);
    keys_octave(1);
    keys_octave(1);
    CHECK(kbd_base == 84);
    keys_octave(1);
    CHECK(kbd_base == 84);                             /* the top */
    for (int i = 0; i < 6; i++)
        keys_octave(-1);
    CHECK(kbd_base == 24);                             /* the bottom */
    keys_octave(1);
    CHECK(kbd_base == 36);
    keys_apply_track(3);                               /* the octave keys do nothing on the drum track */
    keys_octave(1);
    CHECK(kbd_base == 36);
    keys_octave(-1);
    CHECK(kbd_base == 36);
    keys_apply_track(2);
    keys_octave(-1);
    CHECK(kbd_base == 24);
    keys_apply_track(0);
    kbd_base = 48;
}

/* keys_feed takes the shifts from the codes in order, not from what is held when main code pops them */
static void test_feed_shifts(void)
{
    keys_cs = keys_ss = 0;
    CHECK(is(keys_feed(KC_SS), ACT_NONE, 0));
    CHECK(keys_ss == 1);
    CHECK(is(keys_feed(KC_3), ACT_TRACK, 2));
    CHECK(is(keys_feed(KC_3 | KC_REL), ACT_NONE, 0));
    CHECK(is(keys_feed(KC_SS | KC_REL), ACT_NONE, 0));
    CHECK(keys_ss == 0);
    CHECK(is(keys_feed(KC_1), ACT_OCT_DN, 0));
    CHECK(is(keys_feed(KC_CS), ACT_NONE, 0));
    CHECK(keys_cs == 1);
    CHECK(is(keys_feed(KC_RIGHT), ACT_DIAL_CHANGE, 10));
    CHECK(is(keys_feed(KC_CS | KC_REL), ACT_NONE, 0));
    CHECK(keys_cs == 0);
    CHECK(is(keys_feed(KC_RIGHT), ACT_DIAL_CHANGE, 1));
}

/* A press and its UI code through keys_feed and keys_hold, as main code does */
static act_t press(uint8_t code, uint16_t now)
{
    act_t a = keys_feed(code);

    keys_hold(code, now);
    return a;
}

/* Auto-repeat (owner O2): 400 ms, then every 80 ms, until the release or another key-down */
static void test_repeat(void)
{
    uint16_t t;
    int n;

    keys_cs = keys_ss = 0;
    keys_rep = KEYS_REP_NONE;
    CHECK(is(keys_repeat(0, 1), ACT_NONE, 0));               /* nothing held */
    /* RIGHT: the press acts once, nothing before 400 ms, a repeat at 400, then every 80 */
    CHECK(is(press(KC_RIGHT, 1000), ACT_DIAL_CHANGE, 1));
    CHECK(keys_rep == KC_RIGHT);
    for (t = 1000; t < 1400; t += 20)
        CHECK(is(keys_repeat(t, 1), ACT_NONE, 0));
    CHECK(is(keys_repeat(1399, 1), ACT_NONE, 0));
    CHECK(is(keys_repeat(1400, 1), ACT_DIAL_CHANGE, 1));
    CHECK(is(keys_repeat(1400, 1), ACT_NONE, 0));            /* once per due time */
    CHECK(is(keys_repeat(1479, 1), ACT_NONE, 0));
    CHECK(is(keys_repeat(1480, 1), ACT_DIAL_CHANGE, 1));
    CHECK(is(keys_repeat(1560, 1), ACT_DIAL_CHANGE, 1));
    /* a frame every 20 ms for one more second: one repeat every 4 frames */
    for (n = 0, t = 1580; t < 2580; t += 20)
        n += keys_repeat(t, 1).k == ACT_DIAL_CHANGE;
    CHECK(n == 12);
    /* the release stops it */
    CHECK(is(press(KC_RIGHT | KC_REL, 2580), ACT_NONE, 0));
    CHECK(keys_rep == KEYS_REP_NONE);
    CHECK(is(keys_repeat(2640, 1), ACT_NONE, 0) && is(keys_repeat(5000, 1), ACT_NONE, 0));

    /* C+LEFT repeats -10, even after Caps Shift goes up */
    press(KC_CS, 0);
    CHECK(is(press(KC_LEFT, 10), ACT_DIAL_CHANGE, -10));
    press(KC_CS | KC_REL, 100);
    CHECK(keys_rep == KC_LEFT);                               /* a release of another key: still repeating */
    CHECK(is(keys_repeat(410, 1), ACT_DIAL_CHANGE, -10));
    CHECK(is(keys_repeat(490, 1), ACT_DIAL_CHANGE, -10));
    press(KC_LEFT | KC_REL, 500);

    /* another key-down replaces it: DOWN then double quote, each from its own press */
    CHECK(is(press(KC_DOWN, 0), ACT_DIAL_NEXT, 0));
    CHECK(is(keys_repeat(400, 1), ACT_DIAL_NEXT, 0));
    CHECK(is(press(KC_QUOTE, 450), ACT_TEMPO, 1));
    CHECK(keys_rep == KC_QUOTE);
    CHECK(is(keys_repeat(480, 1), ACT_NONE, 0));             /* the DOWN timing is gone */
    CHECK(is(keys_repeat(849, 1), ACT_NONE, 0));
    CHECK(is(keys_repeat(850, 1), ACT_TEMPO, 1));
    press(KC_DOWN | KC_REL, 860);                             /* the release of the replaced key: no matter */
    CHECK(is(keys_repeat(930, 1), ACT_TEMPO, 1));
    /* a key-down that does not repeat (a piano key) stops it too */
    press(KC_Z, 940);
    CHECK(keys_rep == KEYS_REP_NONE && is(keys_repeat(1010, 1), ACT_NONE, 0));
    press(KC_Z | KC_REL, 1000);
    press(KC_QUOTE | KC_REL, 1000);

    /* UP and semicolon repeat too, across the wrap of kbd_ticks */
    CHECK(is(press(KC_UP, 65500), ACT_DIAL_PREV, 0));
    CHECK(is(keys_repeat(65535, 1), ACT_NONE, 0));
    CHECK(is(keys_repeat((uint16_t)(65500 + 400), 1), ACT_DIAL_PREV, 0));
    press(KC_UP | KC_REL, 0);
    press(KC_CS, 0);
    CHECK(is(press(KC_SEMI, 0), ACT_TEMPO, -10));
    CHECK(is(keys_repeat(400, 1), ACT_TEMPO, -10));
    press(KC_SEMI | KC_REL, 420);
    press(KC_CS | KC_REL, 420);

    /* a dropped release: kbd_held no longer shows the key, so it stops */
    press(KC_RIGHT, 0);
    CHECK(is(keys_repeat(400, 1), ACT_DIAL_CHANGE, 1));
    CHECK(is(keys_repeat(480, 0), ACT_NONE, 0) && keys_rep == KEYS_REP_NONE);
    CHECK(is(keys_repeat(560, 1), ACT_NONE, 0));

    /* main code late (a long frame): one repeat, then 80 ms on from it, no burst */
    press(KC_RIGHT, 0);
    CHECK(is(keys_repeat(700, 1), ACT_DIAL_CHANGE, 1));
    CHECK(is(keys_repeat(720, 1), ACT_NONE, 0));
    CHECK(is(keys_repeat(780, 1), ACT_DIAL_CHANGE, 1));
    press(KC_RIGHT | KC_REL, 800);

    /* no repeat for the keys that do not repeat */
    {
        static const uint8_t no[] = { KC_COMMA, KC_DOT, KC_SPACE, KC_ENTER, KC_BREAK, KC_EDIT, KC_DELETE,
                                      KC_GRAPH, KC_1, KC_0, KC_Z, KC_Q, KC_CS, KC_SS };
        unsigned i;

        for (i = 0; i < sizeof no; i++) {
            press(no[i], 0);
            CHECK(keys_rep == KEYS_REP_NONE);
            CHECK(is(keys_repeat(400, 1), ACT_NONE, 0) && is(keys_repeat(2000, 1), ACT_NONE, 0));
            press(no[i] | KC_REL, 2000);
        }
        /* nor C+G (the GLO pages), S+1 (a track) */
        press(KC_CS, 0);
        CHECK(is(press(KC_G, 0), ACT_PAGES, LET_G) && keys_rep == KEYS_REP_NONE);
        press(KC_G | KC_REL, 10);
        press(KC_CS | KC_REL, 10);
        press(KC_SS, 0);
        CHECK(is(press(KC_1, 0), ACT_TRACK, 0) && keys_rep == KEYS_REP_NONE);
        CHECK(is(keys_repeat(400, 1), ACT_NONE, 0));
        press(KC_1 | KC_REL, 10);
        press(KC_SS | KC_REL, 10);
    }
}

/* ---- the layer keys (keys_layer) ---- */

static int is_u(act_t a, act_kind_t k, unsigned arg)
{
    return a.k == k && (uint8_t)a.arg == arg;
}

static void test_layer_tiles(void)
{
    static const uint8_t block[16] = { KC_1, KC_2, KC_3, KC_4, KC_Q, KC_W, KC_E, KC_R,
                                       KC_A, KC_S, KC_D, KC_F, KC_Z, KC_X, KC_C, KC_V };
    unsigned i;

    keys_apply_track(0);
    kbd_flags = KBD_F_NOTES | KBD_F_CLICK;
    keys_layer(KL_TILES);
    CHECK(!(kbd_flags & KBD_F_NOTES));                 /* in a layer the notes stop */
    CHECK(kbd_flags & KBD_F_CLICK);
    CHECK(is_u(keys_action(KC_Q, 0, 0), ACT_TILE, 4));
    CHECK(is_u(keys_action(KC_Q | KC_REL, 0, 0), ACT_TILE, 0x84));
    CHECK(is_u(keys_feed(KC_Q), ACT_TILE, 4));
    CHECK(is_u(keys_feed(KC_Q | KC_REL), ACT_TILE, 0x84));
    for (i = 0; i < 16; i++) {
        CHECK(is_u(keys_action(block[i], 0, 0), ACT_TILE, i));
        CHECK(is_u(keys_action(block[i] | KC_REL, 0, 0), ACT_TILE, 0x80 | i));
    }
    CHECK(is_u(keys_action(KC_5, 0, 0), ACT_PAGE, 0));
    CHECK(is_u(keys_action(KC_6, 0, 0), ACT_PAGE, 1));
    CHECK(is_u(keys_action(KC_7, 0, 0), ACT_PAGE, 2));
    CHECK(is_u(keys_action(KC_8, 0, 0), ACT_PAGE, 3));
    CHECK(is(keys_action(KC_6 | KC_REL, 0, 0), ACT_NONE, 0));
    CHECK(is(keys_action(KC_T, 0, 0), ACT_NONE, 0));   /* the rest of the block on the right: nothing */
    CHECK(is(keys_action(KC_B, 0, 0), ACT_NONE, 0));
    /* the keys that are not tiles keep their meaning; the shifted keys too (S+1 a track, S+S the layer) */
    CHECK(is(keys_action(KC_0, 0, 0), ACT_OCT_UP, 0));
    CHECK(is(keys_action(KC_SPACE, 0, 0), ACT_PLAY, 0));
    CHECK(is(keys_action(KC_ENTER, 0, 0), ACT_REC, 0));
    CHECK(is(keys_action(KC_1, 0, 1), ACT_TRACK, 0));
    CHECK(is(keys_action(KC_S, 0, 1), ACT_LAYER, LET_S));
    CHECK(is(keys_action(KC_EDIT, 0, 0), ACT_UNDO, 0));
    /* back: the keys as before, the notes on */
    keys_layer(KL_NONE);
    CHECK(kbd_flags & KBD_F_NOTES);
    CHECK(is(keys_action(KC_Q, 0, 0), ACT_NONE, 0));
    CHECK(is(keys_action(KC_Q | KC_REL, 0, 0), ACT_NONE, 0));
    CHECK(is(keys_action(KC_1, 0, 0), ACT_OCT_DN, 0));
}

static void test_layer_piano_note(void)
{
    keys_apply_track(0);
    kbd_base = 48;                                     /* octave 0 */
    keys_layer(KL_PIANO);
    CHECK(!(kbd_flags & KBD_F_NOTES));
    CHECK(is_u(keys_action(KC_Z, 0, 0), ACT_PIANO, 48));
    CHECK(is_u(keys_action(KC_Q, 0, 0), ACT_PIANO, 60));
    CHECK(is_u(keys_action(KC_S, 0, 0), ACT_PIANO, 49));
    CHECK(is_u(keys_action(KC_U, 0, 0), ACT_PIANO, 71));
    CHECK(is_u(keys_action(KC_Z | KC_REL, 0, 0), ACT_PIANO, 0x80 | 48));
    CHECK(is(keys_action(KC_1, 0, 0), ACT_OCT_DN, 0)); /* 1 and 0 still change octave */
    CHECK(is(keys_action(KC_0, 0, 0), ACT_OCT_UP, 0));
    CHECK(is(keys_action(KC_A, 0, 0), ACT_NONE, 0));   /* not a piano key */
    keys_octave(1);
    CHECK(is_u(keys_action(KC_Z, 0, 0), ACT_PIANO, 60));
    kbd_base = 48;
    keys_layer(KL_NONE);
    CHECK(is(keys_action(KC_Z, 0, 0), ACT_NONE, 0));
}

static void test_pads_double(void)
{
    keys_apply_track(3);
    keys_layer(KL_PADS);
    CHECK(!(kbd_flags & KBD_F_NOTES));
    CHECK(kbd_flags & KBD_F_FIXED);
    CHECK(is_u(keys_action(KC_T, 0, 0), ACT_DOUBLE, 4)); /* T doubles lane 4 (Q) */
    CHECK(is_u(keys_action(KC_5, 0, 0), ACT_DOUBLE, 0));
    CHECK(is_u(keys_action(KC_M, 0, 0), ACT_DOUBLE, 14));
    CHECK(is_u(keys_action(KC_T | KC_REL, 0, 0), ACT_DOUBLE, 0x84));
    CHECK(is_u(keys_action(KC_Q, 0, 0), ACT_TILE, 4));   /* the pads are the tiles */
    CHECK(is_u(keys_action(KC_V, 0, 0), ACT_TILE, 15));
    CHECK(is(keys_action(KC_P, 0, 0), ACT_NONE, 0));
    /* DRUMS KIT and SOUND: the pads play too */
    keys_layer(KL_PADS | KL_NOTES);
    CHECK(kbd_flags & KBD_F_NOTES);
    CHECK(is_u(keys_action(KC_W, 0, 0), ACT_TILE, 5));
    keys_layer(KL_NONE);
    CHECK(kbd_flags & KBD_F_NOTES);
    CHECK(is(keys_action(KC_T, 0, 0), ACT_NONE, 0));
    keys_apply_track(0);
}

/* KL_TEXT (SAVE AS, spec 10.17): the letters type as capitals, with Caps Shift or not */
static void test_text_letters_capital(void)
{
    static const uint8_t code[26] = { KC_A, KC_B, KC_C, KC_D, KC_E, KC_F, KC_G, KC_H, KC_I, KC_J, KC_K, KC_L, KC_M,
                                      KC_N, KC_O, KC_P, KC_Q, KC_R, KC_S, KC_T, KC_U, KC_V, KC_W, KC_X, KC_Y, KC_Z };
    unsigned i;

    keys_layer(KL_TEXT);
    CHECK(keys_lmode == KL_TEXT);
    CHECK(is(keys_action(KC_A, 0, 0), ACT_CHAR, 65));
    CHECK(is(keys_action(KC_A, 1, 0), ACT_CHAR, 65));
    for (i = 0; i < 26; i++) {
        CHECK(is(keys_action(code[i], 0, 0), ACT_CHAR, (int)(65 + i)));
        CHECK(is(keys_action(code[i], 1, 0), ACT_CHAR, (int)(65 + i)));
        CHECK(is(keys_action(code[i] | KC_REL, 0, 0), ACT_NONE, 0));   /* a release types nothing */
    }
    CHECK(is(keys_feed(KC_Q), ACT_CHAR, 81));
    keys_layer(KL_NONE);
    CHECK(is(keys_action(KC_A, 0, 0), ACT_NONE, 0));
}

/* KL_TEXT: the digits unshifted, SPACE, S+J and S+0 (the Next keys for - and _), the full stop key; ENTER, BREAK,
 * the arrows and DELETE keep the table */
static void test_text_digits_and_marks(void)
{
    static const uint8_t digit[10] = { KC_0, KC_1, KC_2, KC_3, KC_4, KC_5, KC_6, KC_7, KC_8, KC_9 };
    unsigned i;

    keys_layer(KL_TEXT);
    CHECK(is(keys_action(KC_7, 0, 0), ACT_CHAR, 55));
    for (i = 0; i < 10; i++)
        CHECK(is(keys_action(digit[i], 0, 0), ACT_CHAR, (int)(48 + i)));
    CHECK(is(keys_action(KC_J, 0, 1), ACT_CHAR, 45));      /* S+J: - */
    CHECK(is(keys_action(KC_0, 0, 1), ACT_CHAR, 95));      /* S+0: _ */
    CHECK(is(keys_action(KC_DOT, 0, 0), ACT_CHAR, 46));    /* the full stop key: . */
    CHECK(is(keys_action(KC_SPACE, 0, 0), ACT_CHAR, 32));
    CHECK(is(keys_action(KC_ENTER, 0, 0), ACT_REC, 0));
    CHECK(is(keys_action(KC_BREAK, 0, 0), ACT_HOME, 0));
    CHECK(is(keys_action(KC_LEFT, 0, 0), ACT_DIAL_CHANGE, -1));
    CHECK(is(keys_action(KC_RIGHT, 0, 0), ACT_DIAL_CHANGE, 1));
    CHECK(is(keys_action(KC_UP, 0, 0), ACT_DIAL_PREV, 0));
    CHECK(is(keys_action(KC_DELETE, 0, 0), ACT_CLEAR, 0));
    CHECK(is(keys_action(KC_DOT | KC_REL, 0, 0), ACT_NONE, 0));
    keys_layer(KL_NONE);
    CHECK(is(keys_action(KC_DOT, 0, 0), ACT_SOUND, 1));    /* back: the table */
    CHECK(is(keys_action(KC_7, 0, 0), ACT_NONE, 0));
}

/* KL_TEXT: an S+ letter gives nothing (no layer, no page: BREAK leaves), nor S+ the other keys */
static void test_text_ss_letter_none(void)
{
    keys_layer(KL_TEXT);
    CHECK(is(keys_action(KC_O, 0, 1), ACT_NONE, 0));
    CHECK(is(keys_action(KC_S, 0, 1), ACT_NONE, 0));
    CHECK(is(keys_action(KC_P, 0, 1), ACT_NONE, 0));
    CHECK(is(keys_action(KC_1, 0, 1), ACT_NONE, 0));       /* not a track */
    CHECK(is(keys_action(KC_SPACE, 0, 1), ACT_NONE, 0));
    CHECK(is(keys_action(KC_ENTER, 0, 1), ACT_NONE, 0));
    CHECK(is(keys_action(KC_A, 1, 1), ACT_NONE, 0));       /* both shifts */
    CHECK(is(keys_action(KC_SS, 0, 1), ACT_NONE, 0));
    CHECK(is(keys_action(KC_CS, 1, 0), ACT_NONE, 0));
    keys_layer(KL_NONE);
    CHECK(is(keys_action(KC_O, 0, 1), ACT_LAYER, LET_O));
}

/* KL_TEXT: C+ a digit gives nothing (C+5..8 are not the arrows, deviation 2), nor C+SPACE */
static void test_text_cs_digit_none(void)
{
    keys_layer(KL_TEXT);
    CHECK(is(keys_action(KC_5, 1, 0), ACT_NONE, 0));
    CHECK(is(keys_action(KC_8, 1, 0), ACT_NONE, 0));
    CHECK(is(keys_action(KC_0, 1, 0), ACT_NONE, 0));
    CHECK(is(keys_action(KC_7, 1, 0), ACT_NONE, 0));
    CHECK(is(keys_action(KC_SPACE, 1, 0), ACT_NONE, 0));
    keys_layer(KL_NONE);
}

/* KL_LIST (OPEN, spec 10.16): the matrix keys give nothing but ENTER and SPACE; the extended keys keep the table */
static void test_list_keys(void)
{
    keys_layer(KL_LIST);
    CHECK(keys_lmode == KL_LIST);
    CHECK(is(keys_action(KC_Z, 0, 0), ACT_NONE, 0));
    CHECK(is(keys_action(KC_Z | KC_REL, 0, 0), ACT_NONE, 0));
    CHECK(is(keys_action(KC_1, 0, 0), ACT_NONE, 0));
    CHECK(is(keys_action(KC_1, 0, 1), ACT_NONE, 0));
    CHECK(is(keys_action(KC_SPACE, 0, 0), ACT_PLAY, 0));
    CHECK(is(keys_action(KC_SPACE, 1, 0), ACT_NONE, 0));
    CHECK(is(keys_action(KC_SPACE, 0, 1), ACT_NONE, 0));
    CHECK(is(keys_action(KC_SPACE | KC_REL, 0, 0), ACT_NONE, 0));
    CHECK(is(keys_action(KC_O, 1, 0), ACT_NONE, 0));
    CHECK(is(keys_action(KC_ENTER, 0, 0), ACT_REC, 0));
    CHECK(is(keys_action(KC_COMMA, 0, 0), ACT_SOUND, -1));
    CHECK(is(keys_action(KC_DOT, 0, 0), ACT_SOUND, 1));
    CHECK(is(keys_action(KC_BREAK, 0, 0), ACT_HOME, 0));
    CHECK(is(keys_action(KC_DOWN, 0, 0), ACT_DIAL_NEXT, 0));
    CHECK(is(keys_action(KC_DELETE, 0, 0), ACT_CLEAR, 0));
    keys_layer(KL_NONE);
    CHECK(is(keys_action(KC_1, 0, 0), ACT_OCT_DN, 0));
}

/* The text and list modes stop the notes, as every mode but KL_NONE; KL_NONE brings them back */
static void test_text_notes_off(void)
{
    keys_apply_track(0);
    kbd_flags = KBD_F_NOTES | KBD_F_CLICK;
    keys_layer(KL_TEXT);
    CHECK(!(kbd_flags & KBD_F_NOTES));
    CHECK(kbd_flags & KBD_F_CLICK);
    keys_layer(KL_NONE);
    CHECK(kbd_flags & KBD_F_NOTES);
    keys_layer(KL_LIST);
    CHECK(!(kbd_flags & KBD_F_NOTES));
    keys_layer(KL_NONE);
    CHECK(kbd_flags & KBD_F_NOTES);
}

/* S+F (PUNCH), S+A (ROLL), S+K (KEY) and S+G (MIX) are built (plan 5a T6) */
static void test_s_f_a_k_g_ready(void)
{
    CHECK(keys_ready(keys_action(KC_F, 0, 1)) == 1);
    CHECK(keys_ready(keys_action(KC_A, 0, 1)) == 1);
    CHECK(keys_ready(keys_action(KC_K, 0, 1)) == 1);
    CHECK(keys_ready(keys_action(KC_G, 0, 1)) == 1);
    CHECK(keys_ready(act(ACT_LAYER, LET_F)) == 1 && keys_ready(act(ACT_LAYER, LET_A)) == 1);
    CHECK(keys_ready(act(ACT_LAYER, LET_K)) == 1 && keys_ready(act(ACT_LAYER, LET_G)) == 1);
    /* the pages of those letters too, since plan 5b T5 */
    CHECK(keys_ready(keys_action(KC_F, 1, 0)) == 1 && keys_ready(keys_action(KC_K, 1, 0)) == 1);
}

/* The flags byte at octave 0 on screen s: its layer */
static uint8_t layer_of(uint8_t s)
{
    app_screen = s;
    keys_flags();
    return kbd_ev_d2 & SLK_LAYER;
}

/* The layer of each screen: PLAY but on ERASE and the four layers; one NBNX_EV_CTL for each change, none for a call
 * that changes nothing */
static void test_flags_layer_per_screen(void)
{
    static const uint8_t want[SCREEN_N] = {
        [SCREEN_ERASE] = SLK_L_ERASE, [SCREEN_PUNCH] = SLK_L_FX, [SCREEN_ROLL] = SLK_L_ROLL,
        [SCREEN_KEY] = SLK_L_SCALE, [SCREEN_MIX] = SLK_L_MIX,
    };
    uint8_t s;

    kbd_base = 48;
    kbd_track = 1;
    memset((void *)kbd_st, 0, sizeof kbd_st);
    for (s = 0; s < SCREEN_N; s++) {
        CHECK(layer_of(s) == want[s]);
        CHECK((kbd_ev_d2 & SLK_OCT) == 3 << SLK_OCT_SHIFT && !(kbd_ev_d2 & (SLK_H0 | SLK_H1)));
    }
    CHECK(SLK_L_PLAY == 0 && want[SCREEN_TRACKS] == SLK_L_PLAY && want[SCREEN_REC] == SLK_L_PLAY);
    /* TRACKS to PUNCH: one CTL on the event ring, track 1, d1 0, the new flags byte */
    layer_of(SCREEN_TRACKS);
    n_ev = 0;
    kbd_ticks = 0x1234;
    CHECK(layer_of(SCREEN_PUNCH) == SLK_L_FX && n_ev == 1);
    CHECK(ev[0][0] == (NBNX_EV_CTL | 1) && ev[0][1] == 0 && ev[0][2] == (SLK_L_FX | 3 << SLK_OCT_SHIFT));
    CHECK(ev[0][3] == 0x34);
    CHECK(layer_of(SCREEN_PUNCH) == SLK_L_FX && n_ev == 1);   /* no change: nothing */
    /* the hold keys held now ride on the CTL (here TRUE VIDEO and INV VIDEO, NR 0xB1) */
    kbd_st[2 * KEYS_HOLD0_ROW + 1] = KEYS_HOLD0_BIT | KEYS_HOLD1_BIT | 0x01;
    CHECK(layer_of(SCREEN_MIX) == SLK_L_MIX && n_ev == 2);
    CHECK(ev[1][2] == (SLK_L_MIX | SLK_H0 | SLK_H1 | 3 << SLK_OCT_SHIFT));
    CHECK(!(kbd_ev_d2 & (SLK_H0 | SLK_H1)));           /* the ISR adds them to its own events */
    memset((void *)kbd_st, 0, sizeof kbd_st);
    layer_of(SCREEN_TRACKS);
    kbd_track = 0;
}

/* The octave: (kbd_base - 48) / 12 + 3 in SLK_OCT; after keys_octave (main.c switched calls keys_flags after every
 * key), one CTL each step */
static void test_flags_octave(void)
{
    app_screen = SCREEN_TRACKS;
    keys_apply_track(0);
    kbd_base = 24;
    keys_flags();
    CHECK(kbd_ev_d2 == 1 << SLK_OCT_SHIFT);
    kbd_base = 84;
    keys_flags();
    CHECK(kbd_ev_d2 == 6 << SLK_OCT_SHIFT);
    kbd_base = 48;
    keys_flags();
    CHECK(kbd_ev_d2 == 3 << SLK_OCT_SHIFT);
    n_ev = 0;
    keys_octave(1);
    keys_flags();
    CHECK(kbd_base == 60 && kbd_ev_d2 == 4 << SLK_OCT_SHIFT && n_ev == 1 && ev[0][2] == 4 << SLK_OCT_SHIFT);
    keys_octave(-1);
    keys_flags();
    keys_octave(-1);
    keys_flags();
    CHECK(kbd_base == 36 && kbd_ev_d2 == 2 << SLK_OCT_SHIFT && n_ev == 3);
    app_screen = SCREEN_KEY;                           /* with the layer of the screen */
    keys_flags();
    CHECK(kbd_ev_d2 == (SLK_L_SCALE | 2 << SLK_OCT_SHIFT));
    app_screen = SCREEN_TRACKS;
    kbd_base = 48;
    keys_flags();
}

/* PUNCH and MIX, on any track: the tiles. The block sends the white key of each tile, the black block PUNCH_BLACK row
 * for row; 8, I, K, M and the rest of the keyboard nothing */
static void test_lmap_tiles(void)
{
    static const uint8_t black[11] = { KC_5, KC_6, KC_7, KC_T, KC_Y, KC_U, KC_G, KC_H, KC_J, KC_B, KC_N };
    static const uint8_t PUNCH_BLACK[11] = { 1, 3, 5, 8, 10, 13, 15, 17, 20, 22, 25 };
    static const uint8_t scr[2] = { SCREEN_PUNCH, SCREEN_MIX };
    int i, j, t;

    for (j = 0; j < 2; j++)
        for (t = 0; t < 4; t += 3) {
            app_screen = scr[j];
            keys_apply_track((uint8_t)t);
            CHECK(kbd_keymap == lmap && (kbd_flags & KBD_F_FIXED) && kbd_track == t);
            for (i = 0; i < 16; i++)
                CHECK(note_of(PADS[i]) == (key_of_lane(i) | SLK_KEY));
            for (i = 0; i < 11; i++)
                CHECK(note_of(black[i]) == (PUNCH_BLACK[i] | SLK_KEY));
            CHECK(note_of(KC_8) == -1 && note_of(KC_I) == -1 && note_of(KC_K) == -1 && note_of(KC_M) == -1);
            CHECK(note_of(KC_9) == -1 && note_of(KC_0) == -1 && note_of(KC_P) == -1 && note_of(KC_L) == -1);
        }
    app_screen = SCREEN_TRACKS;
    keys_apply_track(0);
    CHECK(kbd_keymap == kbd_map && !(kbd_flags & KBD_F_FIXED));
}

/* The pads and their doubles on the drum track in PLAY and in ROLL; a synth track in ROLL plays the piano rows */
static void test_lmap_pads_and_doubles(void)
{
    int i;

    app_screen = SCREEN_ROLL;
    keys_apply_track(3);
    CHECK(kbd_keymap == lmap && (kbd_flags & KBD_F_FIXED));
    for (i = 0; i < 16; i++)
        CHECK(note_of(PADS[i]) == (key_of_lane(i) | SLK_KEY));
    for (i = 0; i < 15; i++)
        CHECK(note_of(DBLS[i]) == (key_of_lane(i) | SLK_KEY));
    keys_apply_track(2);
    CHECK(kbd_keymap == kbd_map && !(kbd_flags & KBD_F_FIXED));
    app_screen = SCREEN_DRUMS;
    keys_apply_track(3);
    CHECK(note_of(KC_T) == (key_of_lane(4) | SLK_KEY) && note_of(KC_M) == (key_of_lane(14) | SLK_KEY));
    app_screen = SCREEN_TRACKS;
    keys_apply_track(0);
}

/* ERASE on the drum track: the pads, and every double the black key 1 (MUTE mode); on a synth track the piano */
static void test_lmap_erase_drums_double_black(void)
{
    int i;

    app_screen = SCREEN_ERASE;
    keys_apply_track(3);
    CHECK(kbd_keymap == lmap && (kbd_flags & KBD_F_FIXED));
    for (i = 0; i < 16; i++)
        CHECK(note_of(PADS[i]) == (key_of_lane(i) | SLK_KEY));
    for (i = 0; i < 15; i++)
        CHECK(note_of(DBLS[i]) == (1 | SLK_KEY));
    CHECK(note_of(KC_0) == -1 && note_of(KC_P) == -1);
    keys_apply_track(0);
    CHECK(kbd_keymap == kbd_map && !(kbd_flags & KBD_F_FIXED) && note_of(KC_Z) == 48);
    app_screen = SCREEN_TRACKS;
}

/* KEY plays the piano rows on every track, the drum track too (row 149) */
static void test_lmap_key_piano_on_drums(void)
{
    app_screen = SCREEN_KEY;
    kbd_base = 48;
    keys_apply_track(3);
    CHECK(kbd_track == 3 && kbd_keymap == kbd_map && !(kbd_flags & KBD_F_FIXED));
    CHECK(note_of(KC_Z) == 48 && note_of(KC_U) == 71 && note_of(KC_1) == -1);
    keys_apply_track(1);
    CHECK(kbd_keymap == kbd_map && !(kbd_flags & KBD_F_FIXED));
    app_screen = SCREEN_TRACKS;
    keys_apply_track(0);
}

int main(void)
{
    RUN(test_table);
    RUN(test_shift_letters_not_confused);
    RUN(test_not_yet);
    RUN(test_pages_ready);
    RUN(test_page_keys_ready);
    RUN(test_menu_key_ready);
    RUN(test_drum_map);
    RUN(test_octave);
    RUN(test_feed_shifts);
    RUN(test_repeat);
    RUN(test_layer_tiles);
    RUN(test_layer_piano_note);
    RUN(test_pads_double);
    RUN(test_text_letters_capital);
    RUN(test_text_digits_and_marks);
    RUN(test_text_ss_letter_none);
    RUN(test_text_cs_digit_none);
    RUN(test_list_keys);
    RUN(test_text_notes_off);
    RUN(test_s_f_a_k_g_ready);
    RUN(test_flags_layer_per_screen);
    RUN(test_flags_octave);
    RUN(test_lmap_tiles);
    RUN(test_lmap_pads_and_doubles);
    RUN(test_lmap_erase_drums_double_black);
    RUN(test_lmap_key_piano_on_drums);
    T_DONE();
}
