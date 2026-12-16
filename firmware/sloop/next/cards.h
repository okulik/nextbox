/* SPDX-License-Identifier: GPL-3.0-only */
/* cards: SAVE page screen (spec 10.14, docs/mockups/m4-files.html screen 6), drawn through scr.h at the cells of
 * layout.h (LC_*): C+P, S+P, or C+O away from TRACKS and DRUMS open it. Five cards: PRESETS (the preset list, the
 * drum track: the kits) down the left, then USER (SLOT, LOAD, ERASE, SAVE), SECTION (SECT, ERASE, LOAD, SAVE), TOOLS
 * (CLRSQ, INIT, NEW) and FILE (AUTOSAVE, NAME, LAST, CHANGES), each value with its label under a bar in its knob
 * colour. A GO value asks AGAIN on the status bar first. GLO (its GLOBAL card) moved to the page screens of plan 5b
 * (pages.h) in task 5.
 * SLOOP classic status bar is on row 0 and its footer on rows 30..31 (the selected track steps, engine and sound,
 * and the button name). Portable C: built by z88dk for the app and by cc for the host test (tests/test_cards.c,
 * with tests/scr_host.c). No apostrophes in this file (z88dk pragma pre-pass).
 *
 * Tiles from TL_COUNT up are this screen own while it shows (cards_draw defines them on a full draw); TRACKS
 * defines its own again when it comes back.
 *
 * The code and rodata are in the screen bank SB_CARDS (screens.h): main maps it before every call here. The
 * variable app_screen is resident. */
#ifndef SLOOP_CARDS_H
#define SLOOP_CARDS_H
#include <stdint.h>
#include "model.h"
#include "keys.h"

/* How a value shows */
#define FMT_GO    4       /* GO: RIGHT shows AGAIN: and the label (AGAIN: SAVE ...), RIGHT again within 1.5 s does it */
#define FMT_CHOICE 5      /* a value from a small text table: SLOT 1-32, SECT A-D, AUTOSAVE OFF .. 5 MIN */
#define FMT_TEXT  6       /* shown only: the song name, when it was last saved, its unsaved changes */

/* One value of a card: its label, and the id it shows and changes: the GO, the choice or the text of cards.c. A value
 * without a label is an empty place (TOOLS has three values). */
typedef struct { const char *label; uint8_t id; uint8_t fmt; } card_val_t;
/* One card: its title and its n values (n 0: a list card, PRESETS) */
typedef struct { const char *title; uint8_t n; const card_val_t *vals; } card_t;

/* The screen the app shows (main.c draws it; cards_open and cards_key change it, and rec_follow, rec.h). Each
 * value is the SLV_* of its view (sloop_cmd.h), so main sends it as it is (al_view). SCREEN_N, the last, counts
 * them: the rows of screen_tab (screens.h), one per screen, so a screen added here without its row is a row of
 * zeros there, which tests/test_screens.c test_rows fails. */
typedef enum {
    SCREEN_TRACKS = 0, SCREEN_CARDS = 1, SCREEN_REC = 2, SCREEN_STEPS = 3, SCREEN_NOTES = 4, SCREEN_DRUMS = 5,
    SCREEN_ERASE = 6, SCREEN_SAVE = 7, SCREEN_SONG = 8, SCREEN_OPEN = 9, SCREEN_SAVEAS = 10, SCREEN_PUNCH = 11,
    SCREEN_ROLL = 12, SCREEN_KEY = 13, SCREEN_MIX = 14, SCREEN_PAGES = 15, SCREEN_HOME = 16, SCREEN_ABOUT = 17,
    SCREEN_N
} app_screen_t;
extern uint8_t app_screen;
/* The layers that replace each other (STEPS, ERASE and the four of plan 5a): one opened over another keeps the
 * screen the first was opened from (steps.h steps_from), where closing any of them goes back */
#define SCREEN_IS_LAYER(s) ((s) == SCREEN_STEPS || (s) == SCREEN_ERASE || ((s) >= SCREEN_PUNCH && (s) <= SCREEN_MIX))
/* 1.5 s at 50 frames per second: the time for the second RIGHT on a GO value */
#define CARDS_AGAIN_FRAMES 75

/* cr_send, or a test double: nonzero when the command went out */
typedef uint8_t (*cards_send_t)(uint8_t op, const uint8_t *a5);

/* Opens SAVE page screen (C+P, S+P, C+O off TRACKS and DRUMS): app_screen becomes SCREEN_CARDS and the next
 * cards_draw draws it in full, with the frame on PRESETS, the sound of the selected track. Already open: the next
 * card, the frame on its first value (FILE goes back to PRESETS), as the mock-up help line has it (C+O NEXT CARD). */
void cards_open(void);

/* Call it once per frame while app_screen is SCREEN_CARDS. full: drawn from scratch (main sets it on the switch
 * from TRACKS and on the first state after an attach); v may be 0 (no state yet), and then only what needs no
 * state is drawn. Otherwise only what differs from what is on the screen is drawn again. */
void cards_draw(const sl_view_t *v, uint8_t full);

/* A key on this screen: UP / DOWN walk the values in reading order (PRESETS: the list; across USER, SECTION, TOOLS
 * and FILE, round), LEFT / RIGHT change the framed value (PRESETS: load the framed sound, SLC_SOUND set, as ENTER
 * does). A choice steps and stops at its ends (AUTOSAVE goes to the file job, app_file FJ_CFG with FJ_CFG_OPTS); a
 * GO is RIGHT, then RIGHT again within CARDS_AGAIN_FRAMES (any key but RIGHT, or the time, cancels it; the key then
 * does its own job): SLC_USER with the SLOT, SLC_SECTION with the SECT (SAVE: STORE confirmed, a2 1; ERASE while not
 * stopped says STOP BEFORE ERASE), SLC_TOOL. BREAK goes back to TRACKS (app_screen SCREEN_TRACKS). Returns 1 when it
 * used the key, 0 for main to handle it. */
uint8_t cards_key(act_t a, cards_send_t send);

/* Its row of screen_tab (screens.h): cards_draw, and cards_key with send of main (app_link.send). The auto-repeat
 * (rep 1) of LEFT and RIGHT does nothing but on a choice: on PRESETS they load the framed sound, which is heavy (the
 * reason comma and full stop never repeat), and a held RIGHT on a GO must not answer its own AGAIN; it returns 1, the
 * key used. */
void cards_tab_draw(const sl_view_t *v, sl_diff_t diff, uint8_t full);
uint8_t cards_tab_key(act_t a, uint8_t rep);

/* A message over the status bar for 1.5 s (NOT YET), and one that stays until cards_status(0) (NO PI); as
 * tracks_help and tracks_status, drawn only while this screen shows (inventory W1: a message replaces the bar). */
void cards_help(const char *msg);
void cards_status(const char *msg);

/* The switch away (its row of screen_tab): scr_styles_m2 again when the screen shown next has no theme (theme.h
 * TH_SCREEN). COLOR: each full draw loads the styles of the theme of the state, the titles of the cards without the
 * frame and the labels in TH_TITLE and TH_LABEL; a new theme draws in full again. */
void cards_leave(void);

#endif
