/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of keys.c: the key map of spec 10.3, row by row, and the keyboard context of each track (the piano
 * and the drum pads), against the keyboard variables of kbd.h defined here as the ISR would see them. */
#include <stdint.h>
#include <string.h>
#include "t.h"
#include "kbd.h"
#include "sloop_ids.h"
#include "../keys.h"

/* What kbd.asm owns on the Next */
uint8_t kbd_track, kbd_base = 48, kbd_flags = KBD_F_NOTES | KBD_F_CLICK;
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
    CHECK(keys_ready(act(ACT_LAYER, LET_G)) == 0);
    CHECK(keys_ready(act(ACT_SOUND, 1)) == 1);
    CHECK(keys_ready(act(ACT_REC, 0)) == 0);
    CHECK(keys_ready(act(ACT_UNDO, 0)) == 0);
    CHECK(keys_ready(act(ACT_REDO, 0)) == 0);
    CHECK(keys_ready(act(ACT_CLEAR, 0)) == 0);
    CHECK(keys_ready(act(ACT_VIS, 0)) == 0);
    CHECK(keys_ready(act(ACT_MENU, 0)) == 0);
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

/* The pages: C+G (GLO) and C+P / S+P (PRESETS) are ready since T17, the other letters are not */
static void test_pages_ready(void)
{
    static const uint8_t no[] = { LET_F, LET_E, LET_A, LET_S, LET_K, LET_O, LET_N, LET_L };
    unsigned i;

    CHECK(keys_ready(keys_action(KC_G, 1, 0)) == 1);
    CHECK(keys_ready(keys_action(KC_P, 1, 0)) == 1);
    CHECK(keys_ready(keys_action(KC_P, 0, 1)) == 1);
    CHECK(keys_ready(keys_action(KC_G, 0, 1)) == 0);   /* S+G: the GLO layer, not yet */
    for (i = 0; i < sizeof no; i++)
        CHECK(keys_ready(act(ACT_PAGES, no[i])) == 0);
    CHECK(keys_ready(keys_action(KC_N, 0, 1)) == 0);
}

/* The note the ISR would play for a key code (kbd.asm key_down), or -1 */
static int note_of(uint8_t code)
{
    uint8_t e = kbd_keymap[(code >> 3) * 5 + (code & 7)];

    if (e == 0xFF)
        return -1;
    return (kbd_flags & KBD_F_FIXED) ? e : (uint8_t)(kbd_base + e) & 0x7F;
}

static void test_drum_map(void)
{
    static const uint8_t pads[16] = { KC_1, KC_2, KC_3, KC_4, KC_Q, KC_W, KC_E, KC_R,
                                      KC_A, KC_S, KC_D, KC_F, KC_Z, KC_X, KC_C, KC_V };
    static const uint8_t dbl[15] = { KC_5, KC_6, KC_7, KC_8, KC_T, KC_Y, KC_U, KC_I,
                                     KC_G, KC_H, KC_J, KC_K, KC_B, KC_N, KC_M };
    int n15 = 0;

    keys_apply_track(3);
    CHECK(kbd_track == 3);
    CHECK(kbd_flags & KBD_F_FIXED);
    CHECK(kbd_flags & KBD_F_NOTES);                    /* the other flags are kept */
    CHECK(kbd_flags & KBD_F_CLICK);
    CHECK(note_of(KC_1) == sl_lane_note[0] && note_of(KC_5) == sl_lane_note[0]);
    CHECK(note_of(KC_Q) == sl_lane_note[4] && note_of(KC_T) == sl_lane_note[4]);
    CHECK(note_of(KC_C) == sl_lane_note[14] && note_of(KC_M) == sl_lane_note[14]);
    for (int i = 0; i < 16; i++)
        CHECK(note_of(pads[i]) == sl_lane_note[i]);
    for (int i = 0; i < 15; i++)
        CHECK(note_of(dbl[i]) == sl_lane_note[i]);
    for (uint8_t c = 0; c < 0x40; c++)
        if ((c & 7) < 5 && note_of(c) == sl_lane_note[15])
            n15++;
    CHECK(n15 == 1 && note_of(KC_V) == sl_lane_note[15]);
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

int main(void)
{
    RUN(test_table);
    RUN(test_shift_letters_not_confused);
    RUN(test_not_yet);
    RUN(test_pages_ready);
    RUN(test_drum_map);
    RUN(test_octave);
    RUN(test_feed_shifts);
    T_DONE();
}
