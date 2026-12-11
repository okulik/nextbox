/* SPDX-License-Identifier: GPL-3.0-only */
/* layout: the cells of the TRACKS screen (80 x 32), from docs/mockups/tracks.html (canvas B) and spec 10.2 (LY_*),
 * and of the page-card screen, from docs/mockups/pages.html (canvas B) and spec 10.4 (LC_*); the REC, STEPS, NOTES
 * and DRUMS screens below (LR_*, LS_*, LN_*, LD_*), and the card screen of plan 5b (PG_*).
 * x is the column 0..79, y the row 0..31. Used by tracks.c and cards.c to draw and by the mouse (T18) to hit-test.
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
#define LY_REC_X        70      /* REC in red while recording (milestone 3), */
#define LY_REC_Y        0
#define LY_RECDISC_X    76      /* and the red disc, 2 cells */
#define LY_CLICK_X      62      /* CLICK while the metronome is on */
#define LY_CLICK_Y      1
#define LY_SOLO_X       74      /* SOLO while any track is soloed */
#define LY_SOLO_Y       1
#define LY_RULE_Y       3       /* the thin rule under the header */
#define LY_FNAME_X      24      /* the song name under SONG: the unsaved dot, a blank, 36 characters (files_title) */
#define LY_FNAME_Y      1
#define LY_FNAME_W      38
#define LY_CNR_X        55      /* the corner left of the title: SAVING, SAVED (files_cnr), 6 cells and a blank */
#define LY_CNR_Y        0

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

/* ==== the page-card screen (spec 10.4, docs/mockups/pages.html canvas B): cards.c ==== */

/* ---- the classic status bar, row 0 (inventory W1), its rule on row 1 ---- */
#define LC_BAR_Y        0
#define LC_PLAY_X       0       /* the transport: a white triangle (playing) or a square (stopped), 2 cells */
#define LC_PLAY_W       2
#define LC_BPM_X        5       /* BPM and the tempo */
#define LC_OCT_X        14      /* OCT and the octave, when it is not 0 */
#define LC_TRACK_X      60      /* the word TRACK, then the selected track: its number in black on its colour */
#define LC_TTILE_X      66      /* 3 cells, the number in the middle */
#define LC_TTILE_W      3
#define LC_BUTTON_X     71      /* the button name (GLO, SAVE) */
#define LC_RULE_Y       1

/* ---- the card, rows 2..28: a box, its title, and four values 2 x 2 as the knobs sit, one per quarter ---- */
#define LC_CARD_Y0      2
#define LC_CARD_Y1      28
#define LC_TITLE_X      2
#define LC_TITLE_Y      3
#define LC_VRULE_X      40      /* the rules between the four quarters */
#define LC_VRULE_Y0     4
#define LC_VRULE_Y1     27
#define LC_HRULE_Y      15
#define LC_HRULE_X0     2
#define LC_HRULE_X1     77
/* Value i = 0..3 (owner O2): the label at 2 x (2 x 2 cells a character) on rows LC_LABEL_Y..+1, the value at 4 x
 * (4 x 4 cells a character) on rows LC_VALUE_Y..+3 and its unit at 2 x beside it on the lower two, each line
 * centred in the white frame, the frame centred in the quarter (columns 1..39 or 41..78, rows 4..14 or 16..27).
 * The widest, -50 CT, takes 17 of the LC_VAL_W columns inside the frame. */
#define LC_QCX(i)       (20 + 39 * ((i) & 1))     /* the middle column of the quarter */
#define LC_LABEL_Y(i)   (6 + 13 * ((i) >> 1))
#define LC_VALUE_Y(i)   (LC_LABEL_Y(i) + 3)
#define LC_VAL_W        23      /* the columns inside the frame */
#define LC_VFRAME_X0(i) (LC_QCX(i) - 12)          /* the white frame of the selected value */
#define LC_VFRAME_X1(i) (LC_QCX(i) + 12)
#define LC_VFRAME_Y0(i) (LC_LABEL_Y(i) - 1)
#define LC_VFRAME_Y1(i) (LC_VALUE_Y(i) + 4)
#define LC_HIT_VAL_X(i) LC_VFRAME_X0(i)           /* mouse hit box of value i (T18): its white frame */
#define LC_HIT_VAL_Y(i) LC_VFRAME_Y0(i)
#define LC_HIT_VAL_W    25
#define LC_HIT_VAL_H    9

/* ---- SAVE page screen (spec 10.14, docs/mockups/m4-files.html screen 6): five cards in reading order, PRESETS
 * down the left (its list wants the rows), then USER and SECTION over TOOLS and FILE ---- */
/* The PRESETS card: its box on columns 0..LC_PBOX_X1, rows LC_CARD_Y0..LC_CARD_Y1, its title at LC_TITLE_X,
 * LC_TITLE_Y; the list in one column of LC_LIST_N rows from row LC_LIST_Y, LC_COL_W cells from LC_LIST_X */
#define LC_PBOX_X1      25
#define LC_LIST_X       1
#define LC_LIST_Y       4
#define LC_LIST_ROWS    24
#define LC_LIST_N       LC_LIST_ROWS
#define LC_COL_W        24
#define LC_MARK_DX      1       /* > on the sound the track has */
#define LC_KIND_DX      2       /* the kind tag (BASS, KEYS ...) */
#define LC_NAME_DX      7       /* the name (at most 10 characters) */
/* Card k = 1..4 (USER, SECTION, TOOLS, FILE): its box, 27 x 13 cells, its title at + 2, + 1 */
#define LC_SCARD_X0(k)  (26 + 27 * (((k) - 1) & 1))
#define LC_SCARD_X1(k)  (LC_SCARD_X0(k) + 26)
#define LC_SCARD_Y0(k)  (2 + 14 * (((k) - 1) >> 1))
#define LC_SCARD_Y1(k)  (LC_SCARD_Y0(k) + 12)
/* Value i = 4 (k - 1) + q, q = 0..3 laid out 2 x 2 as the knobs sit: from column LC_SV_X(i), LC_SV_W cells, the bar
 * in its knob colour on row LC_SV_Y(i), the label on + 1, the value on + 2; its white frame one cell round them
 * (the frames of two values share a column or a row) */
#define LC_SV_X(i)      (LC_SCARD_X0(1 + ((i) >> 2)) + 2 + 12 * ((i) & 1))
#define LC_SV_Y(i)      (LC_SCARD_Y0(1 + ((i) >> 2)) + 3 + 4 * (((i) >> 1) & 1))
#define LC_SV_W         11

/* ---- the classic footer (inventory W4), its rule on row 29 ---- */
#define LC_FRULE_Y      29
#define LC_FSTEP_Y      30      /* the 64 steps of the selected track, four groups of 16 */
#define LC_FSTEP_X(j)   (1 + (j) + ((j) >> 4))
#define LC_FTEXT_Y      31      /* the engine, then the sound */
#define LC_FENGINE_X    1
#define LC_FPAGE_X      52      /* the button, the number of pages and the card title */

/* ==== the REC screens (spec 10.6, docs/mockups/m3-rec.html): rec.c ==== */
/* The header of TRACKS (LY_*), the title at 2 x in red ending at column LR_TITLE_END on rows 0..1, CLICK and SOLO
 * a row down (LR_CLICK_Y) under it. A disc or donut is centred at (X, Y) in pixels: X across (0..639), Y down
 * (0..255); its radii are in pixels across, and half as many rows down (a pixel is twice as tall as wide). */
#define LR_TITLE_END    79
#define LR_CLICK_Y      2
/* REC READY: the donut and SLOOP three lines at 2 x */
#define LR_DONUT_X      64
#define LR_DONUT_Y      74
#define LR_DONUT_RO     24
#define LR_DONUT_RI     9
#define LR_LINE_X       18
#define LR_LINE_Y(i)    (5 + 3 * (i))
/* the seven-segment digits (COUNT-IN, the FREE TAKE seconds): LR_DIG_H rows from LR_DIG_Y, TL_SOLID cells */
#define LR_DIG_Y        4
#define LR_DIG_H        9
/* COUNT-IN: the disc, the digit, a rule, COUNT-IN and ENTER: CANCEL at 2 x */
#define LR_CI_DISC_X    112
#define LR_CI_DISC_Y    69
#define LR_CI_DISC_R    28
#define LR_CI_DIG_X     24
#define LR_CI_DIG_W     8
#define LR_CI_RULE_X    37
#define LR_CI_TEXT_X    41
#define LR_CI_TEXT_Y(i) (5 + 4 * (i))
/* FREE TAKE: the disc, the seconds (tens and units), S, a rule, the bars at 4 x with BAR(S) at 2 x, the BPM at
 * 2 x with BPM, PRESS ENTER ON THE 1 at 2 x, then the footer at 2 x under a rule */
#define LR_FT_DISC_X    48
#define LR_FT_DISC_Y    69
#define LR_FT_DISC_R    20
#define LR_FT_DIG_X(i)  (13 + 7 * (i))
#define LR_FT_DIG_W     6
#define LR_FT_S_X       27
#define LR_FT_S_Y       12
#define LR_FT_RULE_X    29
#define LR_FT_BARS_X    32
#define LR_FT_BARS_Y    4
#define LR_FT_BUNIT_X   37
#define LR_FT_BUNIT_Y   5
#define LR_FT_BPM_Y     9
#define LR_FT_PRESS_X   20
#define LR_FT_PRESS_Y   13
#define LR_FT_RULE_Y    25
#define LR_FT_FOOT_Y    26
#define LR_FT_CLOSE_X   1
#define LR_FT_DROP_X    57
/* the four track rows, one row each: track k on row LR_TRK_Y(k) (FREE TAKE one lower: LR_FT_TRK_Y); the armed
 * track framed in red on the rows above and below and columns 0 and 79; a colour box, the name, the 64 steps */
#define LR_TRK_Y(k)     (16 + 2 * (k))
#define LR_FT_TRK_Y(k)  (17 + 2 * (k))
#define LR_BOX_X        1
#define LR_NAME_X       4
#define LR_NAME_W       10
#define LR_STEP_X(j)    (15 + (j))
#define LR_FRAME_X1     79
/* the dials: as the TRACKS dials (LY_DIAL_CX, LY_DLABEL_Y, LY_DVALUE_Y and the white frame), label and value */

/* ==== the SEQ layer, STEPS (spec 10.7, docs/mockups/m3-seq.html): steps.c ==== */
/* the header, rows 0..1, its rule on row LS_RULE_Y: STEPS at 2 x in the track colour, the sub line, the transport,
 * bar.beat and the tempo on row 0, TRACK and the track number (black on its colour, 3 cells) on row 1 */
#define LS_TITLE_X      0
#define LS_SUB_X        12      /* TRACK n  PAGE k/n, or LOCK <param> <value> */
#define LS_SUB_Y        1
#define LS_SUB_W        40
#define LS_PLAY_X       60      /* the transport, 2 cells */
#define LS_BARBEAT_X    63
#define LS_BPM_X        68
#define LS_TRACK_X      68
#define LS_TRACK_Y      1
#define LS_TTILE_X      74
#define LS_RULE_Y       2
/* the four blocks of 16 steps: block b from column LS_BLK_X(b), 4 x 4 tiles of LS_TILE_W x LS_TILE_H cells (the
 * last column and row of a tile hold its 2-pixel black edge, the gap to the next); 1-16 and KEY 5 over each on
 * row LS_BLABEL_Y; the white frame of the page on columns LS_BLK_X(b) - 1 and LS_BLK_X(b) + LS_BLK_W, rows
 * LS_FRAME_Y0 and LS_FRAME_Y1. A tile: the band row (the playhead, a held step; the dot of a nudge or a lock in
 * its third cell), the key letter, the label, the bottom row. */
#define LS_BLK_X(b)     (2 + 20 * (b))
#define LS_BLK_W        16
#define LS_BLABEL_Y     3
#define LS_FRAME_Y0     4
#define LS_FRAME_Y1     21
#define LS_TILE_W       4
#define LS_TILE_H       4
#define LS_TILE_X(b, i) (LS_BLK_X(b) + LS_TILE_W * ((i) & 3))
#define LS_TILE_Y(i)    (5 + LS_TILE_H * ((i) >> 2))
#define LS_KEY_DY       1
#define LS_LABEL_DY     2
/* the four dials, label and value (no ring, as on REC), the white frame on columns LS_DIAL_CX(k) - 7 .. + 6, rows
 * LS_DFRAME_Y0 .. LS_DFRAME_Y1, under the rule on row LS_DRULE_Y */
#define LS_DRULE_Y      22
#define LS_DIAL_CX(k)   (7 + 14 * (k))
#define LS_DFRAME_Y0    23
#define LS_DLABEL_Y     25
#define LS_DVALUE_Y     26
#define LS_DFRAME_Y1    28
/* the panel at the right, beyond the rule on column LS_PRULE_X: no step held, LOCKS, FILL STEPS and NUDGED on rows
 * LS_PANEL_Y(0..2), each value at + LS_PANEL_VDX; a step held, LOCK on row LS_PANEL_Y(0) with its parameter at
 * + LS_LPAR_DX and its value at + LS_LVAL_DX, FILL on row LS_FILL_Y with its value at + LS_LPAR_DX (each framed
 * in white when it is the value in the frame), then STEP n and LOCKS ON IT n on the two rows after */
#define LS_PRULE_X      57
#define LS_PANEL_X      59
#define LS_PANEL_W      21
#define LS_PANEL_Y(i)   (24 + 2 * (i))
#define LS_PANEL_VDX    12
#define LS_LPAR_DX      6
#define LS_LPAR_W       5
#define LS_LVAL_DX      13
#define LS_LVAL_W       7
#define LS_FILL_Y       27
#define LS_FILL_W       10
#define LS_HELP_Y       31

/* ==== SEQ NOTES and PATTERN (spec 10.8, docs/mockups/m3-notes.html): notes.c ==== */
/* The classic status bar and its rule, and the classic footer, as the page cards (LC_*). The NOTES card box on rows
 * LN_BOX_Y0..LN_BOX_Y1, columns 0..79: the title on LN_LABEL_Y; value k (0..3) in the white frame of columns
 * LN_VAL_X(k) .. + LN_VAL_W - 1, rows LN_BOX_Y0 (on the box edge) .. LN_VFRAME_Y1, its label on LN_LABEL_Y and its
 * value and unit on LN_VALUE_Y from the column after the frame edge. The playhead cap on LN_CAP_Y, the roll on rows
 * LN_ROLL_Y.., 64 cells from LN_ROLL_X (step j of the view: cell j at zoom 64), the C names in the gutter from
 * LN_GUTTER_X, the range and the zoom on LN_RANGE_Y under it. The sheet beyond the rule on column LN_SRULE_X: item i
 * framed on columns LN_SHEET_X .. + LN_SHEET_W - 1, rows LN_SFRAME_Y(i) .. + 3 (the frames of two items share a
 * row; the last one is on the box edge), its label on + 1 and its value on + 2. */
#define LN_BOX_Y0       2
#define LN_TITLE_X      2
#define LN_LABEL_Y      3
#define LN_VALUE_Y      4
#define LN_VFRAME_Y1    5
#define LN_VAL_X(k)     (9 + 14 * (k))
#define LN_VAL_W        14
#define LN_CAP_Y        6
#define LN_ROLL_X       4
#define LN_ROLL_Y       7
#define LN_ROLL_W       64
#define LN_ROLL_H       15
#define LN_GUTTER_X     1
#define LN_RANGE_Y      22
#define LN_BOX_Y1       23
#define LN_SRULE_X      68
#define LN_SHEET_X      69
#define LN_SHEET_W      10
#define LN_SFRAME_Y(i)  (5 + 3 * (i))
/* The PATTERN card box on rows LN_PBOX_Y0..LN_PBOX_Y1: value k in the frame of columns LN_PVAL_X(k) .. + LN_PVAL_W
 * - 1, rows LN_PBOX_Y0 (on the box edge) .. LN_PFRAME_Y1; the 64 steps as bars, two a cell, on 32 cells from
 * LN_BARS_X: the upper part on LN_PLABEL_Y, the lower (a bar, or a dot for an empty step) on LN_PVALUE_Y, the
 * playhead mark on LN_PFRAME_Y1 */
#define LN_PBOX_Y0      24
#define LN_PLABEL_Y     25
#define LN_PVALUE_Y     26
#define LN_PFRAME_Y1    27
#define LN_PBOX_Y1      28
#define LN_PVAL_X(k)    (10 + 9 * (k))
#define LN_PVAL_W       9
#define LN_BARS_X       47

/* ==== DRUMS (spec 10.9, docs/mockups/m3-drums.html): drums.c ==== */
/* The header of TRACKS (LY_*), with the kit style as the title in orange, right-aligned in the LD_TITLE_W cells
 * from LY_TITLE_X on row 0; REC in red on row LD_REC_Y. The title band on rows LD_BAND_Y..+1: the kit tile (4 x 2
 * cells, its number on the first row), the kit name at 2 x from LD_KNAME_X (up to LD_KNAME_N characters), GRID KIT
 * SOUND from LD_WORDS_X and PAGE k/n under them, TRACK, the track tile (3 cells) and DRUMS from LD_TRACK_X; its rule
 * on row LD_BRULE_Y to the sheet, white over the 16 steps the keys reach (the page). */
#define LD_TITLE_W      18
#define LD_REC_X        74
#define LD_REC_Y        2
#define LD_BAND_Y       4
#define LD_KTILE_W      4
#define LD_KNAME_X      5
#define LD_KNAME_N      8
#define LD_WORDS_X      24
#define LD_TRACK_X      54
#define LD_TTILE_X      60
#define LD_TNAME_X      64
#define LD_BRULE_Y      6
/* The 16 lanes, lane l on row LD_LANE_Y + l: its marker (the selected lane orange, a changed sound a small square)
 * in column LD_MARK_X, its name in the LD_NAME_W cells from LD_NAME_X, step j in column LD_STEP_X + j (the four
 * groups of 16 parted by a G3 line on the last pixel of steps 15, 31 and 47: no cell is free for a gap) */
#define LD_LANE_Y       7
#define LD_MARK_X       0
#define LD_NAME_X       1
#define LD_NAME_W       5
#define LD_STEP_X       6
/* The sheet beyond the rule on column LD_SRULE_X, rows LD_BAND_Y..LD_LANE_Y + 15: item i (RATCHET, NUDGE, FILL,
 * MOVE, COPY, DELETE) framed on columns LD_SHEET_X .. + LD_SHEET_W - 1, rows LD_SFRAME_Y(i) .. + 3 (the frames of
 * two items share a row), its label on + 1 and its value on + 2 */
#define LD_SRULE_X      70
#define LD_SHEET_X      71
#define LD_SHEET_W      9
#define LD_SFRAME_Y(i)  (4 + 3 * (i))
/* The three dial groups (GRID, KIT, SOUND) under the rule on row LD_DRULE_Y, parted by rules on the columns
 * LD_GRULE_X(0), LD_GRULE_X(1) from row LD_GTITLE_Y down to LD_DFRAME_Y1: the group titles on LD_GTITLE_Y; value k
 * (0..11) framed on rows LD_DFRAME_Y0..LD_DFRAME_Y1 from column LD_DVAL_X(k), LD_DVAL_W(k) cells wide (the frames of
 * two values of a group share a column), its label on LD_DLABEL_Y and its value on LD_DVALUE_Y, centred inside.
 * REVERB is the one label of six letters: its frame is a cell wider. */
#define LD_DRULE_Y      23
#define LD_GTITLE_Y     24
#define LD_DFRAME_Y0    25
#define LD_DLABEL_Y     26
#define LD_DVALUE_Y     27
#define LD_DFRAME_Y1    28
#define LD_GRULE_X(g)   (26 + 27 * (g))
#define LD_GRP_X(g)     (1 + 26 * (g) + ((g) == 2))   /* the first frame column of group g: 1, 27, 54 */
#define LD_DVAL_X(k)    (LD_GRP_X((k) >> 2) + 6 * ((k) & 3) + ((k) == 7))
#define LD_DVAL_W(k)    ((k) == 6 ? 8 : 7)
#define LD_HELP_Y       31

/* ==== the ERASE layer (spec 10.10, docs/mockups/m3-edit.html): erase.c ==== */
/* The header (ERASE at 2 x in red, the sub line, the transport, bar.beat, the tempo, the track), its rule and the
 * dials (SHIFT, LENGTH, TRANSP: label and value in the white frame) are those of STEPS (LS_*). The key area, rows
 * LE_AREA_Y0..LE_AREA_Y1, between the two rules. */
#define LE_AREA_Y0      3
#define LE_AREA_Y1      21
/* A synth track: the piano rows, row r (0 lower: Z S X .., 1 upper: Q 2 W ..). Its seven white keys from column
 * LE_WKEY_X(w), rows LE_WROW_Y(r)..+3, LE_WKEY_W cells (the last one the 2-pixel black edge, the gap to the next
 * key); its five black keys over them, rows LE_BROW_Y(r)..+3, LE_BKEY_W cells centred on the edge before white key
 * w (LE_BKEY_X(w)). A white key: the band row, the note on + LE_NOTE_DY (centred), the key letter on + LE_LET_DY
 * (first cell), the bottom row; a black key the same inside its outline (the note from its second cell). UPPER ROW
 * with the octave and LOWER ROW from column LE_ROWLBL_X on the first row of the black keys of their row. */
#define LE_WKEY_W       6
#define LE_BKEY_W       5
#define LE_KEY_H        4
#define LE_WKEY_X(w)    (1 + LE_WKEY_W * (w))
#define LE_BKEY_X(w)    (LE_WKEY_X(w) - 2)
#define LE_WROW_Y(r)    ((r) ? 8 : 17)
#define LE_BROW_Y(r)    (LE_WROW_Y(r) - LE_KEY_H)
#define LE_NOTE_DY      1
#define LE_LET_DY       2
#define LE_ROWLBL_X     46
/* The drum track: pad i (lane i, the key 1 2 3 4 / Q W E R / A S D F / Z X C V) from column LE_PAD_X(i), rows
 * LE_PAD_Y(i)..+3, LE_PAD_W cells (the last one its edge): the band row, the key letter (first cell) and OFF
 * (centred, a muted sound in MUTE mode) on + LE_NOTE_DY, the name (centred) on + LE_LET_DY, the bottom row. What the
 * double block does beyond the rule on column LE_PRULE_X, from column LE_PANEL_X, rows LE_PANEL_Y(i). */
#define LE_PAD_W        12
#define LE_PAD_X(i)     (1 + LE_PAD_W * ((i) & 3))
#define LE_PAD_Y(i)     (4 + LE_KEY_H * ((i) >> 2))
#define LE_PRULE_X      50
#define LE_PANEL_X      52
#define LE_PANEL_W      28
#define LE_PANEL_Y(i)   (4 + (i))
#define LE_HELP_Y       31

/* ==== the SAVE layer (spec 10.12, docs/mockups/m4-files.html screen 1): savel.c ==== */
/* The header: SONG at 2 x (as SLOOP names the layer) from column LV_TITLE_X, rows 0..1; the sub line (PLAY  STORE,
 * SONG MODE, SONG REC, or the quick chain CHAIN A B B C) at LV_SUB_X; the song name, after the unsaved dot and a
 * blank, at LV_NAME_X; the tempo on row 0 and STOPPED or PLAYING on row LV_PLAY_Y from column LV_BPM_X; the rule
 * on row LV_RULE_Y. SONG has the same header (song.c). */
#define LV_TITLE_X      0
#define LV_SUB_X        10
#define LV_SUB_Y        1
#define LV_SUB_W        21
#define LV_NAME_X       32
#define LV_NAME_Y       1
#define LV_NAME_W       34      /* the dot, a blank, 32 characters of the name */
#define LV_BPM_X        68
#define LV_PLAY_Y       1
#define LV_RULE_Y       2
#define LV_CNR_X        60      /* the corner: SAVING, SAVED (files_cnr), 6 cells on row 0 */
/* Tile i (0..15: 1 2 3 4 / Q W E R / A S D F / Z X C V) from column LV_TILE_X(i), rows LV_TILE_Y(i)..+3,
 * LV_TILE_W cells with a blank column and a blank row between tiles: the band row (the next section, the colour of
 * a row), the key letter on + LV_KEY_DY (first cell), the label on + LV_LABEL_DY (centred), a blank row. The panel
 * beyond the rule on column LV_PRULE_X, from column LV_PANEL_X, rows LV_PANEL_Y(i). Under the rule on row
 * LV_DRULE_Y the section playing as dial 1 of four centred on LV_DIAL_CX (label and value on the rows of STEPS,
 * LS_DLABEL_Y and LS_DVALUE_Y). */
#define LV_TILE_W       11
#define LV_TILE_H       4
#define LV_TILE_X(i)    (1 + 12 * ((i) & 3))
#define LV_TILE_Y(i)    (3 + 5 * ((i) >> 2))
#define LV_KEY_DY       1
#define LV_LABEL_DY     2
#define LV_PRULE_X      50
#define LV_PANEL_X      52
#define LV_PANEL_W      28
#define LV_PANEL_Y(i)   (3 + (i))
#define LV_DRULE_Y      22
#define LV_DIAL_CX      10
#define LV_HELP_Y       31

/* ==== SONG (spec 10.13, docs/mockups/m4-files.html screen 2): song.c ==== */
/* The header and its rule are those of the SAVE layer (LV_*). Entry i (0..15) on row LG_ENTRY_Y(i): the cursor
 * marker at LG_MARK_X, its number (2 cells) at LG_NUM_X, its section tile (LG_SEC_W cells, the letter in the
 * middle) at LG_SEC_X, its length as a bar from LG_BAR_X (a cell for two bars, 1..32 cells) with the playhead
 * progress under it, and the bars after a blank; the marker of the entry playing at LG_PLAY_X. The sections from
 * column LG_PANEL_X: SECTIONS on row LG_PANEL_Y, then a swatch and the state of section k on row LG_SW_Y(k). The
 * four dials ENTRY SECTION BARS LENGTH centred on LG_DIAL_CX(k), label and value in the white frame on the rows of
 * STEPS (LS_DFRAME_Y0 .. LS_DFRAME_Y1), under the rule on row LV_DRULE_Y. */
#define LG_ENTRY_Y(i)   (3 + (i))
#define LG_MARK_X       0
#define LG_NUM_X        1
#define LG_SEC_X        5
#define LG_SEC_W        3
#define LG_BAR_X        10
#define LG_PLAY_X       77
#define LG_PANEL_X      54
#define LG_PANEL_Y      3
#define LG_SW_Y(k)      (5 + (k))
#define LG_DIAL_CX(k)   (10 + 20 * (k))
#define LG_HELP_Y       31

/* ==== OPEN (spec 10.16, docs/mockups/m4-files.html screen 3): open.c ==== */
/* The header is that of the SAVE layer (LV_*): OPEN at 2 x, the folder as the sub line from LV_SUB_X, then n SHOWN
 * from LO_SHOWN_X when the list stopped short, the tempo; its rule on LV_RULE_Y. The headings on row LO_HEAD_Y: NAME
 * from column 1, SECTIONS at LO_SEC_X, SAVED at LO_DATE_X, the sort at LO_SORT_X. File row i (0..LO_ROWS - 1) on row
 * LO_ROW_Y(i): the name from column 1 (up to 40 characters), OPEN at LO_MARK_X for the open song, the four sections
 * from LO_SEC_X (a cell each, two apart; a ? for a header that does not read), the date at LO_DATE_X (with a clock
 * only). The count on row LO_COUNT_Y; under the rule on LV_DRULE_Y the file under the cursor: its name on row
 * LO_PANEL_Y, its sections two rows down, what ENTER does two more down; the key-help line on LV_HELP_Y. */
#define LO_SHOWN_X      29
#define LO_HEAD_Y       3
#define LO_ROW_Y(i)     (4 + (i))
#define LO_ROWS         16
#define LO_MARK_X       43
#define LO_SEC_X        48
#define LO_DATE_X       60
#define LO_SORT_X       72
#define LO_COUNT_Y      20
#define LO_PANEL_Y      24

/* ==== SAVE AS (spec 10.17, docs/mockups/m4-files.html screen 4): saveas.c ==== */
/* The header is that of OPEN (open_top): SAVE AS at 2 x, the folder as the sub line from LA_SUB_X, the tempo; its
 * rule on LV_RULE_Y. NAME on row LA_LABEL_Y; the field in the white frame on rows LA_BOX_Y .. LA_BOX_Y + 2, columns 1
 * .. LA_BOX_X1: the name on row LA_NAME_Y from column LA_NAME_X, the cursor a cell in black on white (the character
 * after it, or a blank past the end), the length n/32 at LA_LEN_X; what ENTER does on row LA_NOTE_Y; SONGS IN THE
 * FOLDER on row LA_HEAD_Y, then the names (as OPEN lists them) from row LA_LIST_Y, LA_LIST_ROWS a column, in
 * LA_LIST_COLS columns LA_LIST_W apart from column 1 (up to LA_LIST_W - 1 characters each), the open song in G4; the
 * key-help line on LV_HELP_Y. */
#define LA_SUB_X        16
#define LA_LABEL_Y      4
#define LA_BOX_Y        5
#define LA_BOX_X1       36
#define LA_NAME_Y       6
#define LA_NAME_X       3
#define LA_LEN_X        38
#define LA_NOTE_Y       9
#define LA_HEAD_Y       11
#define LA_LIST_Y       12
#define LA_LIST_ROWS    18
#define LA_LIST_COLS    2
#define LA_LIST_W       40

/* ==== PUNCH and MIX (spec 10.19, docs/mockups/m5-performance.html screens 1 and 4): lpunch.c, lmix.c ==== */
/* The header: the title at 2 x (PUNCH orange, MIX white) on rows 0..1, the sub line on row LP_SUB_Y from LP_SUB_X,
 * FADE and its value on row 0 (PUNCH), the transport, bar.beat, the tempo, TRACK and the track tile as STEPS has them
 * (LS_PLAY_X, LS_BARBEAT_X, LS_BPM_X, LS_TRACK_X, LS_TTILE_X); the rule on row LP_RULE_Y. */
#define LP_SUB_X        12
#define LP_SUB_Y        1
#define LP_SUB_W        36
#define LP_FADE_X       50      /* FADE, its value at LP_FADEV_X (up to 2 digits) */
#define LP_FADEV_X      55
#define LP_RULE_Y       2
/* A tile, LP_TILE_H rows from LP_TILE_Y(r) for row r = 0..3 with a blank row between: the band row (a row colour, a
 * state), the key letter on + LP_KEY_DY (first cell; a black tile second, inside its outline), the label on
 * + LP_LABEL_DY (centred), the bottom row.
 * PUNCH: white tile i (0..15: 1 2 3 4 / Q W E R / A S D F / Z X C V) from column LP_WTILE_X(i), LP_WTILE_W cells;
 * black tile j (0..10: 5 6 7 / T Y U / G H J / B N) from column LP_BTILE_X(j), row j / 3, LP_BTILE_W cells with its
 * G2 outline; the rule between the blocks on column LP_VRULE_X.
 * MIX: tile i (0..15) from column LP_MTILE_X(i), LP_MTILE_W cells (the SAVE layer tiles, LV_*). */
#define LP_TILE_H       4
#define LP_TILE_Y(r)    (3 + 5 * (r))
#define LP_KEY_DY       1
#define LP_LABEL_DY     2
#define LP_WTILE_X(i)   (1 + 10 * ((i) & 3))
#define LP_WTILE_W      9
#define LP_BTILE_X(j)   (44 + 12 * ((j) % 3))
#define LP_BTILE_W      11
#define LP_VRULE_X      42
#define LP_MTILE_X(i)   (1 + 12 * ((i) & 3))
#define LP_MTILE_W      11
/* The four dials under the rule on row LP_DRULE_Y: dial k centred on the left edge of column LP_DIAL_CX(k), label
 * and value on the rows of STEPS (LS_DLABEL_Y, LS_DVALUE_Y), the white frame on columns LP_DIAL_CX(k) - 7 .. + 6,
 * rows LS_DFRAME_Y0 .. LS_DFRAME_Y1 (as SONG) */
#define LP_DRULE_Y      22
#define LP_DIAL_CX(k)   (10 + 20 * (k))
#define LP_HELP_Y       31

/* ==== ROLL and KEY (spec 10.19 rows 143, 149, docs/mockups/m5-performance.html screens 2 and 3): lroll.c, lkey.c,
 * keybed.c ==== */
/* The header, its rules, the dials and the help line are those of PUNCH (LP_*). The keys are those of ERASE (LE_*,
 * keybed.h): the piano rows, the white keys of the upper row from row LK_UPPER_Y and of the lower row from row
 * LK_LOWER_Y (each with its black keys LE_KEY_H rows above), or the 16 pads at LE_PAD_X, LE_PAD_Y. ROLL: beyond the
 * rule on column LK_PRULE_X (rows LK_RULE_Y0 .. LE_AREA_Y1 - 1), RATE and its value on row LK_RATE_Y from column
 * LK_PANEL_X, two notes on rows LK_NOTE_Y(0..1). */
#define LK_UPPER_Y      LE_WROW_Y(1)
#define LK_LOWER_Y      LE_WROW_Y(0)
#define LK_PRULE_X      50
#define LK_RULE_Y0      4
#define LK_PANEL_X      52
#define LK_PANEL_W      28
#define LK_RATE_Y       4
#define LK_NOTE_Y(i)    (6 + (i))

/* ==== the card screen of plan 5b (spec 10.20, docs/mockups/m5b-sound.html screens 1-7 and 9): pages.c ==== */
/* One layout per button and card count: the button (SLG_B_*), the count, then each card as PG_CARD. A card is its box
 * x0..x1, y0..y1 (its title on the top border y0), its scale (PG_SC_*), and its graph: PG_G_RIGHT takes the
 * columns gp..x1 - 1 beside the values, PG_G_BELOW the rows gp..y1 - 1 under them, PG_G_NONE none (gp 0). The values
 * take the rest of the inside of the box, 2 x 2 (a card of one value: all of it). The cards of a layout cover rows
 * 2..28 and columns 0..79 (pages.h: a new layout draws over the old one). The table ends with PG_END.
 * Where the mockup could not be kept (the owner sees these at O1): the titles sit in the top border, which gives
 * EDIT and GLO the row their big and medium cards need (the 4 x 6 text is 3 rows tall); FX keeps its card order and
 * widths per row but in two rows of cards, not three (three rows of 2 x 2 medium values need 30 rows, there are
 * 27); no rules between the quarters (a rule needs a column and a row the dense cards do not have). */
#define PG_SC_BIG   0           /* label medium, value big (unscii 4 x), unit medium: the cards of 2-card screens and */
                                /* the top cards of EDIT and GLO */
#define PG_SC_MED   1           /* label small, value medium (4 x 6 font), unit small */
#define PG_SC_MED2  2           /* label, value and unit medium: LFO DEST, FILTER, INSERT 2 (mockup style M2) */
#define PG_G_NONE   0
#define PG_G_RIGHT  1
#define PG_G_BELOW  2
#define PG_CARD(x0, y0, x1, y1, sc, g, gp) x0, y0, x1, y1, (sc) | ((g) << 4), gp
#define PG_CARD_LEN 6
#define PG_END      0xFF
/* ENV, SEL, ARP: two tall cards; ENV and SEL draw their graph under the values (mockup screens 1, 4, 6) */
#define PG_ENV_2  0, 2, PG_CARD(0, 2, 45, 28, PG_SC_BIG, PG_G_BELOW, 21), \
  PG_CARD(46, 2, 79, 28, PG_SC_BIG, PG_G_NONE, 0)
#define PG_SEL_2  3, 2, PG_CARD(0, 2, 39, 28, PG_SC_BIG, PG_G_BELOW, 21), \
  PG_CARD(40, 2, 79, 28, PG_SC_BIG, PG_G_BELOW, 21)
#define PG_ARP_2  5, 2, PG_CARD(0, 2, 39, 28, PG_SC_BIG, PG_G_NONE, 0), PG_CARD(40, 2, 79, 28, PG_SC_BIG, PG_G_NONE, 0)
/* LFO: LFO and LFO 2 stacked on the left, their wave beside the values; LFO DEST on the right (mockup screen 2) */
#define PG_LFO_3  1, 3, PG_CARD(0, 2, 53, 15, PG_SC_MED, PG_G_RIGHT, 30), \
  PG_CARD(0, 16, 53, 28, PG_SC_MED, PG_G_RIGHT, 30), PG_CARD(54, 2, 79, 28, PG_SC_MED2, PG_G_NONE, 0)
/* FX: FX (its sends), FILTER, SLICER (its pattern) on top; INSERT, INSERT 2, DLY and REV/CHO under them (mockup
 * screen 3, its second and third rows side by side). On the drum track FX goes and SLICER takes its place (mockup
 * screen 9). */
#define PG_FX_ROW2 PG_CARD(0, 15, 24, 28, PG_SC_MED, PG_G_NONE, 0), PG_CARD(25, 15, 36, 28, PG_SC_MED2, PG_G_NONE, 0), \
  PG_CARD(37, 15, 56, 28, PG_SC_MED, PG_G_NONE, 0), PG_CARD(57, 15, 79, 28, PG_SC_MED, PG_G_NONE, 0)
#define PG_FX_7   2, 7, PG_CARD(0, 2, 27, 14, PG_SC_MED, PG_G_RIGHT, 18), \
  PG_CARD(28, 2, 41, 14, PG_SC_MED2, PG_G_NONE, 0), PG_CARD(42, 2, 79, 14, PG_SC_MED, PG_G_RIGHT, 62), PG_FX_ROW2
#define PG_FX_6   2, 6, PG_CARD(0, 2, 15, 14, PG_SC_MED2, PG_G_NONE, 0), \
  PG_CARD(16, 2, 79, 14, PG_SC_MED, PG_G_RIGHT, 47), PG_FX_ROW2
/* EDIT and GLO: two big cards on top (EDIT: the engine pages), the medium ones under them (mockup screens 5, 5b, 7) */
#define PG_TOP2   PG_CARD(0, 2, 39, 18, PG_SC_BIG, PG_G_NONE, 0), PG_CARD(40, 2, 79, 18, PG_SC_BIG, PG_G_NONE, 0)
#define PG_BOT3   PG_CARD(0, 19, 26, 28, PG_SC_MED, PG_G_NONE, 0), PG_CARD(27, 19, 53, 28, PG_SC_MED, PG_G_NONE, 0), \
  PG_CARD(54, 19, 79, 28, PG_SC_MED, PG_G_NONE, 0)
#define PG_EDIT_5 4, 5, PG_TOP2, PG_BOT3
#define PG_EDIT_4 4, 4, PG_TOP2, PG_CARD(0, 19, 39, 28, PG_SC_MED, PG_G_NONE, 0), \
  PG_CARD(40, 19, 79, 28, PG_SC_MED, PG_G_NONE, 0)
#define PG_GLO_5  6, 5, PG_TOP2, PG_BOT3
#define PG_LAYOUTS PG_ENV_2, PG_LFO_3, PG_FX_7, PG_FX_6, PG_SEL_2, PG_EDIT_5, PG_EDIT_4, PG_ARP_2, PG_GLO_5, PG_END

#endif
