/* SPDX-License-Identifier: GPL-3.0-only */
/* steps: the SEQ layer, STEPS (spec 10.7, docs/mockups/m3-seq.html, inventory 2.3; SLOOP ui_layers.c:813
 * layer_screen_draw LY_STEP), drawn through scr.h at the cells of layout.h (LS_*):
 *   - all 64 steps of the selected track as four 4 x 4 blocks of tiles; the block the keys 1 2 3 4 / Q W E R /
 *     A S D F / Z X C V reach (the page, steps_page) has the white frame and its tiles show their key letters;
 *     1-16 .. 49-64 and KEY 5 .. KEY 8 over the blocks;
 *   - a tile as SLOOP draws it: the first note of the step, its number if empty, -- for a tie; the fill the level
 *     (GHOST dim, SOFT mid, NORM full, HARD white); a white band the playhead, a red one a held step; a dot a
 *     nudge or a lock; black past the length. On the drum track the steps of the pen lane (the SOUND dial);
 *   - the header: STEPS in the track colour, the sub line (TRACK n  PAGE k/n, or LOCK <param> <value> while a
 *     step is held, from SLS_TXT), the transport, bar.beat, the tempo and the track;
 *   - the four dials (label and value, the white frame) and the panel: no step held NOTE (drums SOUND), DIV, SWING,
 *     STEPS and the counts LOCKS n/24, FILL STEPS, NUDGED; a step held NOTE (SOUND), VEL (LEVEL), RATCHET, NUDGE,
 *     then LOCK (the parameter and its value) and FILL in the panel, with STEP n and LOCKS ON IT n;
 *   - the key-help line, with the messages, NO PI and the clear ring over it for 1.5 s.
 * The values are those of SLS_VALS on SLV_STEPS (sloop_state.h); the tiles come from the pattern copy PAT(sel),
 * drawn only while its pat_ok bit is set (applink.h), else empty.
 *
 * Text styles: the layer loads its own table (scr_styles) for the track shown, the milestone 2 table but for
 * PS_GHOST, PS_SOFT, PS_NORM (black on the three shades of the track colour), PS_KEY (G3 on G1; the mockup G2 is too dim on the KS3) and PS_TK (the
 * track colour on black): right after the clear of its full draw, before any cell. steps_leave clears the screen
 * and loads scr_styles_m2 again when the layer goes. Tiles TS_* (from TL_COUNT) are
 * this screen own while it shows, defined by each full draw.
 *
 * Drawing: every part is drawn from the state through scr_tiles_diff, so a frame writes only the cells that
 * changed (O1): the playhead moving writes the band rows of two tiles, a page the frames, labels and key rows.
 * The only full draw (a clear screen) is the switch to the layer. A full draw is well under 100 ms on the KS3
 * (tests/test_steps.c test_full_draw_work).
 *
 * The code and rodata are in the screen bank SB_LAYERS (screens.h): main maps it before every call here. The
 * variables are resident. Portable C: built by z88dk for the app and by cc for the host test
 * (tests/test_steps.c). No apostrophes in this file (z88dk pragma pre-pass). */
#ifndef SLOOP_STEPS_H
#define SLOOP_STEPS_H
#include <stdint.h>
#include "model.h"
#include "keys.h"
#include "vals.h"
#include "scr.h"

/* The text styles of the layer (the others are those of scr.h) */
#define PS_GHOST 8                /* black on the dim shade of the track colour */
#define PS_SOFT  9                /* black on its mid shade */
#define PS_NORM  10               /* black on the track colour */
#define PS_KEY   11               /* G3 on G1: the key letter of an empty tile */
#define PS_TK    13               /* the track colour on black */

/* Its tiles. Index 0 of a tile is the background of the text style it is drawn in (the fill of the step), so one
 * tile serves every fill. b: 0 no band, 1 the white band (the playhead), 2 the red band (a held step). */
#define TS_BG        0            /* the space: the fill */
#define TS_BAND(b)   ((uint8_t)(TL_COUNT - 1 + (b)))   /* b 1, 2: the band on the top 2 pixel rows */
#define TS_DOT(b)    ((uint8_t)(TL_COUNT + 2 + (b)))   /* the band b and the dot of a nudge or a lock (ink) */
#define TS_EDGE(b)   ((uint8_t)(TL_COUNT + 5 + (b)))   /* the band b and the right edge (2 pixels black) */
#define TS_BOT       ((uint8_t)(TL_COUNT + 8))         /* the bottom row: the lower edge */
#define TS_BOT_EDGE  ((uint8_t)(TL_COUNT + 9))         /* and the corner */
#define TS_VRULE     ((uint8_t)(TL_COUNT + 10))        /* the rule before the panel */
#define TS_PLAY      ((uint8_t)(TL_COUNT + 11))        /* 2 tiles: the transport playing, then 2 stopped */
#define TS_TITLE     ((uint8_t)(TL_COUNT + 15))        /* 4 per character: STEPS at 2 x */
/* (cast: zsdcc warns of an int constant over 127 passed as a uint8_t) */

#define STEPS_HELP_FRAMES 75      /* a message shows 1.5 s */

/* The page the 16 keys reach (0..3: the block of steps 16 page + 1 ..), kept while the layer is closed */
extern uint8_t steps_page;
/* The tiles of the page whose key is down (bit i: tile i), as the layer sent them: SLC_STEP down went for each.
 * Cleared off the layer (screens.h screens_switched), as the Pi lets its held steps go at a view change */
extern uint16_t steps_down;
/* The screen the layers (STEPS, ERASE: erase.h, and PUNCH, ROLL, KEY, MIX: cards.h SCREEN_IS_LAYER) were opened
 * from, shown again when any of them closes. One layer opened over another keeps it, so they replace each other and
 * never close into each other (spec 10.9, 10.10, 10.19) */
extern uint8_t steps_from;

/* S+S (ACT_LAYER with LET_S) on another screen: app_screen becomes SCREEN_STEPS, steps_from that screen (not
 * another layer: then it stays). Main sends SLC_VIEW SLV_STEPS at the switch, sets the layer keys (keys_layer KL_TILES)
 * and draws the layer in full. */
void steps_open(void);

/* cr_send, or a test double: nonzero when the command went out */
typedef uint8_t (*steps_send_t)(uint8_t op, const uint8_t *a5);

/* A key on SCREEN_STEPS (before main handles it); v the state, vl the values (set to the tables of the layer
 * here, vals.h), track the selected track. Returns 1 when it used the key, 0 for main to handle it.
 *   ACT_TILE i (bit 7: up): SLC_STEP {16 page + i, 1 down / 0 up}; a down past the length sends nothing, an up
 *       only for a tile whose down went. A tile whose key kbd_held no longer shows (its up code was lost) gets
 *       its up at the next key.
 *   ACT_PAGE k: the page, unless a step key is down (its up must go for the step that went down).
 *   UP / DOWN walk the values, LEFT / RIGHT step the framed one (vals_step): no step held SLE_PEN, SLC_PARAM
 *       SL_P_SDIV, SL_P_SSWING, SL_P_SLEN; a step held SLE_H_NOTE (drums SLE_PEN, the lane), SLE_H_VEL,
 *       SLE_H_RAT, SLE_H_NUDGE, SLE_H_LOCKPAR, SLE_H_LOCKVAL, SLE_H_FILL. Held follows the state (SLS_HELD_N),
 *       whose values the dials show.
 *   S+S or BREAK: app_screen steps_from (main sends that view).
 * Space, Enter, S+1..4, EDIT and the rest: 0, main. DELETE goes through main (applink.h al_delete: tapped with a
 * step held, SLE_H_CLEAR when it is let go). */
uint8_t steps_key(act_t a, const sl_view_t *v, vals_t *vl, uint8_t track, steps_send_t send);

/* Call it once per frame while app_screen is SCREEN_STEPS. full: drawn from scratch (main sets it on the switch);
 * v may be 0 (no state yet): the frame, labels and help only. Otherwise diff (sl_diff, with SLD_PAT from
 * al_slots) says what changed; ok is pat_ok of the link (applink.h). The values are those of vl (set to the
 * tables of the layer here), the white frame on vl->sel. */
void steps_draw(const sl_view_t *v, vals_t *vl, sl_diff_t diff, uint8_t full, uint8_t ok);

/* Its row of screen_tab (screens.h): steps_draw and steps_key with the state, the values, pat_ok, the track and
 * send of main (app_view, app_vals, app_link.pat_ok, kbd_track, app_link.send) */
void steps_tab_draw(const sl_view_t *v, sl_diff_t diff, uint8_t full);
uint8_t steps_tab_key(act_t a, uint8_t rep);

/* The layer goes (main, on the switch away, before the next screen draws): the screen cleared while the colours
 * of the layer are still loaded, then scr_styles_m2 again, so no cell shows in the wrong colours (O1). */
void steps_leave(void);

/* A message on the key-help line for 1.5 s (NOT YET, a SLOOP message, the clear ring); 0 takes it away. And one
 * that stays until steps_status(0) (NO PI). Drawn only while the layer is on the screen (from its full draw to
 * steps_leave), never over the screen before or after it: it shows at the full draw. */
void steps_help(const char *msg);
void steps_status(const char *msg);

#ifndef __SDCC
/* Host only (tests/test_steps.c): fulls the full draws, tiles the tiles drawn by them; over set when a text did
 * not fit its field. */
typedef struct {
    uint16_t fulls, tiles;
    uint8_t over;
} steps_work_t;
extern steps_work_t steps_work;
#endif

#endif
