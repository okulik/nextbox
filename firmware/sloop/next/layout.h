/* SPDX-License-Identifier: GPL-3.0-only */
/* layout: the cells of the TRACKS screen (80 x 32), from docs/mockups/tracks.html (canvas B) and spec 10.2.
 * x is the column 0..79, y the row 0..31. Used by tracks.c to draw and by the mouse (T18) to hit-test.
 * No apostrophes in this file (z88dk pragma pre-pass). */
#ifndef SLOOP_LAYOUT_H
#define SLOOP_LAYOUT_H

/* ---- the header, rows 0..2, and its rule on row 3 ---- */
#define LY_BPM_X        0       /* the BPM in large digits: 2 x 2 cells each, rows 0..1, up to 3 digits */
#define LY_BPM_Y        0
#define LY_BPM_W        6
#define LY_BPM_UNIT_X   7       /* the word BPM */
#define LY_BPM_UNIT_Y   1
#define LY_TRANSPORT_X  12      /* the transport: a triangle (playing) or a square (stopped), 3 x 2 cells */
#define LY_TRANSPORT_Y  0
#define LY_TRANSPORT_W  3
#define LY_TRANSPORT_H  2
#define LY_BARBEAT_X    16      /* bar.beat of the selected track when playing, else LOOP */
#define LY_BARBEAT_Y    0
#define LY_BARBEAT_W    6
#define LY_BEAT_X       12      /* the four beat lights, LY_BEAT_DX apart */
#define LY_BEAT_Y       2
#define LY_BEAT_DX      2
#define LY_SONG_X       24      /* the word SONG */
#define LY_SONG_Y       0
#define LY_SECT_X       29      /* the section badges A..D: 2 cells each (a pad, then the letter), LY_SECT_DX apart */
#define LY_SECT_Y       0
#define LY_SECT_DX      3
#define LY_TITLE_X      62      /* the screen title TRACKS */
#define LY_TITLE_Y      0
#define LY_REC_X        70      /* REC while recording (milestone 3) */
#define LY_REC_Y        0
#define LY_CLICK_X      62      /* CLICK while the metronome is on */
#define LY_CLICK_Y      1
#define LY_SOLO_X       74      /* SOLO while any track is soloed */
#define LY_SOLO_Y       1
#define LY_RULE_Y       3       /* the thin rule under the header */

/* ---- the four track rows: track k from row LY_TRK_Y(k), 4 rows tall ---- */
#define LY_TRK_Y(k)     (4 + 5 * (k))
#define LY_TRK_H        4
#define LY_TILE_X       0       /* the track tile, 4 x 4 cells, its number at LY_NUM_X, row + LY_NUM_DY */
#define LY_TILE_W       4
#define LY_NUM_X        1
#define LY_NUM_DY       1
#define LY_NAME_X       5       /* the sound name, then a space and the engine */
#define LY_LVL_X        40      /* LVL, PAN and LEN of every track (read-only) */
#define LY_PAN_X        49
#define LY_LEN_X        58
#define LY_BADGE_X      72      /* the badge: REC (milestone 3), SOLO or MUTE */
#define LY_BADGE_W      7
#define LY_STEP_X(j)    (5 + (j) + ((j) >> 4))   /* step j = 0..63: four groups of 16, one-cell gaps */
#define LY_STEP_DY      1       /* the steps: rows + 1 (the upper part) and + 2 (the lower part) */
#define LY_PLAYHEAD_DY  3       /* the playhead, under the step playing */
#define LY_LBAR_X       74      /* the level bar, 5 cells, row + LY_LBAR_DY */
#define LY_LBAR_W       5
#define LY_LBAR_DY      2

/* ---- the four dials, their rule on row 24 ---- */
#define LY_DRULE_Y      24      /* the rule above the dials; the top of the white frame */
#define LY_DIAL_CX(k)   (10 + 20 * (k))          /* dial k is centred on the left edge of this column */
#define LY_DIAL_X(k)    (LY_DIAL_CX(k) - 3)      /* the dial art: 6 x 3 cells */
#define LY_DIAL_Y       25
#define LY_DIAL_W       6
#define LY_DIAL_H       3
#define LY_DLABEL_Y     28      /* the label (SWING, LEVEL, STEPS, PAN), centred */
#define LY_DVALUE_Y     29      /* the value, centred */
#define LY_FRAME_X0(k)  (LY_DIAL_CX(k) - 8)      /* the white frame of the selected dial: columns X0..X1, */
#define LY_FRAME_X1(k)  (LY_DIAL_CX(k) + 7)      /* rows LY_DRULE_Y..LY_FRAME_Y1 */
#define LY_FRAME_Y1     30

/* ---- the key-help line ---- */
#define LY_HELP_Y       31

/* ---- mouse hit boxes (T18): x, y, w, h ---- */
#define LY_HIT_DIAL_X(k) (LY_FRAME_X0(k) + 1)   /* inside the frame of dial k */
#define LY_HIT_DIAL_Y    LY_DIAL_Y
#define LY_HIT_DIAL_W    14
#define LY_HIT_DIAL_H    5
#define LY_HIT_TRK_X     0      /* a track row: clicking it selects the track (spec 10.3) */
#define LY_HIT_TRK_Y(k)  LY_TRK_Y(k)
#define LY_HIT_TRK_W     80
#define LY_HIT_TRK_H     LY_TRK_H

#endif
