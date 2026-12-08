/* SPDX-License-Identifier: GPL-3.0-only */
/* rec: the REC screens (spec 10.6, docs/mockups/m3-rec.html, inventory 2.4; SLOOP ui_studio.c:806
 * rec_screen_draw), drawn through scr.h at the cells of layout.h (LR_*):
 *   REC READY  REC armed and waiting (SLS_R_ARMED): the blinking donut and SLOOP three lines for the mode (FREE,
 *              NOTE or COUNT start), the four tracks with the armed one framed in red, and the dials MODE (empty
 *              project only), LENGTH, START and QUANT, blank where they do not apply;
 *   COUNT-IN   the count-in runs (SLS_R_COUNT): the digit 4-3-2-1 in seven segments of tiles, the red disc;
 *   FREE TAKE  a free take runs (SLS_R_FREE): the seconds in seven segments, the bars and BPM the loop would make,
 *              PRESS ENTER ON THE 1; no dials.
 * Each has the header of TRACKS with its title at 2 x in red. Recording itself has no screen: TRACKS shows it.
 *
 * The screen follows the state, not the key (rec_follow): main calls it with each state, and SCREEN_REC shows
 * while any of SLS_R_ARMED, SLS_R_COUNT, SLS_R_FREE is set, then the screen it came from shows again.
 *
 * Tiles: the large text, the donut and the discs are drawn into the tiles from TRK_POOL0 up, each cell made once
 * and shared by every cell that looks the same (a pool, emptied by each full draw); the red frame and the rule
 * into tiles 102..109, the quarter rings of scr.h, which no screen of the app draws (task 13G). The tiles of the
 * TRACKS header below TRK_POOL0 (the transport, the section letters) are drawn by tracks.c. The numbers that
 * change (the BPM, the bars and tempo of a free take) have the end of the pool, emptied and drawn again when it
 * runs out, so a number never draws the screen in full; the lines of REC READY have their own part too. A full
 * draw takes under 100 ms on the KS3 (rec.c).
 *
 * The code and rodata are in the screen bank SB_TRACKS (screens.h), with tracks.c, whose helpers it calls (trk_*,
 * tracks.h): main maps it before every call here. The variables are resident. Portable C: built by z88dk for the
 * app and by cc for the host test (tests/test_rec.c). No apostrophes in this file (z88dk pragma pre-pass). */
#ifndef SLOOP_REC_H
#define SLOOP_REC_H
#include <stdint.h>
#include "model.h"
#include "keys.h"
#include "vals.h"

#define REC_READY 0
#define REC_COUNT 1
#define REC_FREE  2
#define REC_NONE  0xFF

/* The REC screen the flags (SLS_REC, SLS_R_*) call for: REC_FREE, REC_COUNT, REC_READY, or REC_NONE */
uint8_t rec_mode(uint8_t rec);

/* The screen REC came from, shown again when the flags clear */
extern uint8_t rec_from;

/* With each new state (rec: SLS_REC): app_screen becomes SCREEN_REC when rec_mode is not REC_NONE, remembering
 * the screen it was (rec_from), and goes back to that one when it is REC_NONE again. Returns 1 if app_screen
 * changed (main sends SLC_VIEW at once). */
uint8_t rec_follow(uint8_t rec);

/* Call it once per frame while app_screen is SCREEN_REC. full: drawn from scratch (main sets it on the switch);
 * another REC screen draws in full too (another text on REC READY draws only its lines). Otherwise diff (sl_diff)
 * says what changed in v. The dials are those of app_vals (main.c, screens.h: the REC table, set here: vals.h),
 * the white frame on its sel. The draw entry of its row of screen_tab itself (screens.h), no adapter: this bank
 * has the fewest bytes free. */
void rec_draw(const sl_view_t *v, sl_diff_t diff, uint8_t full);

/* cr_send, or a test double: nonzero when the command went out */
typedef uint8_t (*rec_send_t)(uint8_t op, const uint8_t *a5);

/* A key on SCREEN_REC (before main handles it): ENTER sends SLC_REC SLR_TOGGLE, or SLR_CLOSE on FREE TAKE; SPACE
 * sends SLR_DROP on FREE TAKE (elsewhere main toggles the transport); on REC READY UP / DOWN walk the dials that
 * apply and LEFT / RIGHT step the framed one (vals_step: SLC_EDIT SLE_REC_*, for track); the page and HOME keys do
 * nothing (REC stays while armed, as in SLOOP). Returns 1 when it used the key, 0 for main to handle it. */
uint8_t rec_key(act_t a, const sl_view_t *v, vals_t *vl, uint8_t track, rec_send_t send);

/* The key entry of its row of screen_tab (screens.h): rec_key with the state, the values, the track and send of
 * main (app_view, app_vals, kbd_track, app_link.send) */
uint8_t rec_tab_key(act_t a, uint8_t rep);

/* For the tests: set when the tile pool ran out in a draw, and the numbers did not fit even in the emptied end of
 * the pool (some cells show blank) */
extern uint8_t rec_pool_out;

#ifndef __SDCC
/* Host only (tests/test_rec.c): the work of the draws, counted from 0 when the test clears it. text: text cells
 * looked up (glyph); glyphs: those drawn into a new tile; probes: steps past another tile in the hash; keeps: disc
 * and ring cells looked up by their pixels; cmps: their memcmp with a tile of the same checksum; renews: the numbers
 * drawn again in an emptied end of the pool; fulls: full draws. */
typedef struct {
    uint16_t text, glyphs, probes, keeps, cmps, renews, fulls;
} rec_work_t;
extern rec_work_t rec_work;
#endif

#endif
