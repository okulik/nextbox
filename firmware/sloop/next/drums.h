/* SPDX-License-Identifier: GPL-3.0-only */
/* drums: the DRUMS screen (spec 10.9, option B: GRID, KIT and SOUND as one screen; docs/mockups/m3-drums.html canvas
 * B; SLOOP ui_studio.c:366 drum_screen_draw), drawn through scr.h at the cells of layout.h (LD_*, with LY_* for the
 * header):
 *   - the header of TRACKS: the BPM at 2 x, the transport, bar.beat, the beat lights, SONG and the sections A-D,
 *     CLICK, SOLO, REC, and the kit style as the title, in orange;
 *   - the title band: the kit tile and number, the kit name at 2 x, GRID KIT SOUND, PAGE k/n (the 16 steps the keys
 *     reach in GRID, also white on the rule under the band), and TRACK 4 DRUMS;
 *   - the grid: 16 lanes, each one cell tall and named with SLOOP short names, all 64 steps in four groups of 16
 *     (black past the length); a hit coloured by its level (GHOST dim, SOFT mid, NORM orange, HARD white) with a
 *     notch for each extra ratchet hit; the cursor (the pen lane on the grid cursor step) as white lines above and
 *     below its cell; the playhead lifts the empty cells of its column; the selected lane (the pen lane) has an
 *     orange marker and a white name;
 *   - the lane names double as KIT pads: a name flashes orange for 100 ms when its pad plays (from the key the app
 *     took, keys KIT and SOUND: there is no event back from the Pi), and a small orange square by the marker shows a
 *     sound changed from the kit (SLP_TUNE or SLP_DECAY of the lane not zero, from the pattern copy);
 *   - the sheet at the right, always: RATCHET, NUDGE, FILL, MOVE, COPY, DELETE;
 *   - the three dial groups at the bottom, label and value in the white frame (no ring, as STEPS and REC): GRID
 *     SOUND STEP HIT LEVEL, KIT KIT LEVEL REVERB PAN, SOUND SOUND TUNE DECAY LEVEL;
 *   - the key-help line, which says what the keys do in the group of the frame; the messages and NO PI over it.
 * The values are those of SLS_VALS on SLV_DRUMS (sloop_state.h), shown once the Pi applies the view; the hits come
 * from the pattern copy PAT(3), drawn only while its pat_ok bit is set (applink.h), else the lanes are empty. The
 * screen shows the drum track only: drums_follow (main) takes the app to TRACKS when a synth track is selected.
 *
 * Text styles: the screen loads its own table (scr_styles), the milestone 2 table but for the grid styles DS_*
 * (below), right after the clear of its full draw, before any cell. drums_leave clears the screen and loads
 * scr_styles_m2 again when it goes (O1, as steps.h). Its tiles (DT_*, from TL_COUNT) are defined by the full draw,
 * but the BPM digits and the kit name at 2 x, defined again when they change (as TRACKS does its BPM).
 *
 * Drawing: every part is drawn from the state through scr_tiles_diff and scr_col_diff, so a frame writes only the
 * cells that changed (O1). The grid is drawn a step (a column of 16 cells) at a time: a new copy, length or pen lane
 * draws the 64 columns (each cell written only if it changed), the playhead two columns, the cursor two. The only
 * full draw (a clear screen) is the switch to the screen (tests/test_drums.c test_full_draw_work).
 *
 * The code and rodata are in the screen bank SB_DRUMS (screens.h), with model.c; the variables are resident.
 * Portable C: built by z88dk for the app and by cc for the host test (tests/test_drums.c). No apostrophes in this
 * file (z88dk pragma pre-pass). */
#ifndef SLOOP_DRUMS_H
#define SLOOP_DRUMS_H
#include <stdint.h>
#include "model.h"
#include "keys.h"
#include "vals.h"
#include "scr.h"

/* The grid styles: the orange ramp (ART_FULL, ART_MID, ART_DIM: NORM, SOFT, GHOST); the ink is the colour of the
 * cursor lines (black: none), the background that of the last pixel column of a cell (G3 on steps 15, 31 and 47:
 * the line between two groups). The other styles are those of scr.h (PAL_INV_T4: a lane name flashing, the kit and
 * track tiles). */
#define DS_CELL  9                /* no cursor, black edge */
#define DS_CUR   10               /* the cursor, black edge */
#define DS_CELLB 12               /* no cursor, the group line */
#define DS_CURB  13               /* the cursor, the group line */

/* Its tiles, from TL_COUNT (163). A grid cell: rows 0 and 7 the cursor lines (ink), rows 1..6 the fill on pixels
 * 0..6, pixel 7 the background; a notch (black) on rows 1 and 2 at pixels 1, 3 and 5 for each extra ratchet hit. */
#define DT_E1         ((uint8_t)163)                      /* an empty cell, G1 */
#define DT_E2         ((uint8_t)164)                      /* an empty cell, G2: the pen lane, the playhead */
#define DT_HIT(r, n)  ((uint8_t)(165 + 4 * (r) + (n)))    /* a hit of level rank r (0 GHOST dim, 1 SOFT mid, */
                                                          /* 2 NORM orange, 3 HARD white), n notches: 165..180 */
#define DT_MARK(s, c) ((uint8_t)(181 + 2 * (s) + (c)))    /* the lane marker (s 1: orange, 0: G2), c 1: changed */
#define DT_RULEW      ((uint8_t)185)                      /* the rule in white (the page) */
#define DT_VRULE      ((uint8_t)186)                      /* a rule down the middle of a cell, G2 */
#define DT_PLAY       ((uint8_t)187)                      /* 3 x 2: the transport */
#define DT_SECT       ((uint8_t)193)                      /* + i: the section letter B + i in black on ART_DIM */
#define DT_BPM        ((uint8_t)196)                      /* + 4 i: the BPM digit i at 2 x */
#define DT_KIT        ((uint8_t)208)                      /* + 4 i: the kit name character i at 2 x */
#define DT_SECT_A     ((uint8_t)240)                      /* the section letter A in black on ART_DIM */
#define DT_LIT        ((uint8_t)241)                      /* + k: the letter A + k in black on ART_FULL, lit */
#define DT_END        245                                 /* the first tile not used: at most 256 */

#define DRUMS_HELP_FRAMES  75     /* a message shows 1.5 s */
#define DRUMS_FLASH_FRAMES 5      /* a lane name flashes 100 ms */

/* The values (vals.h), the frame walking them in this order: GRID 0..3, KIT 4..7, SOUND 8..11, the sheet 12..17 */
#define DV_KIT    4
#define DV_SHEET  12
#define DV_MOVE   15
#define DV_COPY   16
#define DV_DELETE 17
#define DV_N      18

/* The group of the frame (SLV_D_GRID, SLV_D_KIT, SLV_D_SOUND: the sheet is GRID), sent with SLC_VIEW SLV_DRUMS; the
 * page of 16 steps the GRID keys reach (0..3), kept while the screen is closed; the lanes whose names flash */
extern uint8_t drums_group, drums_page;
extern uint16_t drums_lit;

/* The keys of group g (keys_layer, keys.h): GRID the tiles and 5-8 (KL_TILES); KIT and SOUND the pads, which play
 * (KL_PADS with KL_NOTES). Main sets it at every switch and key while DRUMS shows. */
#define DRUMS_KL(g) ((g) ? (KL_PADS | KL_NOTES) : KL_TILES)

/* C+S or C+E with the drum track selected (ACT_PAGES with LET_S or LET_E, main): app_screen becomes SCREEN_DRUMS,
 * the group GRID. Main sends SLC_VIEW SLV_DRUMS with the group at the switch and draws the screen in full. */
void drums_open(void);

/* The screen for the selected track (main, after every key and state): NOTES never shows the drum track (it opens
 * DRUMS, as C+S there does), DRUMS never a synth track (it goes back to TRACKS, as SLOOP does). Returns 1 when it
 * changed app_screen. */
uint8_t drums_follow(uint8_t track);

/* cr_send, or a test double: nonzero when the command went out */
typedef uint8_t (*drums_send_t)(uint8_t op, const uint8_t *a5);

/* A key on SCREEN_DRUMS (before main handles it); v the state, vl the values (set to the table of the screen here,
 * vals.h), track the selected track. Returns 1 when it used the key, 0 for main to handle it.
 *   UP / DOWN walk the values (the twelve, then the sheet); LEFT / RIGHT step the framed one (vals_step: SLE_D_SOUND,
 *       SLE_D_STEP, SLE_D_HIT, SLE_D_LEVEL; SLC_SOUND (the kit), SLC_GLOBAL SL_G_DRLVL, SL_G_DRREV, SLC_PARAM SL_P_PAN;
 *       SLE_D_SOUND, SLE_D_TUNE, SLE_D_DECAY, SL_G_DRLVL; SLE_D_RAT, SLE_D_NUDGE, SLE_D_FILL). MOVE sends SLE_D_MOVE
 *       -1 or 1 by the sign, each key one; RIGHT on COPY or DELETE sends SLE_D_COPY or SLE_D_DELETE at once (SLOOP
 *       drum_sheet_do acts on the tap).
 *   C+S or C+E: the frame to the first value of the next group (GRID, KIT, SOUND, GRID).
 *   A frame in another group sends SLC_VIEW SLV_DRUMS with it (al_view), so the Pi knows the keys of the group.
 *   GRID: ACT_TILE i down sends SLC_GRID {16 page + i} inside the length; ACT_PAGE k picks the page.
 *   KIT: ACT_TILE or ACT_DOUBLE down flashes the name of the lane (the ISR plays it).
 *   SOUND: as KIT, and sends SLC_EDIT SLE_D_SOUND SET the lane (it plays and picks the sound).
 *   BREAK: TRACKS.
 * Comma and full stop (the kit, dials.h), S+1..4 (a synth track: drums_follow goes to TRACKS), Space, Enter, EDIT and
 * the rest: 0, main. */
uint8_t drums_key(act_t a, const sl_view_t *v, vals_t *vl, uint8_t track, drums_send_t send);

/* Call it once per frame while app_screen is SCREEN_DRUMS. full: drawn from scratch (main sets it on the switch);
 * v may be 0 (no state yet): the frames, labels and help only. Otherwise diff (sl_diff, with SLD_PAT from al_slots)
 * says what changed; ok is pat_ok of the link (applink.h). The white frame on vl->sel. */
void drums_draw(const sl_view_t *v, vals_t *vl, sl_diff_t diff, uint8_t full, uint8_t ok);

/* Its row of screen_tab (screens.h): drums_draw and drums_key with the state, the values, pat_ok, the track and send
 * of main (app_view, app_vals, app_link.pat_ok, kbd_track, app_link.send). A repeated LEFT or RIGHT on the KIT
 * value, COPY or DELETE does nothing (rep 1: a kit load is heavy, and a held key must not copy or delete again); it
 * returns 1. */
void drums_tab_draw(const sl_view_t *v, sl_diff_t diff, uint8_t full);
uint8_t drums_tab_key(act_t a, uint8_t rep);

/* The screen goes (main, on the switch away, before the next screen draws): the clear while its colours are still
 * loaded, then scr_styles_m2 again (O1). */
void drums_leave(void);

/* A message on the key-help line for 1.5 s (NOT YET, a SLOOP message, the clear ring); 0 takes it away. And one
 * that stays until drums_status(0) (NO PI). Drawn only while the screen shows (from its full draw to drums_leave). */
void drums_help(const char *msg);
void drums_status(const char *msg);

#ifndef __SDCC
/* Host only (tests/test_drums.c): fulls the full draws, cols the grid columns drawn (a full pass 64); over set when
 * a text did not fit its field. */
typedef struct {
    uint16_t fulls, cols;
    uint8_t over;
} drums_work_t;
extern drums_work_t drums_work;
#endif

#endif
