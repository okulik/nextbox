/* SPDX-License-Identifier: GPL-3.0-only */
/* keys: the key map of spec 10.3 (UI key codes to actions) and the keyboard context of the selected track (the
 * piano or the drum pads, kbd.h). Portable C: built by z88dk for the app and by cc for the host test
 * (tests/test_keys.c). No apostrophes in this file (z88dk pragma pre-pass): keys and letters are named, never
 * written as character literals. */
#ifndef SLOOP_KEYS_H
#define SLOOP_KEYS_H
#include <stdint.h>

/* UI key codes, as kbd_ui_pop gives them (kbd.h): row << 3 | bit, 0x80 set on release.
 * Rows 0..7 are the port 0xFE half-rows 0xFEFE .. 0x7FFE, bit 0 the outermost key: the Spectrum keyboard matrix,
 * the same layout as kbd_map in kbd.asm, which has played the piano on the KS3 since Plan 1. */
#define KC_REL   0x80   /* set on a release */
#define KC_CS    0x00   /* row 0 (0xFEFE): CAPS SHIFT Z X C V */
#define KC_Z     0x01
#define KC_X     0x02
#define KC_C     0x03
#define KC_V     0x04
#define KC_A     0x08   /* row 1 (0xFDFE): A S D F G */
#define KC_S     0x09
#define KC_D     0x0A
#define KC_F     0x0B
#define KC_G     0x0C
#define KC_Q     0x10   /* row 2 (0xFBFE): Q W E R T */
#define KC_W     0x11
#define KC_E     0x12
#define KC_R     0x13
#define KC_T     0x14
#define KC_1     0x18   /* row 3 (0xF7FE): 1 2 3 4 5 */
#define KC_2     0x19
#define KC_3     0x1A
#define KC_4     0x1B
#define KC_5     0x1C
#define KC_0     0x20   /* row 4 (0xEFFE): 0 9 8 7 6 */
#define KC_9     0x21
#define KC_8     0x22
#define KC_7     0x23
#define KC_6     0x24
#define KC_P     0x28   /* row 5 (0xDFFE): P O I U Y */
#define KC_O     0x29
#define KC_I     0x2A
#define KC_U     0x2B
#define KC_Y     0x2C
#define KC_ENTER 0x30   /* row 6 (0xBFFE): ENTER L K J H */
#define KC_L     0x31
#define KC_K     0x32
#define KC_J     0x33
#define KC_H     0x34
#define KC_SPACE 0x38   /* row 7 (0x7FFE): SPACE SYMBOL SHIFT M N B */
#define KC_SS    0x39
#define KC_M     0x3A
#define KC_N     0x3B
#define KC_B     0x3C

/* Rows 8 and 9: NR 0xB0 and NR 0xB1, the extended keys of the Next keyboard (kbd_start sets NR 0x68 bit 4, so
 * they come only through these registers, never as Caps Shift or Symbol Shift plus a matrix key).
 * FROM DOCUMENTATION, NOT YET CHECKED ON THE KS3: the bit of each key below is taken from the NextReg
 * documentation (wiki.specnext.dev, Extended Keys 0 Register and Extended Keys 1 Register, read on 2026-12-05),
 * which the spike (platform/next/spike/spike.c, its EXT table) also follows. Each one is to be checked on the
 * machine in plan 2 task 16 Step 4. */
#define KC_ROW8  0x40   /* the first extended key code */
#define KC_RIGHT 0x40   /* NR 0xB0 bit 0: RIGHT arrow */
#define KC_LEFT  0x41   /* NR 0xB0 bit 1: LEFT arrow */
#define KC_DOWN  0x42   /* NR 0xB0 bit 2: DOWN arrow */
#define KC_UP    0x43   /* NR 0xB0 bit 3: UP arrow */
#define KC_DOT   0x44   /* NR 0xB0 bit 4: the full stop key */
#define KC_COMMA 0x45   /* NR 0xB0 bit 5: the comma key */
#define KC_QUOTE 0x46   /* NR 0xB0 bit 6: the double quote key */
#define KC_SEMI  0x47   /* NR 0xB0 bit 7: the semicolon key */
#define KC_EXTEND   0x48   /* NR 0xB1 bit 0: EXTEND */
#define KC_CAPSLOCK 0x49   /* NR 0xB1 bit 1: CAPS LOCK */
#define KC_GRAPH    0x4A   /* NR 0xB1 bit 2: GRAPH */
#define KC_TRUEVID  0x4B   /* NR 0xB1 bit 3: TRUE VIDEO */
#define KC_INVVID   0x4C   /* NR 0xB1 bit 4: INV VIDEO */
#define KC_BREAK    0x4D   /* NR 0xB1 bit 5: BREAK */
#define KC_EDIT     0x4E   /* NR 0xB1 bit 6: EDIT */
#define KC_DELETE   0x4F   /* NR 0xB1 bit 7: DELETE */

/* The letter in the arg of ACT_LAYER and ACT_PAGES: its ASCII code */
#define LET_A 65
#define LET_E 69
#define LET_F 70
#define LET_G 71
#define LET_K 75
#define LET_L 76
#define LET_N 78
#define LET_O 79
#define LET_P 80
#define LET_S 83

typedef enum {
    ACT_NONE, ACT_PLAY, ACT_REC, ACT_OCT_DN, ACT_OCT_UP, ACT_TRACK /*arg*/, ACT_SOUND /*arg +-1*/,
    ACT_TEMPO /*arg +-1, +-10*/, ACT_DIAL_PREV, ACT_DIAL_NEXT, ACT_DIAL_CHANGE /*arg +-1, +-10*/,
    ACT_LAYER /*arg letter*/, ACT_PAGES /*arg letter*/, ACT_HOME, ACT_MENU, ACT_UNDO, ACT_REDO, ACT_CLEAR, ACT_VIS
} act_kind_t;

typedef struct { act_kind_t k; int8_t arg; } act_t;

/* The action of a UI key-down code (a release gives ACT_NONE), with cs and ss nonzero when Caps Shift and
 * Symbol Shift are held. Spec 10.3:
 *   comma / full stop: ACT_SOUND -1 / +1; semicolon / double quote: ACT_TEMPO -1 / +1, with C+ -10 / +10;
 *   S+1 .. S+4: ACT_TRACK 0..3;
 *   UP / DOWN: ACT_DIAL_PREV / ACT_DIAL_NEXT; LEFT / RIGHT: ACT_DIAL_CHANGE -1 / +1, with C+ -10 / +10;
 *   S+F, S+E, S+A, S+S, S+K, S+G, S+O: ACT_LAYER with the letter; C+ those letters, and S+ or C+ N, L, P:
 *   ACT_PAGES with the letter;
 *   BREAK: ACT_HOME, S+BREAK: ACT_MENU; EDIT: ACT_UNDO, C+EDIT: ACT_REDO; DELETE: ACT_CLEAR; GRAPH: ACT_VIS;
 *   1 / 0: ACT_OCT_DN / ACT_OCT_UP; SPACE: ACT_PLAY; ENTER: ACT_REC.
 * Matrix keys act only as listed: unshifted for 1, 0, SPACE, ENTER (the piano keys give ACT_NONE: the keyboard
 * ISR plays them), with one shift for the S+ and C+ rows, and nothing with both shifts. The extended keys ignore a
 * shift the table does not name. */
act_t keys_action(uint8_t code, uint8_t cs, uint8_t ss);

/* The shift keys as the UI codes tell them (keys_feed). Main code sets them from kbd_held once the ring is empty,
 * which heals a code the ring dropped. */
extern uint8_t keys_cs, keys_ss;

/* One UI code from kbd_ui_pop, in order: tracks Caps Shift and Symbol Shift from their own codes (so a shift
 * released before main code pops the key still counts), and returns keys_action of a key-down. */
act_t keys_feed(uint8_t code);

/* Auto-repeat (owner O2): a held arrow key (UP, DOWN, LEFT, RIGHT) or tempo key (semicolon, double quote) acts
 * again KEYS_REP_FIRST kbd_ticks (1 ms) after its key-down, then every KEYS_REP_EVERY, with the Caps Shift of the
 * press (so C+RIGHT repeats +10), until its release code or the next key-down of any key (which starts its own
 * repeat if it is one of those six). No other key repeats: not comma and full stop (a sound load is heavy), the S+
 * and C+ letters, SPACE, ENTER, BREAK, the piano or the drum pads. Main code, not the ISR, runs it:
 *   keys_hold(code, now) after keys_feed(code), for every UI code, with keys_cs as keys_feed left it;
 *   keys_repeat(now, held) once the ring is empty, held 1 while kbd_held still shows keys_rep (a release the ring
 *   dropped stops the repeat), giving the action to take again (ACT_NONE: none due). */
#define KEYS_REP_FIRST 400
#define KEYS_REP_EVERY 80
#define KEYS_REP_NONE  0xFF
extern uint8_t keys_rep;          /* the key repeating (its UI code), or KEYS_REP_NONE */
void keys_hold(uint8_t code, uint16_t now);
act_t keys_repeat(uint16_t now, uint8_t held);

/* 1 if milestone 2 builds the action; 0 shows NOT YET (T16). Not yet: ACT_LAYER, ACT_REC, ACT_UNDO, ACT_REDO,
 * ACT_CLEAR, ACT_VIS, ACT_MENU, and ACT_PAGES but for the letters G (GLO) and P (PRESETS), which T17 builds.
 * (A screen may take a key before this: ENTER loads a sound on PRESETS, cards.h.) */
uint8_t keys_ready(act_t a);

/* The keyboard context of track 0..3: kbd_track, and kbd_keymap/kbd_flags. Track 3 (the drums) gets the drum
 * pads with KBD_F_FIXED: 1234 / QWER / ASDF / ZXCV play sl_lane_note[0..15], and 5678 / TYUI / GHJK / BNM double
 * lanes 0..14 (pad 16 has no double). Tracks 0..2 get the piano (kbd_map) without KBD_F_FIXED. The other flags
 * are kept. The three are switched with interrupts off: the ISR must never see a half-written kbd_keymap, nor a
 * keymap with the flags of the other one. Interrupts come back as they were. */
void keys_apply_track(uint8_t track);

/* ACT_OCT_DN (dir -1) / ACT_OCT_UP (+1): kbd_base in steps of 12 within 24..84. Nothing on the drum track. */
void keys_octave(int8_t dir);

#define KEYS_BASE_MIN 24
#define KEYS_BASE_MAX 84

#endif
