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
 * The bit of each key below is taken from the NextReg documentation (wiki.specnext.dev, Extended Keys 0
 * Register and Extended Keys 1 Register, read on 2026-12-05), which the spike (platform/next/spike/spike.c, its
 * EXT table) also follows. The owner confirmed them on the KS3 at checkpoint O2 on 2026-12-05. */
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
    ACT_LAYER /*arg letter*/, ACT_PAGES /*arg letter*/, ACT_HOME, ACT_MENU, ACT_UNDO, ACT_REDO, ACT_CLEAR, ACT_VIS,
    ACT_TILE /*arg 0..15, bit 7 up*/, ACT_PAGE /*arg 0..3*/, ACT_DOUBLE /*arg lane 0..14, bit 7 up*/,
    ACT_PIANO /*arg note, bit 7 up*/, ACT_CHAR /*arg an ASCII code (KL_TEXT)*/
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

/* The layer keys (spec 10.3 milestone 3 keys, 10.7, 10.9, 10.10). keys_layer(mode) picks what the matrix keys
 * give, unshifted (a key with a shift keeps the table above: S+1..4, S+S, C+S, ...):
 *   KL_NONE   the table above (the piano and the pads are the ISR notes, no action);
 *   KL_TILES  the 4 x 4 block 1 2 3 4 / Q W E R / A S D F / Z X C V: ACT_TILE 0..15 in that order, and keys
 *             5 6 7 8: ACT_PAGE 0..3 (the SEQ layer, the DRUMS GRID);
 *   KL_PIANO  the piano keys: ACT_PIANO with the note they play at the current octave (kbd_base, kbd_map) (ERASE
 *             on a synth track; 1 and 0 still change octave);
 *   KL_PADS   the pad block: ACT_TILE with the lane 0..15, and the double block 5 6 7 8 / T Y U I / G H J K /
 *             B N M: ACT_DOUBLE with the lane it doubles (DRUMS KIT and SOUND, ERASE on the drum track).
 * A key-up gives the same action with bit 7 of the arg set (ACT_TILE, ACT_DOUBLE, ACT_PIANO; the arg is read as
 * uint8_t). ACT_PIANO up is the note at the octave of the up, not of the down: a screen that changes octave while
 * a key is held lets go of what it holds itself. Any mode but KL_NONE clears KBD_F_NOTES (in a layer the notes stop),
 * unless KL_NOTES is or-ed in (DRUMS KIT and SOUND play the pads, ERASE and the four layers of plan 5a send their
 * keys: keys_flags); KL_NONE sets it again. Interrupts are not
 * touched: KBD_F_NOTES is one bit of one byte, and keys_apply_track keeps it.
 * Two modes take every matrix key, shifted or not (plan 4 T9):
 *   KL_TEXT   typing a name (SAVE AS, spec 10.17): a letter gives ACT_CHAR with its capital (with Caps Shift or
 *             not), a digit its digit (unshifted only), SPACE a space, S+J a minus, S+0 an underscore, and the full
 *             stop key a full stop; ENTER stays ACT_REC (unshifted). Every other matrix key, S+ letters included,
 *             gives ACT_NONE, and so does a release. The other extended keys keep the table (BREAK ACT_HOME, the
 *             arrows, DELETE ACT_CLEAR);
 *   KL_LIST   a list (OPEN, spec 10.16): the matrix keys give ACT_NONE but ENTER (ACT_REC) and SPACE (ACT_PLAY,
 *             unshifted, at the press); the extended keys keep
 *             the table (comma and full stop ACT_SOUND, BREAK ACT_HOME, the arrows). */
#define KL_NONE  0
#define KL_TILES 1
#define KL_PIANO 2
#define KL_PADS  3
#define KL_TEXT  4
#define KL_LIST  5
#define KL_NOTES 0x80
extern uint8_t keys_lmode;        /* the mode of keys_layer, without KL_NOTES */
void keys_layer(uint8_t mode);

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

/* 1 if the app builds the action; 0 shows NOT YET (T16). Not yet: ACT_VIS (GRAPH, the visualiser). Every ACT_PAGES
 * is built: G (GLO), N (ENV), L (LFO), F (FX), K (SEL), E (EDIT, DRUMS on the drum track) and A (ARP), the page
 * screens of plan 5b T5 (on the drum track main says DRUM TRACK for N, L, K and A), P (SAVE pages), S (SEQ NOTES,
 * DRUMS on the drum track) and O (SONG on TRACKS or DRUMS, else SAVE pages); ACT_MENU (S+BREAK, HOME) since plan 5b
 * T5. Every ACT_LAYER is built: S (the SEQ layer, plan 3 T13), E (ERASE, T16), O (the SAVE layer, plan 4 T9), and F
 * (PUNCH), A (ROLL), K (KEY), G (MIX) since plan 5a T6.
 * ACT_UNDO, ACT_REDO and ACT_CLEAR (DELETE, through hold.h) since plan 3 T11; ACT_REC (SLC_REC, the REC screens)
 * since T12.
 * (A screen may take a key before this: ENTER loads a sound on PRESETS, cards.h.) */
uint8_t keys_ready(act_t a);

/* The key events (spec 10.19, row 147; sloop_cmd.h SLK_*): the ISR sends every note key, pad and tile to the Pi with
 * d2 the flags byte, kbd_ev_d2 (kbd.h) with the hold bits added. The hold keys (plan 5a T1, the KS3 ghost check: 9
 * and 0 ghosted) are TRUE VIDEO, hold 0 (GHOST, REV THROW), and INV VIDEO, hold 1 (HARD, ECHO THROW): both on
 * NR 0xB1, whose bits are the hold bits of the flags byte. Main sets kbd_hold to KEYS_HOLD0_ROW, KEYS_HOLD0_BIT,
 * KEYS_HOLD1_ROW, KEYS_HOLD1_BIT once, before kbd_start (every key up). */
#define KEYS_HOLD0_ROW (KC_TRUEVID >> 3)
#define KEYS_HOLD0_BIT (1 << (KC_TRUEVID & 7))
#define KEYS_HOLD1_ROW (KC_INVVID >> 3)
#define KEYS_HOLD1_BIT (1 << (KC_INVVID & 7))

/* The drum pads: the lane of each key (kbd_map order: rows 0..7, bits 0..4), 0xFF none. 1234 / QWER / ASDF / ZXCV
 * are lanes 0..15; 5678 / TYUI / GHJK / BNM double lanes 0..14, marked KEYS_DBL (0xFF has it too). Resident: the
 * layer keys (KL_TILES, KL_PADS) and lmap.c read it. */
#define KEYS_DBL 0x10
extern const uint8_t keys_lane[8 * 5];

/* ---- lmap.c (bank 27, screens.h SB_LMAP): call these with that bank mapped ---- */

/* The layer map lmap (40 bytes like kbd_map, KBD_F_FIXED) and the keymap of the selected track and the screen
 * shown (app_screen, cards.h), which keys_apply_track sets:
 *   - the piano rows (kbd_map, not fixed, the notes at kbd_base): a synth track, ROLL and ERASE on one, and KEY
 *     on every track (row 149);
 *   - the pads: lane l (keys_lane, the doubles the same) sends SLOOP key key_of_lane(l) | SLK_KEY: the drum track,
 *     ROLL on it;
 *   - ERASE on the drum track: the pads, and every double 1 | SLK_KEY (F#3, a black key: MUTE mode on or off);
 *   - the tiles (PUNCH and MIX): the 4 x 4 block as the pads (tile i is the white key whose punch_key is i, which
 *     is key_of_lane(i)), the black block 5 6 7 / T Y U / G H J / B N PUNCH_BLACK 1, 3, 5, 8, 10, 13, 15, 17, 20,
 *     22, 25 | SLK_KEY row for row, and 8, I, K, M nothing.
 * lmap is filled at each call; the ISR may read it meanwhile, and a key down then takes its old or its new entry
 * (one byte each), as a key pressed during the switch may. lmap itself is resident (the ISR reads it). */
extern uint8_t lmap[8 * 5];

/* The keyboard context of track 0..3 on app_screen: kbd_track, and kbd_keymap/kbd_flags: the map above, with
 * KBD_F_FIXED for lmap. The other flags are kept. The three are switched with interrupts off: the ISR must never see
 * a half-written kbd_keymap, nor a keymap with the flags of the other one. Interrupts come back as they were. Main
 * calls it at each track change and at each switch of the screen. */
void keys_apply_track(uint8_t track);

/* The flags byte of app_screen: kbd_ev_d2 = its layer (SLK_L_*: TRACKS, NOTES, DRUMS, REC and every other screen
 * SLK_L_PLAY; ERASE SLK_L_ERASE; PUNCH SLK_L_FX; ROLL SLK_L_ROLL; KEY SLK_L_SCALE; MIX SLK_L_MIX) | the octave
 * ((kbd_base - 48) / 12 + 3 << SLK_OCT_SHIFT). When that changes it, it pushes one NBNX_EV_CTL | kbd_track, 0,
 * kbd_ev_d2 | the hold bits held now onto the event ring (with interrupts off: the ISR is its other producer), so
 * the layer, the octave and the hold keys of the Pi are current even after keys that sent nothing (the notes off).
 * Main calls it after every key, the octave keys included, and every frame (main.c switched). Call it only once the
 * mailbox is open (evr_init). */
void keys_flags(void);

/* ---- resident again ---- */

/* ACT_OCT_DN (dir -1) / ACT_OCT_UP (+1): kbd_base in steps of 12 within 24..84 (main.c switched then sends the new
 * octave: keys_flags). Nothing on the drum track. */
void keys_octave(int8_t dir);

#define KEYS_BASE_MIN 24
#define KEYS_BASE_MAX 84

#endif
