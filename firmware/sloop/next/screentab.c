/* SPDX-License-Identifier: GPL-3.0-only */
/* screentab: the screen table (screens.h). Resident: never in a bank (main reads it with any bank mapped). Portable
 * C: built by z88dk for the app and by cc for the host test (tests/test_screens.c). No apostrophes in this file
 * (z88dk pragma pre-pass). */
#include <stdint.h>
#include "screens.h"
#include "tracks.h"
#include "cards.h"
#include "rec.h"
#include "steps.h"
#include "notes.h"
#include "drums.h"
#include "erase.h"
#include "savel.h"
#include "song.h"
#include "open.h"
#include "saveas.h"
#include "lpunch.h"
#include "lroll.h"
#include "lkey.h"
#include "lmix.h"
#include "pages.h"
#include "home.h"

/* Indexed by app_screen (cards.h). A screen of plan 3 to come is one row more here, and its entries in its bank.
 * REC shares the bank and the key-help line of TRACKS (tracks.h trk_help_on): the same help, and the status of
 * the TRACKS row is its own too. STEPS, NOTES, DRUMS and ERASE leave by the clear in their colours, then
 * scr_styles_m2 (steps.h, O1). ERASE shares the bank of STEPS, with its own help and status. The screens of
 * milestone 4: the SAVE layer and SONG in bank 30 (T11), which share one key-help line (savel.h: the status of the
 * SAVE row is that of SONG too) and leave as STEPS does; OPEN and SAVE AS in bank 32, where DELETE is a tap
 * (SR_DELTAP): OPEN (T13) leaves as STEPS does, and SAVE AS (T14) through the leave of OPEN (the folder closed,
 * its styles undone). The four layers of plan 5a (PUNCH, ROLL, KEY, MIX; stubs since T6) in bank 30 with the SAVE
 * layer, each with its own help line and no status (NO PI shows on the other screens). The page screens of plan 5b
 * (ENV .. GLO, one row: the button is pages_btn) in bank 33, which forget their image when they go; HOME and ABOUT
 * in bank 34, with one draw, key, help and leave for both, the status on the HOME row (as REC shares that of
 * TRACKS). SAVE pages, the page screens, HOME and ABOUT load scr_styles_m2 again in their leave when the next screen
 * has no theme (theme.h). */
const screen_row_t screen_tab[SCREEN_N] = {
#ifdef PAGES_CANNED   /* the dev hook of plan 5b task 4 (Makefile): the card screen on canned images, from the start */
    [SCREEN_TRACKS] = { SB_PAGES,  pages_tab_draw, pages_tab_key,  pages_help,  pages_status,  pages_leave, 0 },
#else
    [SCREEN_TRACKS] = { SB_TRACKS, tracks_draw,    tracks_tab_key, tracks_help, tracks_status, 0,           0 },
#endif
    [SCREEN_CARDS]  = { SB_CARDS,  cards_tab_draw, cards_tab_key,  cards_help,  cards_status,  cards_leave, 0 },
    [SCREEN_REC]    = { SB_TRACKS, rec_draw,       rec_tab_key,    tracks_help, 0,             0,           0 },
    [SCREEN_STEPS]  = { SB_LAYERS, steps_tab_draw, steps_tab_key,  steps_help,  steps_status,  steps_leave, 0 },
    [SCREEN_NOTES]  = { SB_NOTES,  notes_tab_draw, notes_tab_key,  notes_help,  notes_status,  notes_leave, 0 },
    [SCREEN_DRUMS]  = { SB_DRUMS,  drums_tab_draw, drums_tab_key,  drums_help,  drums_status,  drums_leave, 0 },
    [SCREEN_ERASE]  = { SB_LAYERS, erase_tab_draw, erase_tab_key,  erase_help,  erase_status,  erase_leave, 0 },
    [SCREEN_SAVE]   = { SB_SONG,   savel_draw,     savel_key,      savel_help,  savel_status,  savel_leave, 0 },
    [SCREEN_SONG]   = { SB_SONG,   song_draw,      song_key,       song_help,   0,             song_leave,  0 },
    [SCREEN_OPEN]   = { SB_OPEN,   open_draw,      open_key,       open_help,   0,           open_leave, SR_DELTAP },
    [SCREEN_SAVEAS] = { SB_OPEN,   saveas_draw,    saveas_key,     saveas_help, 0,           open_leave, SR_DELTAP },
    [SCREEN_PUNCH]  = { SB_SONG,   lpunch_tab_draw, lpunch_tab_key, lpunch_help, 0,          lpunch_leave, 0 },
    [SCREEN_ROLL]   = { SB_SONG,   lroll_tab_draw, lroll_tab_key,  lroll_help,  0,             lroll_leave, 0 },
    [SCREEN_KEY]    = { SB_SONG,   lkey_tab_draw,  lkey_tab_key,   lkey_help,   0,             lkey_leave,  0 },
    [SCREEN_MIX]    = { SB_SONG,   lmix_tab_draw,  lmix_tab_key,   lmix_help,   0,             lmix_leave,  0 },
    [SCREEN_PAGES]  = { SB_PAGES,  pages_tab_draw, pages_tab_key,  pages_help,  pages_status,  pages_leave, 0 },
    [SCREEN_HOME]   = { SB_HOME,   home_tab_draw,  home_tab_key,   home_help,   home_status,   home_leave,  0 },
    [SCREEN_ABOUT]  = { SB_HOME,   home_tab_draw,  home_tab_key,   home_help,   0,             home_leave,  0 },
};

const screen_row_t *screen_map(uint8_t s) __z88dk_fastcall
{
    const screen_row_t *r = &screen_tab[s];

    screen_bank(r->bank);
    return r;
}

void screens_status(const char *msg) __z88dk_fastcall
{
    uint8_t s;
    const screen_row_t *r;

    for (s = 0; s < SCREEN_N; s++) {
        r = screen_map(s);
        if (r->status)
            r->status(msg);
    }
}

void screens_switched(void)
{
    if (app_screen != SCREEN_STEPS)   /* the Pi let its held steps go at the view change: no red band, no held */
        steps_down = 0;
    app_link.held = app_view.held_n != 0;   /* the truth of the Pi; a frame late errs toward no tap action */
}
