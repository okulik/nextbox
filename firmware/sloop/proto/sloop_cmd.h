/* SPDX-License-Identifier: GPL-3.0-only */
/* The SLOOP command set: the ops the Next app puts on the NBNX command ring (platform proto/nbnx.h) and the engine
 * answers through its command hook. Shared by the Z80 app (z88dk) and the Pi engine: plain C, no includes, and no
 * apostrophes anywhere in this file.
 *
 * Each entry is seq, op, a0..a4, sum; the arguments below are the bytes a0..a4. An i16 is two argument bytes,
 * little-endian (low byte first). A track, a mode or an id out of range is answered NBNX_RS_BADARG and changes
 * nothing. Ids are SLOOP ids (sloop_ids.h); only the ids sloop_ids.h names are taken (a whitelist).
 *
 *   SLC_TRANSPORT  a0: SLC_TR_STOP, SLC_TR_PLAY or SLC_TR_TOGGLE. In song mode a song with an empty section does not
 *                  start (EMPTY SECTION: REC).
 *   SLC_SELECT     a0: track 0..3; a1 is ignored. The solos stay as they are (SLC_SOLO sets them). Recording
 *                  follows the track selected (SLOOP rec_follow); another track lets go of the held steps and
 *                  erase keys.
 *   SLC_GLOBAL     a0: id (SL_G_*); a1: mode; a2..a3: i16 value. Clamped to the range of the id.
 *   SLC_PARAM      a0: track 0..3; a1: id (SL_P_*); a2: mode; a3..a4: i16 value. Clamped to the range of the id.
 *                  SL_P_SCALE is the scale of the song, as SLOOP sets it in the scale layer: whatever track is named,
 *                  it sets tracks 0..2 (ADD from the value of track 0), not the drum track. The drum track refuses
 *                  SL_P_CHORD, SL_P_QUANT and SL_P_TRANS. On track 3, SL_P_LEVEL is the drum level SL_G_DRLVL
 *                  (the same byte as SLC_GLOBAL SL_G_DRLVL, and in SLS_T_LEVEL).
 *   SLC_SOUND      a0: track 0..3; a1: mode; a2..a3: i16 value. Tracks 0..2: a preset bank row (sloop_bank.h,
 *                  0..SLB_N-1); track 3: a drum kit (0..SL_NKITS-1). SET takes a row or kit in range, ADD wraps.
 *   SLC_NEW        no arguments: a new project (SLOOP TOOLS > NEW).
 *   SLC_SOLO       a0: the soloed tracks, bit k = track k (bits 4..7 zero).
 *   SLC_VIEW       a0: the screen the app shows (SLV_*); a1: the DRUMS group (SLV_D_*) on SLV_DRUMS, the button
 *                  (SLG_B_ENV..SLG_B_GLO, sloop_page.h) on SLV_PAGES, 0 on the other screens.
 *                  Another screen lets go of the held steps and erase keys and opens a new undo session for the
 *                  layer edits (one opening of a layer is one undo); another DRUMS group or page button alone does
 *                  neither (the GRID keys hold nothing). The state block echoes both (SLS_VIEW, SLS_VGROUP).
 *                  SLV_PUNCH and SLV_ROLL hold their layer open, as a SLOOP layer locked open; leaving one lets go of
 *                  every key held in it, so the punch, the throws and the rolls end, as letting go of FX or ARP does.
 *                  While SLV_PUNCH is the view the throws follow the hold keys (SLK_H0 REV THROW, SLK_H1 ECHO THROW),
 *                  one down as it opens too.
 *                  Leaving SLV_MIX ends a fill held there (its key up may never come); a fill armed for the next bar
 *                  stays.
 *   SLC_REC        a0: SLR_TOGGLE (the REC key: arm when stopped, record at once when playing, off again),
 *                  SLR_CLOSE (close the free take: the loop and its tempo), SLR_DROP (drop the free take).
 *                  SLR_CLOSE and SLR_DROP do nothing while no free take runs; SLR_TOGGLE does nothing while one runs.
 *   SLC_EDIT       a0: a field (SLE_*); a1: mode; a2..a3: i16 value. On the selected track. A field that does not
 *                  apply now (the REC fields while REC is not armed and waiting, the NOTES, DRUMS and ERASE
 *                  fields off SLV_NOTES, SLV_DRUMS and SLV_ERASE) changes nothing.
 *   SLC_UNDO       a0: 0 undo, 1 redo (one level, as SLOOP has).
 *   SLC_CLEAR      a0: track 0..3. Clears its pattern; undo brings it back.
 *   SLC_STEP       a0: step 0..63 of the selected track; a1: 1 down, 0 up (a step key of the SEQ layer, SLOOP
 *                  step_down / step_up). Down on an empty step sets it (synth: the pen, the notes played last;
 *                  drums: the pen lane at NORM); down on a set step marks it to clear when it goes up, unless an
 *                  edit touches it while held. Up to 4 steps are held at once (a fifth down does nothing). A step
 *                  at or past the track length is answered NBNX_RS_BADARG. Only on SLV_STEPS: on another screen
 *                  it does nothing.
 *   SLC_GRID       a0: step 0..63 of the drum track (a key of the DRUMS GRID, SLOOP grid_key): the pen lane at the step
 *                  goes on (NORM) or off; a step left empty loses its locks, nudge and fill condition. The grid cursor
 *                  moves to the step. Each key is one undo. Only on SLV_DRUMS with the group SLV_D_GRID and the drum
 *                  track selected, and inside its length: else NBNX_RS_BADARG.
 *   SLC_ERASE      retired (plan 5a): answered NBNX_RS_BADOP. The ERASE keys are key events (below, SLK_L_ERASE);
 *                  ERASED says a key took something out.
 *   SLC_SECTION    a0: SLS_SEC_* (below); a1: the section 0..3 (A..D); a2: SLS_SEC_STORE only, 0 or 1 (below),
 *                  ignored by the others. SLOOP ui_layers.c LY_SONG and the SECTION page.
 *   SLC_SONG       a0: SLG_* (below). SLOOP ui_layers.c LY_SONG keys 13 and 14, and the SONG screen (ui_song.c).
 *   SLC_TOOL       a0: SLT_* (below). SLOOP TOOLS (ui_input.c, the GO values). The Pi does not ask AGAIN for these:
 *                  the Next asks first (its GO, and AGAIN: NEW SONG).
 *   SLC_USER       a0: SLU_* (below); a1: the user slot 0..31 (U01..U32). On the selected track, as SLOOP USER page
 *                  (upreset.c up_ui). The Pi does not ask AGAIN: the Next asks first.
 *   SLC_FAV        a0: 1 add, 0 remove: the sound of the selected track as a favourite (SLOOP 2.7, ui.c fav_toggle).
 *                  FAV ADDED, FAV: ALREADY, FAVS FULL (16), FAV REMOVED; the drum track, a sound in no bank row
 *                  and not a user sound, or a remove of one not there do nothing.
 *   SLC_FILE       a0: SLF_* (below). The song and settings images (spec 10.5) through the platform file area.
 *   SLC_PAGE       a0: the button (SLG_B_*, sloop_page.h); a1: the value, card x 4 + place, as the page image of
 *                  the button lays them out; a2: the steps, an i8 (-127..-1, 1..127); a3..a4 zero. A knob turn on a
 *                  page card (SLOOP ui_input.c edit_param, without MIDI LEARN and accel): the value moves by the
 *                  steps, clamped to its range; a name list (ENV SYNC note values, INSERT BITS and RATE) moves one
 *                  name a step. A card of the track acts on the selected track, a global card (SLG_CF_GLOBAL) on
 *                  the song. NBNX_RS_BADARG for a bad button or value, an empty place (SLG_VF_EMPTY), an action row
 *                  (SLG_VF_ACTION), a page not shown for the selected track (ENV on the drum track), or steps 0
 *                  or -128. The page image (bulk slot SLG_SLOT) follows at once. On HOME a setting moves as in the
 *                  SLOOP menu (ui_menu.c mi_set): by the sign of the steps, one value an op; COLOR goes round,
 *                  FILTER RESO stops at 0 and 10, STEP ADVANCE and DRUM PREVIEW are ON by a plus, OFF by a minus.
 *                  The HOME settings are kept in the settings image (SLS_CFG_CHG), not in the song.
 * The change counters (sloop_state.h SLS_CHG, SLS_CFG_CHG): every op that changes the song moves SLS_CHG, every op
 * that changes the user sounds, favourites or HOME settings moves SLS_CFG_CHG (sloop_state.h says which).
 * Messages (SLOOP words, in the state block) say what an op did: UNDO, NOTHING TO UNDO, REC OFF, TRACK 2 CLEARED. */
#ifndef SLOOP_CMD_H
#define SLOOP_CMD_H

#define SLC_TRANSPORT 0x10
#define SLC_SELECT    0x11
#define SLC_GLOBAL    0x12
#define SLC_PARAM     0x13
#define SLC_SOUND     0x14
#define SLC_NEW       0x15
#define SLC_SOLO      0x16
#define SLC_VIEW      0x17
#define SLC_REC       0x18
#define SLC_EDIT      0x19
#define SLC_UNDO      0x1A
#define SLC_CLEAR     0x1B
#define SLC_STEP      0x1C
#define SLC_GRID      0x1D
#define SLC_ERASE     0x1E   /* retired: answered NBNX_RS_BADOP, the op reserved */
#define SLC_SECTION   0x1F
#define SLC_SONG      0x20
#define SLC_TOOL      0x21
#define SLC_USER      0x22
#define SLC_FAV       0x23
#define SLC_FILE      0x24
#define SLC_PAGE      0x25

#define SLC_TR_STOP   0
#define SLC_TR_PLAY   1
#define SLC_TR_TOGGLE 2

#define SLC_MODE_SET  0   /* the value */
#define SLC_MODE_ADD  1   /* the current value plus the value */

/* SLC_VIEW screens */
#define SLV_TRACKS    0   /* TRACKS (and the visualiser) */
#define SLV_CARDS     1   /* a page screen of cards: the pages of SAVE (PRESETS, USER, SECTION, TOOLS) */
#define SLV_REC       2   /* REC READY, COUNT-IN, FREE TAKE */
#define SLV_STEPS     3   /* the SEQ layer */
#define SLV_NOTES     4   /* SEQ NOTES */
#define SLV_DRUMS     5   /* DRUMS */
#define SLV_ERASE     6   /* the ERASE layer */
#define SLV_SAVE      7   /* the SAVE layer: closing it plays the quick chain (SLC_SECTION) */
#define SLV_SONG      8   /* SONG */
#define SLV_OPEN      9   /* OPEN, the file browser */
#define SLV_SAVEAS    10  /* SAVE AS */
#define SLV_PUNCH     11  /* the PUNCH layer (SLOOP FX): its keys come with SLK_L_FX */
#define SLV_ROLL      12  /* the ROLL layer (SLOOP ARP): its keys come with SLK_L_ROLL */
#define SLV_KEY       13  /* the KEY layer (SLOOP SEL, the scale layer): its keys come with SLK_L_SCALE */
#define SLV_MIX       14  /* the MIX layer (SLOOP GLO): its keys come with SLK_L_MIX */
#define SLV_PAGES     15  /* a sound page button (a1: SLG_B_ENV..SLG_B_GLO): bulk slot SLG_SLOT holds its image */
#define SLV_HOME      16  /* HOME: bulk slot SLG_SLOT holds the image of SLG_B_HOME */
#define SLV_ABOUT     17  /* ABOUT */
#define SLV_N         18
/* SLC_VIEW DRUMS groups */
#define SLV_D_GRID    0
#define SLV_D_KIT     1
#define SLV_D_SOUND   2

/* The key event (plan 5a, spec 10.19 row 147): every Next key goes to the Pi on the NBNX event ring (not a command)
 * and the Pi runs the key code of SLOOP for it (seq.c key_down / key_up), as the FM-1 keybed. Four bytes:
 *   status  NBNX_EV_ON | track: a key down; NBNX_EV_OFF | track: its up; NBNX_EV_CTL | track: a hold key changed (d1 0,
 *           no key pressed). The keys play the selected track, as on the FM-1.
 *   d1      bit 7 clear: a pitch (kbd_base + the kbd_map entry: the piano rows). SLK_KEY set: SLOOP key number k in
 *           bits 0..6 (0..26, key 0 = F3): the pads (lane l sends drums.c key_of_lane(l), its double the same; in
 *           ERASE on the drum track every double sends 1, a black key) and the tiles. A key up carries the d1 of its
 *           down.
 *   d2      the flags byte: SLK_LAYER (SLOOP LY_*: SLK_L_*), SLK_H0, SLK_H1, SLK_OCT.
 *   tick    the Next tick of the event.
 * A pitch is SLOOP key k = pitch - 53 - 12 * oct, oct the octave of SLK_OCT; a k below 0 is k + 12, one octave down
 * (C3..E3 at octave 0); a k another Next key holds is k + 12, one octave down (C3 and C4 held together). With KEYS
 * OFF, CHORD OFF and TRANSP 0 every key plays the pitch itself. The level of a drum hit is the hold state of its own
 * event: hold 0 GHOST, hold 1 HARD, none NORM.
 * SLK_L_SCALE (KEY) and SLK_L_MIX play nothing (SLOOP ui_layers.c layer_key, the layers its UI runs). A key down in
 * KEY sets the key of the song, ROOT of every synth track: the pitch class of a pitch (the piano rows, on every
 * track), or of SLOOP key k ((53 + k) mod 12). In MIX only the key numbers (the tiles) count, by punch.c punch_key w:
 * w 0..3 MUTE of track w on or off, 4..7 the solo of track w - 4, 8 a fill while it is held (its up ends it), 9 a fill
 * for the next bar on or off (FILL: NEXT BAR, FILL BAR OFF), 15 tap tempo (the mean of the last three gaps, 40..240
 * BPM; a gap over 2 s starts again); key 1 (SLOOP MIDI LEARN) and the others nothing. The hold keys have no part in
 * either: their NBNX_EV_CTL there does nothing. An up in either ends what its down started in another layer. */
#define SLK_KEY       0x80  /* d1: a SLOOP key number, not a pitch */
#define SLK_LAYER     0x07  /* d2 bits 0..2: the layer */
#define SLK_L_PLAY    0     /* the keys play (TRACKS, NOTES, DRUMS, REC) */
#define SLK_L_FX      1     /* PUNCH */
#define SLK_L_ERASE   2     /* ERASE */
#define SLK_L_ROLL    3     /* ROLL */
#define SLK_L_SCALE   5     /* KEY */
#define SLK_L_MIX     6     /* MIX (4 and 7 are never sent) */
#define SLK_H0        0x08  /* d2: hold key 0 is down (TRUE VIDEO: GHOST, REV THROW; SLOOP OCT-) */
#define SLK_H1        0x10  /* d2: hold key 1 is down (INV VIDEO: HARD, ECHO THROW; SLOOP OCT+) */
#define SLK_OCT       0xE0  /* d2 bits 5..7: the Next octave + 3, the octave being (kbd_base - 48) / 12 */
#define SLK_OCT_SHIFT 5

/* SLC_ERASE (0x1E) is retired (plan 5a): the Pi answers it NBNX_RS_BADOP, and the op stays reserved. The ERASE keys
 * are key events with SLK_L_ERASE (SLOOP seq.c key_down, LY_ERASE): a note key or pad takes its note or sound out of
 * the pattern while held (stopped: every step; playing: each step the sequencer enters), the keys down together one
 * erase and one undo; on the drum track a black key (every double: 1 | SLK_KEY) turns MUTE mode on or off
 * (SLS_ER_MUTE), in which a pad mutes its lane or brings it back (SLS_DMUTE). */

/* SLC_REC */
#define SLR_TOGGLE    0
#define SLR_CLOSE     1
#define SLR_DROP      2

/* SLC_EDIT fields. The REC screen (SLOOP rec_knobs): with SLC_MODE_ADD only the sign counts, one choice per op.
 *   SLE_REC_MODE   0 FREE (a free take), 1 TEMPO. Only in an empty project.
 *   SLE_REC_LEN    the length of the selected track: 16, 32 or 64 steps. Not with MODE FREE in an empty project.
 *   SLE_REC_START  0 NOTE (the first note starts the loop), 1 COUNT (PLAY counts in one bar). Not with MODE FREE
 *                  in an empty project (a free take makes its own length and starts on its first note).
 *   SLE_REC_QUANT  1 ON, 0 OFF (the timing kept as nudges). */
#define SLE_REC_MODE  0
#define SLE_REC_LEN   1
#define SLE_REC_START 2
#define SLE_REC_QUANT 3
/* SLC_EDIT fields of the SEQ layer (SLOOP ui_layers.c). SET takes a value in range (else NBNX_RS_BADARG); ADD moves
 * by the value, clamped (VEL and the lock value accelerate as a fast knob turn does).
 *   SLE_PEN        no step needed: the note a tap sets (synth, 0..127), the pen lane (drums, 0..15).
 * The held fields act on every step held and are answered NBNX_RS_BADARG while no step is held. An edit keeps the
 * steps when they go up.
 *   SLE_H_NOTE     synth: every note of the steps (SET: the first note to the value); drums: the pen lane.
 *   SLE_H_VEL      synth: the velocity 1..127; drums: the pen lane level 0 GHOST, 1 SOFT, 2 NORM, 3 HARD.
 *   SLE_H_RAT      the ratchet 0..3 (x1..x4).
 *   SLE_H_NUDGE    the nudge -32..31 (1/64 of a step).
 *   SLE_H_LOCKPAR  the parameter a lock sets: ADD walks the lockable ones (one per unit), SET takes an id.
 *   SLE_H_LOCKVAL  the lock of that parameter on the steps (made at the track value, then moved).
 *   SLE_H_FILL     the fill condition 0 NORMAL, 1 FILL ONLY, 2 NO FILL; ADD steps round by the sign.
 *   SLE_H_CLEAR    the mode and value are ignored: the nudge, the locks and the fill condition of the steps go. */
#define SLE_PEN       4
#define SLE_H_NOTE    5
#define SLE_H_VEL     6
#define SLE_H_RAT     7
#define SLE_H_NUDGE   8
#define SLE_H_LOCKPAR 9
#define SLE_H_LOCKVAL 10
#define SLE_H_FILL    11
#define SLE_H_CLEAR   12
/* SLC_EDIT fields of SEQ > NOTES (SLOOP ui.c, ui_input.c step_edit and the note sheet), on the note under edit: the
 * cursor step, note k of its chord. Synth tracks only: on the drum track each is answered NBNX_RS_BADARG. A value
 * out of range is NBNX_RS_BADARG too; otherwise, while the applied view is not SLV_NOTES, they change nothing.
 *   SLE_N_CURSOR   ADD walks the notes (a chord note by note, the empty steps; the TIEs of a note are its length,
 *                  not stops), wrapping in the pattern; SET puts the cursor on a step 0..length-1 (note 0).
 *   SLE_N_PITCH    the pitch 1..127 (ADD clamps). An empty step gets the note played last (SET: the value).
 *   SLE_N_LEN      the steps the note sounds, 1..64 (POLY: on under later notes). Messages END OF PATTERN,
 *                  NOTE AHEAD, STEP FULL: 4 NOTES, MONO: SET VOICE POLY when it cannot go longer.
 *   SLE_N_FORCE    0 GHOST, 1 SOFT, 2 NORM, 3 HARD, 4 ACC (the step accent); ADD one choice by the sign.
 *   SLE_N_SLIDE    0 off, 1 on (ADD: on by a plus, off by a minus).
 *   SLE_N_NUDGE    the nudge of the step, -32..31.
 *   SLE_N_FILL     the fill condition 0 NORMAL, 1 FILL ONLY, 2 NO FILL (ADD by the sign, no wrap).
 *   SLE_N_MOVE     the value -1 or 1 (else NBNX_RS_BADARG): the note, its TIEs, nudge, fill and locks a step back or
 *                  on, the cursor with it. Messages NO ROOM, NO NOTE.
 *   SLE_N_COPY     the mode and value are ignored: the note copied to just after it, the cursor on the copy (COPIED).
 *   SLE_N_DELETE   the mode and value are ignored: the note under edit deleted (a chord: that note), one undo
 *                  (NOTE DELETED, NO NOTE).
 * While SLV_NOTES is applied and nothing is armed or recording, the notes played on the selected track also write
 * the cursor step (POLY up to 4, MONO the last one, the chord in chord mode); letting all go moves the cursor on.
 * Each step entered is one undo. */
#define SLE_N_CURSOR  13
#define SLE_N_PITCH   14
#define SLE_N_LEN     15
#define SLE_N_FORCE   16
#define SLE_N_SLIDE   17
#define SLE_N_NUDGE   18
#define SLE_N_FILL    19
#define SLE_N_MOVE    20
#define SLE_N_COPY    21
#define SLE_N_DELETE  22
/* SLC_EDIT fields of DRUMS (SLOOP ui_studio.c drum_screen_input, the GRID knobs and sheet, SOUND), on the drum track:
 * on a synth track each is answered NBNX_RS_BADARG. A value out of range is NBNX_RS_BADARG too; otherwise, while the
 * applied view is not SLV_DRUMS, they change nothing. The hit is the pen lane on the grid cursor step. The KIT values
 * are SLC_SOUND (the kit), SLC_GLOBAL SL_G_DRLVL and SL_G_DRREV, and SLC_PARAM track 3 SL_P_PAN.
 *   SLE_D_SOUND    the pen lane 0..15 (the SEQ layer and the grid share it; ADD clamps).
 *   SLE_D_STEP     the grid cursor 0..length-1 (ADD clamps).
 *   SLE_D_HIT      1 on (NORM, no ratchet), 0 off; ADD: on by a plus, off by a minus. One undo each.
 *   SLE_D_LEVEL    the level of the hit 0 GHOST, 1 SOFT, 2 NORM, 3 HARD; ADD one level by the sign. One undo each.
 *   SLE_D_TUNE     the pen lane tune -8..7 (heard at once when stopped); ADD clamps.
 *   SLE_D_DECAY    the pen lane decay -4..3, as SLE_D_TUNE.
 * The sheet, each op one undo:
 *   SLE_D_RAT      the ratchet of the hit 0..3 (x1..x4).
 *   SLE_D_NUDGE    the nudge of the cursor step -32..31 (every sound in it).
 *   SLE_D_FILL     its fill condition 0 NORMAL, 1 FILL ONLY, 2 NO FILL (ADD by the sign, no wrap).
 *   SLE_D_MOVE     the value -1 or 1 (else NBNX_RS_BADARG): the hit a step back or on, the cursor with it. Messages
 *                  NO ROOM, NO HIT.
 *   SLE_D_COPY     the mode and value are ignored: the hit copied to the next step, the cursor on it (COPIED, NO ROOM,
 *                  NO HIT).
 *   SLE_D_DELETE   the mode and value are ignored: the hit deleted (HIT DELETED). */
#define SLE_D_SOUND   23
#define SLE_D_STEP    24
#define SLE_D_HIT     25
#define SLE_D_LEVEL   26
#define SLE_D_TUNE    27
#define SLE_D_DECAY   28
#define SLE_D_RAT     29
#define SLE_D_NUDGE   30
#define SLE_D_FILL    31
#define SLE_D_MOVE    32
#define SLE_D_COPY    33
#define SLE_D_DELETE  34
/* SLC_EDIT fields of the ERASE layer (SLOOP ui_layers.c, the pattern tools), on the selected track. The value is -1
 * or 1 in either mode (else NBNX_RS_BADARG); while the applied view is not SLV_ERASE they change nothing. The edits of
 * one opening of the layer are one undo.
 *   SLE_E_SHIFT    every step one later (1) or earlier (-1), round the pattern.
 *   SLE_E_LENGTH   1: the pattern again after itself (twice as long, up to 64 steps); -1: half as long (down to 1).
 *                  Message STEPS n.
 *   SLE_E_TRANSP   every note a semitone up or down. Synth tracks only: NBNX_RS_BADARG on the drum track. */
#define SLE_E_SHIFT   35
#define SLE_E_LENGTH  36
#define SLE_E_TRANSP  37

/* SLC_EDIT fields of SONG (SLOOP ui_song.c, the knobs ENTRY SECTION BARS LENGTH), on the song order. SET takes a value
 * in range (else NBNX_RS_BADARG), ADD moves by the value, clamped; while the applied view is not SLV_SONG they change
 * nothing. Every field but SLE_S_ENTRY needs the transport stopped: playing, STOP FIRST and nothing changes.
 *   SLE_S_ENTRY    the cursor, the entry 0..15 (past the count: on the last entry).
 *   SLE_S_SECTION  the section of the cursor entry, 0..3 (A..D).
 *   SLE_S_BARS     its bars, 1..64.
 *   SLE_S_COUNT    the number of entries, 1..16 (the cursor stays on one of them). */
#define SLE_S_ENTRY   38
#define SLE_S_SECTION 39
#define SLE_S_BARS    40
#define SLE_S_COUNT   41

/* SLC_SECTION ops (SLOOP ui_layers.c:369 LY_SONG, project.c project_load and project_erase)
 *   SLS_SEC_PLAY   a section key of the SAVE layer. Stopped: the section is the loop at once (LOADED A). Playing: it
 *                  starts at the next bar (NEXT: A), and any quick chain stops. On SLV_SAVE, while playing, each
 *                  further tap (up to 8, repeats allowed) is kept for the quick chain: a change of view away from
 *                  SLV_SAVE (SLC_VIEW) is SLOOP letting go of SAVE, and two or more taps then play in turn, round
 *                  and round, each for the bars of its longest pattern. A single tap, STOP, or PLAY in song mode
 *                  ends a chain. EMPTY A for an empty section, SONG PLAYS while the song plays.
 *   SLS_SEC_STORE  the loop into the section. a2 0 (the SAVE layer keys, SLOOP LY_SONG): SAVED A, playing too; over
 *                  a used section the first op says AGAIN: A and a second within 3 s stores. a2 1 (confirmed: the
 *                  SECTION card after its own GO, SLOOP project.c project_save): stopped only (STOP BEFORE SAVE),
 *                  stores at once with no AGAIN (SAVED SECTION A), and the section is not lit. Another a2 is
 *                  NBNX_RS_BADARG.
 *   SLS_SEC_LOAD   the SECTION page LOAD: the section is the loop (LOADED SECTION A). Stopped only (STOP BEFORE
 *                  LOAD); EMPTY SECTION A.
 *   SLS_SEC_ERASE  the SECTION page ERASE: the section empty again, and the song entries that play it taken out
 *                  (SLOOP 2.6; none left: the default song). Stopped only (STOP BEFORE ERASE); EMPTY SECTION A. */
#define SLS_SEC_PLAY  0
#define SLS_SEC_STORE 1
#define SLS_SEC_LOAD  2
#define SLS_SEC_ERASE 3

/* SLC_SONG ops
 *   SLG_MODE       loop / song mode (SONG MODE, LOOP MODE); REC IS ON while SONG REC is on. On SLV_SONG (the SONG
 *                  screen 1 key, SLOOP OCT-) it needs the transport stopped (STOP FIRST) instead.
 *   SLG_SREC       SONG REC on (REC: NEXT BAR, or PICK A PART before any section played; song mode goes off) or off
 *                  again; STOP FIRST while the song plays. Playing, the sections played from the next bar are
 *                  the song; SLG_SREC again or STOP ends it, the order played so far is the song (SONG PARTS n, NO
 *                  SONG when nothing played).
 *   SLG_STORE      SONG ENTER: the loop into the cursor entry section (SAVED SECTION A); over a used one the first op
 *                  says ENTER AGAIN: REPLACE and a second within 3 s stores. Stopped only (STOP FIRST).
 *   SLG_LOAD       SONG 0: the first op says 0 AGAIN: LOAD, a second within 3 s loads the cursor entry section as
 *                  SLS_SEC_LOAD does. Stopped only (STOP FIRST). */
#define SLG_MODE      0
#define SLG_SREC      1
#define SLG_STORE     2
#define SLG_LOAD      3

/* SLC_TOOL ops (SLOOP ui_input.c, the TOOLS GO values)
 *   SLT_CLRSQ      the pattern of the selected track cleared (PATTERN CLEARED); undo brings it back.
 *   SLT_INIT       the selected synth track: its engine defaults and first preset (SOUND INIT).
 *   SLT_NEW        a new loop (SLOOP project_new): every track empty, the power-on sounds, 90 BPM; the sections A..D
 *                  and the song order stay (NEW LOOP, A-D KEPT). While the song plays: it stops; the loop put aside at
 *                  PLAY does not come back.
 *   SLT_NEWSONG    the loop as SLT_NEW, the sections A..D empty, the song order back to SLOOP defaults, loop mode,
 *                  no SONG REC (NEW SONG). */
#define SLT_CLRSQ     0
#define SLT_INIT      1
#define SLT_NEW       2
#define SLT_NEWSONG   3

/* SLC_USER ops (SLOOP upreset.c up_ui, the SAVE > USER page GO values)
 *   SLU_LOAD       the slot into the selected track: its engine and sound, not its mix or pattern values
 *                  (up_load: LOADED U04). Playing too. EMPTY SLOT; DRUM TRACK: NO SOUND.
 *   SLU_SAVE       the sound of the selected track into the slot, named as SLOOP names it (up_store: SAVED U04).
 *                  Playing too (the settings reach the card once stopped). DRUM TRACK: NO SOUND.
 *   SLU_ERASE      the slot empty again (ERASED U04); a track loaded from it keeps its sound. Playing too (the
 *                  settings reach the card once stopped). EMPTY SLOT. */
#define SLU_LOAD      0
#define SLU_SAVE      1
#define SLU_ERASE     2

/* SLC_FILE ops. One file job at a time (sloop_state.h SLS_JOB): a MAKE or a TAKE is answered NBNX_RS_BADARG while
 * the transport plays or a PLAY is asked, while REC is armed, a track records, the count-in or a free take runs, or
 * while a job is MAKING or TAKING (a job MADE or TAKEN is over: a new one may start).
 *   SLF_MAKE_SONG  the song image (.nxb) made now and written by the Pi into the file area (kind SLF_K_SONG): the
 *                  job goes MAKING, then MADE once the area holds it, with SLS_JOB_CHG the change counter it was
 *                  made at.
 *   SLF_TAKE_SONG  the Next has written a song image into the file area: the Pi reads it and loads it (the
 *                  transport stops, every sound released): the job goes TAKING, then TAKEN with the result. TAKEN
 *                  OK is a load: SLS_CHG moves and SLS_CHG_SAVED takes it (saved). BAD and NEWER change nothing.
 *   SLF_MAKE_CFG   the settings image (the user sounds and favourites, kind SLF_K_CFG), as SLF_MAKE_SONG, with
 *                  SLS_JOB_CHG the settings counter it was made at.
 *   SLF_TAKE_CFG   a settings image, as SLF_TAKE_SONG (TAKEN OK: SLS_CFG_CHG moves, SLS_CFG_SAVED takes it).
 *   SLF_SAVED      a1..a2: u16, the change counter the song image saved was made at (SLS_JOB_CHG): SLS_CHG_SAVED.
 *   SLF_CFG_SAVED  a1..a2: u16, the settings counter of the settings image saved: SLS_CFG_SAVED.
 * A detach ends a job MAKING or TAKING (SLS_J_IDLE): the Next asks again. */
#define SLF_MAKE_SONG 0
#define SLF_TAKE_SONG 1
#define SLF_MAKE_CFG  2
#define SLF_TAKE_CFG  3
#define SLF_SAVED     4
#define SLF_CFG_SAVED 5
/* the kinds of image in the file area (platform proto/nbnx.h F_KIND) */
#define SLF_K_SONG    1
#define SLF_K_CFG     2

#define SLC_NTRACKS   4   /* tracks 0..2 synth, 3 drums */
#define SLC_DRUMS     3

#endif
