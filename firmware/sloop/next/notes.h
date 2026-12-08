/* SPDX-License-Identifier: GPL-3.0-only */
/* notes: SEQ card screen on a synth track (spec 10.8, docs/mockups/m3-notes.html; SLOOP ui_draw.c:254 graph_roll),
 * drawn through scr.h at the cells of layout.h (LN_*, with the status bar and footer of the page cards, LC_*):
 *   - the classic status bar (the transport, BPM, OCT, TRACK and SEQ) with the messages over it, and the classic
 *     footer (the steps of the track, its engine and sound, SEQ  2 PAGES and the card of the frame);
 *   - a tall NOTES card: its four values NOTE (n/len), PITCH (k/n of a chord), LEN and FORCE, the piano roll and the
 *     sheet at its right (SLIDE, NUDGE, FILL, MOVE, COPY, DELETE);
 *   - the roll: 64 cells across, 15 rows of two semitones (30 semitones, half a cell each: tiles with an upper and a
 *     lower half), scrolled by whole rows to keep the pitch under edit in view; the C rows ruled and named in the
 *     gutter, the black-key rows shaded, beat lines every 4 steps (brighter every 16); each note a bar from its step
 *     over its TIEs, its force the fill (GHOST dim, SOFT hollow, NORM and HARD solid, ACC a white cap, SLIDE a stub);
 *     the note under edit outlined in white with its name above (an empty step: the outline where the note played
 *     last would go); the playhead a white line with a cap, the notes it crosses white. Zoom 64, 32, 16 or 8 steps
 *     across (comma and full stop), at most the pattern length (rounded up to a power of 2), as graph_roll does;
 *   - a short PATTERN card: LEN, DIV, SWG, GATE, and the steps as bars, two a cell.
 * The values are those of SLS_VALS on SLV_NOTES (sloop_state.h), shown once the Pi applies the view; the notes come
 * from the pattern copy PAT(sel), drawn only while its pat_ok bit is set (applink.h), else the roll is empty.
 *
 * Text styles: the screen loads its own table (scr_styles) for the track shown, the milestone 2 table but for
 * NS_INV, the roll styles NS_R1..NS_R4 and NS_RP, and NS_G2 (below): right after the clear of its full draw, before
 * any cell. notes_leave clears the screen and loads scr_styles_m2 again when it goes (O1, as steps.h). Its tiles
 * (NT_*, from TL_COUNT) are defined by each full draw only.
 *
 * Drawing: every part is drawn from the state through scr_tiles_diff, so a frame writes only the cells that changed
 * (O1). The roll is drawn a column at a time from the note chain over its step: a cursor move draws the columns of
 * the old and new note under edit and of their names, the playhead two columns, a value its field; scroll, zoom, a
 * new pattern copy or length draw the roll (64 columns of 15 cells, each written only if it changed). The only full
 * draw (a clear screen) is the switch to the screen, under 100 ms on the KS3 (tests/test_notes.c
 * test_full_draw_work, task-14-report.md).
 *
 * The code and rodata are in the screen bank SB_CARDS (screens.h), with the cards; the variables are resident.
 * Portable C: built by z88dk for the app and by cc for the host test (tests/test_notes.c). No apostrophes in this
 * file (z88dk pragma pre-pass). */
#ifndef SLOOP_NOTES_H
#define SLOOP_NOTES_H
#include <stdint.h>
#include "model.h"
#include "keys.h"
#include "vals.h"
#include "scr.h"

/* The text styles of the screen (the others are those of scr.h, PAL_RED to PAL_REC are not used here). A roll row
 * holds two semitones, the upper over the lower: its style gives the background of the upper half (index 0) and of
 * the lower (index 1), the colour of the gap row under the lower half (ART_MID: the rule of a C there), and the note
 * colours (ART_FULL, ART_DIM: the track colour and its dim shade). A roll starts on an even pitch, so the lower note
 * of a row is C, D, E, F#, G# or A#. */
#define NS_INV 7                  /* black on the track colour: the track number of the status bar */
#define NS_R1  8                  /* roll rows C# over C: G1 over black, the C rule */
#define NS_R2  9                  /* D# over D: G1 over black */
#define NS_R3  10                 /* F over E: black over black */
#define NS_R4  11                 /* G over F#, A over G#, B over A#: black over G1 */
#define NS_RP  12                 /* the notes the playhead crosses: white on black (its empty cells keep their row) */
#define NS_G2  13                 /* G2 on black: the PATTERN box, ZOOM */

/* Its tiles, from TL_COUNT (163). A roll tile: rows 0..3 the upper semitone (the note on rows 0..2, row 3 the gap),
 * rows 4..7 the lower (row 7 the gap, ART_MID). Half shape s (NH_*, 1..14): a solid bar from pixel 1 (its first
 * cell, the gap of a step start) or 0, in ART_FULL (F, NORM and HARD) or ART_DIM (G, GHOST); hollow in ART_FULL (S,
 * SOFT) or ART_WHITE (W, the note under edit), with its left edge in its first cell and its right edge in its last;
 * A the first cell of an ACC, its first pixels white; ST the stub of a SLIDE after the note. */
#define NH_FS 1
#define NH_FB 2
#define NH_GS 3
#define NH_GB 4
#define NH_SS 5
#define NH_SB 6
#define NH_SE 7
#define NH_S1 8
#define NH_AS 9
#define NH_ST 10
#define NH_WS 11
#define NH_WB 12
#define NH_WE 13
#define NH_W1 14
#define NT_E(b)       ((uint8_t)(163 + (b)))     /* no note: b 0 none, 1 a beat line (G2), 2 a bar line (G3), */
                                                 /* 3 the playhead (white), on pixel 0 */
#define NT_TOP(s)     ((uint8_t)(166 + (s)))     /* shape s in the upper half, the lower empty: 167..180 */
#define NT_BOT(s)     ((uint8_t)(180 + (s)))     /* in the lower half: 181..194 */
#define NT_BEAT(lo, b, i) ((uint8_t)(195 + 7 * (2 * (lo) + (b) - 1) + (i)))   /* first-cell shape i (0..6: FS GS */
                                                 /* SS S1 AS WS W1) in half lo with the line b (1, 2): 195..222 */
#define NT_DUAL(t, b) ((uint8_t)(223 + 2 * (t) + (b)))   /* notes in both halves, solid; t, b 1: from pixel 0 */
#define NT_CAP        ((uint8_t)227)             /* the cap of the playhead, over the roll */
#define NT_PLAY       ((uint8_t)228)             /* 4: the transport, playing (2 tiles) then stopped (2) */
#define NT_BOX        ((uint8_t)232)             /* + 0..7: a card box (TL, TR, BL, BR, T, B, L, R) in ART_INK */
#define NT_VRULE      ((uint8_t)240)             /* the rule down the cell left of the sheet, ART_G2 */
#define NT_BAR_UP     ((uint8_t)241)             /* + 0..2: the upper cell of two bars: the left, right, both */
#define NT_BAR_LO     ((uint8_t)244)             /* + 3 l + r - 1 (l, r: 0 none, 1 a dot, 2 a bar; not both 0) */
#define NT_BAR_PH     ((uint8_t)252)             /* + 0, 1: the playhead mark under the left or right bar */
#define NT_END        254                        /* the first tile not used: at most 256 */

#define NOTES_HELP_FRAMES 75      /* a message shows 1.5 s */

/* The values (vals.h), the frame walking them in this order: NOTES 0..3, the sheet 4..9, PATTERN 10..13 */
#define NV_NOTE   0
#define NV_FORCE  3
#define NV_SLIDE  4
#define NV_MOVE   7
#define NV_COPY   8
#define NV_DELETE 9
#define NV_PLEN   10
#define NV_N      14

/* The zoom (0: 64 steps across, 1: 32, 2: 16, 3: 8), 64 when the screen opens; and the GO value armed (NV_COPY or
 * NV_DELETE: RIGHT once showed AGAIN, RIGHT again acts), 0 none */
extern uint8_t notes_zoom, notes_arm;
/* The lowest pitch of the roll (even; the roll shows notes_lo .. notes_lo + 29): round the pitch under edit when
 * the view is first applied after the switch, then moved by whole rows to keep it in view */
extern uint8_t notes_lo;

/* C+S on a synth track (ACT_PAGES with LET_S): app_screen becomes SCREEN_NOTES, the zoom 64. Main sends SLC_VIEW
 * SLV_NOTES at the switch and draws the screen in full. */
void notes_open(void);
/* ACT_PAGES on another screen (main): LET_S notes_open, the other letters cards_open (cards.h) */
void pages_open(uint8_t button);

/* cr_send, or a test double: nonzero when the command went out */
typedef uint8_t (*notes_send_t)(uint8_t op, const uint8_t *a5);

/* A key on SCREEN_NOTES (before main handles it); vl the values (set to the table of the screen here, vals.h), track
 * the selected track. Returns 1 when it used the key, 0 for main to handle it.
 *   UP / DOWN walk the values (NOTE, PITCH, LEN, FORCE, the sheet, PATTERN), LEFT / RIGHT step the framed one
 *       (vals_step: SLE_N_CURSOR, SLE_N_PITCH, SLE_N_LEN, SLE_N_FORCE, SLE_N_SLIDE, SLE_N_NUDGE, SLE_N_FILL; PATTERN
 *       SLC_PARAM SL_P_SLEN, SL_P_SDIV, SL_P_SSWING, SL_P_SGATE). MOVE sends SLE_N_MOVE -1 or 1 by the sign, each
 *       key one. COPY and DELETE: RIGHT arms (AGAIN: COPY, AGAIN: DELETE for 1.5 s), RIGHT again sends SLE_N_COPY
 *       or SLE_N_DELETE; any other key disarms.
 *   comma / full stop: the zoom out / in (64, 32, 16, 8).
 *   C+S: the frame to PATTERN (LEN); on PATTERN NOT YET (SONG, milestone 4).
 *   BREAK: TRACKS.
 * The note keys play (the ISR) and the Pi writes them into the step under edit; 1 and 0 (octave), DELETE (applink.h
 * al_delete: SLE_N_DELETE), Space, Enter, EDIT and the rest: 0, main. */
uint8_t notes_key(act_t a, vals_t *vl, uint8_t track, notes_send_t send);

/* Call it once per frame while app_screen is SCREEN_NOTES. full: drawn from scratch (main sets it on the switch);
 * v may be 0 (no state yet): the frame, labels and messages only. Otherwise diff (sl_diff, with SLD_PAT from
 * al_slots) says what changed; ok is pat_ok of the link (applink.h). The white frame on vl->sel. */
void notes_draw(const sl_view_t *v, vals_t *vl, sl_diff_t diff, uint8_t full, uint8_t ok);

/* Its row of screen_tab (screens.h): notes_draw and notes_key with the state, the values, pat_ok, the track and
 * send of main (app_view, app_vals, app_link.pat_ok, kbd_track, app_link.send). A repeated RIGHT on COPY or DELETE
 * does nothing (rep 1: an auto-repeat must not arm and act), it returns 1. */
void notes_tab_draw(const sl_view_t *v, sl_diff_t diff, uint8_t full);
uint8_t notes_tab_key(act_t a, uint8_t rep);

/* The screen goes (main, on the switch away, before the next screen draws): the clear while its colours are still
 * loaded, then scr_styles_m2 again (O1). */
void notes_leave(void);

/* A message over the status bar for 1.5 s (NOT YET, AGAIN: COPY, a SLOOP message, the clear ring); 0 takes it away.
 * And one that stays until notes_status(0) (NO PI). Drawn only while the screen shows (from its full draw to
 * notes_leave). */
void notes_help(const char *msg);
void notes_status(const char *msg);

#ifndef __SDCC
/* Host only (tests/test_notes.c): fulls the full draws, rolls the whole roll passes, cols the roll columns drawn
 * (each pass 64), cells the roll cells worked out (15 a column); over set when a text did not fit its field. */
typedef struct {
    uint16_t fulls, rolls, cols, cells;
    uint8_t over;
} notes_work_t;
extern notes_work_t notes_work;
#endif

#endif
