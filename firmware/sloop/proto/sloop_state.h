/* SPDX-License-Identifier: GPL-3.0-only */
/* The SLOOP state block: what the Pi engine writes into the NBNX state block (platform proto/nbnx.h) once per
 * period and the Next app copies. Shared by the Z80 app (z88dk) and the Pi engine: plain C, no includes, and no
 * apostrophes anywhere in this file.
 *
 * Layout version SLS_VER, SLS_LEN bytes, multi-byte fields little-endian. A 16-byte header, then four tracks of
 * 24 bytes at SLS_TRK(k) (the 112 bytes of version 1, unchanged), then the edit state of version 2 at SLS_V2:
 * recording, undo, the screen, the message and the values the open screen shows, then the song of version 3 at
 * SLS_V3: song mode, the sections, the quick chain, SONG REC and the song order. Bytes marked zero are written as
 * zero. Version 4 has the layout of version 3: the key events mean something new (sloop_cmd.h SLK_*), so a Next
 * and a Pi of different versions do not pair. Version 5 has the layout of version 4 and SLS_THEME in the header;
 * the views SLV_PAGES, SLV_HOME and SLV_ABOUT, SLC_PAGE and the page image (sloop_page.h) are new. */
#ifndef SLOOP_STATE_H
#define SLOOP_STATE_H

#define SLS_VER     5
#define SLS_LEN     292

/* header */
#define SLS_FLAGS   0      /* u8: SLS_F_* */
#define SLS_F_PLAYING 0x01
#define SLS_SEL     1      /* u8: the selected track 0..3 */
#define SLS_SOLO    2      /* u8: the soloed tracks, bit k = track k */
#define SLS_CLICK   3      /* u8: G_CLOCK */
#define SLS_BPM     4      /* i16 */
#define SLS_SWING   6      /* i16 */
#define SLS_TUNE    8      /* i16 */
#define SLS_THEME   10     /* u8: the HOME COLOR, 0 GREEN, 1 AMBER, 2 CYAN, 3 RED, 4 MONO (SLOOP default) */
#define SLS_HDR_LEN 16     /* 11..15 zero */

/* track k, offsets from SLS_TRK(k) */
#define SLS_TRK_LEN 24
#define SLS_TRK(k)  (SLS_HDR_LEN + SLS_TRK_LEN * (k))
#define SLS_T_ENGINE 0     /* u8: the engine (sl_engine_name), SLS_ENGINE_DRUMS for track 3 */
#define SLS_T_FLAGS  1     /* u8: SLS_TF_* */
#define SLS_TF_MUTE  0x01
#define SLS_TF_STEPS 0x02  /* the pattern has a step on */
#define SLS_T_SOUND  2     /* u16: tracks 0..2 the bank row (sloop_bank.h) or SLS_SOUND_NONE; track 3 the kit */
#define SLS_T_LEVEL  4     /* i16; track 3: the drum level SL_G_DRLVL */
#define SLS_T_PAN    6     /* i16 */
#define SLS_T_SLEN   8     /* i16: the pattern length in steps */
#define SLS_T_POS    10    /* i8: the step playing, -1 when stopped; 11..15 zero */
#define SLS_T_OCC    16    /* u8[8]: bit j of byte j / 8 (bit j % 8) is set when step j is on */

/* version 2: the edit state, from SLS_V2 (the end of the four tracks) */
#define SLS_V2        112
#define SLS_REC       112  /* u8: SLS_R_* */
#define SLS_R_ARMED   0x01 /* REC armed, waiting for the first note or PLAY (SLOOP rec_wait) */
#define SLS_R_REC     0x02 /* a track records (song.rec) */
#define SLS_R_COUNT   0x04 /* the count-in runs (ci_on) */
#define SLS_R_FREE    0x08 /* a free take runs (ft_on) */
#define SLS_R_EMPTY   0x10 /* no track holds a note or hit (project_empty) */
#define SLS_REC_TRK   113  /* u8: the track armed or recording: the free take track, else the selected one */
#define SLS_REC_BEAT  114  /* u8: the count-in digit 4, 3, 2, 1 (0 when no count-in runs) */
#define SLS_REC_MODE  115  /* u8: 0 FREE, 1 TEMPO (SLE_REC_MODE) */
#define SLS_REC_START 116  /* u8: 0 NOTE, 1 COUNT */
#define SLS_REC_QUANT 117  /* u8: 1 ON, 0 OFF */
#define SLS_FT_SECS   118  /* u8: the free take seconds so far (0 when none runs) */
#define SLS_FT_BARS   119  /* u8: the bars the free take would make now: 1, 2 or 4, 0 none */
#define SLS_FT_BPM    120  /* i16: and its tempo */
#define SLS_UNDO      122  /* u8: bit 0 an undo is there, bit 1 a redo */
#define SLS_VIEW      123  /* u8: the screen the Pi applied (SLV_*, sloop_cmd.h) */
#define SLS_VGROUP    124  /* u8: its DRUMS group (SLV_D_*) */
#define SLS_HELD_N    125  /* u8: the steps held in the SEQ layer */
#define SLS_HELD_STEP 126  /* u8: the first step held, 0xFF none */
#define SLS_MSG_SEQ   127  /* u8: moves each time a message is set, even the same text again */
#define SLS_ER        128  /* u8: bit 0 drum MUTE mode (er_mute), bit 1 a key erases now */
#define SLS_ER_MUTE   0x01
#define SLS_ER_NOW    0x02
#define SLS_DMUTE     129  /* u16: the drum sounds muted, bit k = lane k (drum_mute); 131 zero */
#define SLS_MSG       132  /* char[24]: the last message, in capitals, NUL padded (24 characters: no NUL) */
#define SLS_MSG_LEN   24
#define SLS_VALS      156  /* i16[24]: the values the open screen shows, SLS_VAL(i) (below) */
#define SLS_NVALS     24
#define SLS_VAL(i)    (SLS_VALS + 2 * (i))
#define SLS_TXT0      204  /* char[2][12]: texts the open screen shows, SLS_TXT(i), NUL padded as SLS_MSG */
#define SLS_TXT_LEN   12
#define SLS_TXT(i)    (SLS_TXT0 + SLS_TXT_LEN * (i))
/* SLS_VAL by screen; the other values and texts are zero:
 *   SLV_REC    0 MODE, 1 LENGTH (steps), 2 START, 3 QUANT, as SLS_REC_MODE, SLS_T_SLEN, SLS_REC_START, SLS_REC_QUANT
 *   SLV_STEPS, no step held: 0 NOTE (synth, the pen note) or SOUND (drums, the pen lane), 1 DIV, 2 SWING, 3 STEPS,
 *              4 the locks of the track (of 24), 5 the steps with a fill condition, 6 the nudged steps;
 *              TXT 0 the pen name (C4, or the lane short name: KICK)
 *   SLV_STEPS, a step held (the first held, SLS_HELD_STEP): 0 NOTE (its first note) or SOUND (the pen lane), 1 VEL
 *              (synth, 0 when empty) or LEVEL (drums, 0 GHOST .. 3 HARD), 2 RATCHET 0..3, 3 NUDGE, 4 the lock
 *              parameter id, 5 its lock value on the step (the track value when none), 6 FILL 0..2, 7 the locks on
 *              the step; TXT 0 the lock label (CUT), TXT 1 the lock value as SLOOP shows it (no unit), -- when none
 *   SLV_NOTES  the note under edit: 0 its step (the cursor, 0..length-1), 1 its note k of the chord, 2 the notes in
 *              the step (0 empty), 3 PITCH, 4 LEN (steps), 5 FORCE (0 GHOST, 1 SOFT, 2 NORM, 3 HARD, 4 ACC), the
 *              sheet: 6 SLIDE 0/1, 7 NUDGE, 8 FILL 0..2; PATTERN: 9 LEN, 10 DIV, 11 SWG, 12 GATE. 3..5 are zero on
 *              an empty step. TXT 0 the pitch name (C4, -- when empty), TXT 1 the DIV name (1/16)
 *   SLV_DRUMS  every group at once, on the drum track; the hit is the pen lane on the cursor step. GRID: 0 SOUND (the
 *              pen lane 0..15), 1 STEP (the grid cursor, 0..length-1), 2 HIT 0/1, 3 LEVEL (0 GHOST, 1 SOFT, 2 NORM,
 *              3 HARD; 0 when no hit); SOUND: 4 TUNE -8..7, 5 DECAY -4..3 (of the pen lane); KIT: 6 the kit
 *              (0..SL_NKITS-1), 7 LEVEL (G_DRLVL 0..127), 8 REVERB (G_DRREV 0..127), 9 PAN (track 3, -64..63); the
 *              sheet: 10 RATCHET 0..3 (0 when no hit), 11 NUDGE of the step, 12 FILL 0..2. TXT 0 the lane short name
 *              (KICK), TXT 1 the level name (NORM, GHOST, SOFT, HARD; -- when no hit)
 *   SLV_ERASE  0 LENGTH (steps)
 *   SLV_SONG   0 ENTRY (the cursor), 1 SECTION (of the cursor entry, 0..3), 2 BARS (its bars), 3 LENGTH (the count)
 *   SLV_PUNCH  0 FILTER (G_FILT -64..63), 1 DUST (G_DUST 0..127), 2 DUCK (G_DUCK 0..127), 3 TRK FLT (P_TFLT of the
 *              selected track, -64..63), 4 FADE (G_FXFADE 0..15), 5 the effect held (SLOOP punch.req: 0..15 the white
 *              keys, 16..26 the black keys, -1 none), 6 the throws (bit 0 REV THROW, bit 1 ECHO THROW)
 *   SLV_ROLL   0 RATE (G_ROLL: 0 1/8, 1 1/16, 2 1/32, 3 32T, 4 1/64)
 *   SLV_KEY    0 CHORD (P_CHORD 0..5), 2 KEYS (P_QUANT: 0 OFF, 1 SNAP, 2 WHITE), 3 TRANSP (P_TRANS -24..24), all
 *              three of the selected track (the drum track: SLOOP blanks them); 1 SCALE (P_SCALE 0..15) and 4 ROOT
 *              (P_ROOT 0..11, the key of the song) of track 0. TXT 0..1 are not text: SLS_KEYC, one code a Next piano
 *              key (below)
 *   SLV_MIX    0..3 the levels of tracks 1..4 as SLOOP shows them, 0..100 (the drum track: G_DRLVL), 4 the fills
 *              (SLS_MF_*), 5 the beat flash of the TAP tile: 1 while playing, in the first quarter of each beat */

/* SLV_KEY: the codes of the 24 Next piano keys at the octave of the last key event (its SLK_OCT), in kbd_map order
 * Z S X D C V G B H N J M Q 2 W 3 E R 5 T 6 Y 7 U (key i plays kbd_base + i), from SLOOP ui_layers.c:918-957: on the
 * selected track a key shows its note, or in chord mode (not the drum track) the chord it plays, its first note and
 * kind; in the scale and the root are of track 0 (SCALE and ROOT), a chord is always in the scale */
#define SLS_KEYC      SLS_TXT0   /* u8[24] */
#define SLS_KEYC_N    24
#define SLS_KC_NOTE   0x0F /* the note 0..11 (C..B) */
#define SLS_KC_SILENT 0x0F /* the whole code: the key plays nothing (KEYS WHITE or chord mode, a black key) */
#define SLS_KC_KIND   0x30 /* 0 a note, or a chord: major (and SUS4, 7TH, 9TH as SLOOP labels them), */
#define SLS_KC_M      0x10 /*   minor (a minor third: diminished too), */
#define SLS_KC_5      0x20 /*   a POWER chord */
#define SLS_KC_SCALE  0x40 /* in the scale */
#define SLS_KC_ROOT   0x80 /* the root */
/* SLV_MIX value 4 */
#define SLS_MF_NOW    0x01 /* this block is a fill (SLOOP fill_now: a fill held or the fill bar playing) */
#define SLS_MF_BAR    0x02 /* the fill bar plays (fill_bar_on) */
#define SLS_MF_ARM    0x04 /* the next bar is a fill (fill_arm) */

/* version 3: the song, from SLS_V3 (SLOOP FELUCCA_ARRANGER: arranger.c, seq.c, project.c) */
#define SLS_V3        228
#define SLS_SONG      228  /* u8: SLS_G_* */
#define SLS_G_SONGMODE 0x01 /* song mode: PLAY plays the song order (arrangement_enabled) */
#define SLS_G_SREC    0x02 /* SONG REC is on, armed or recording (srec) */
#define SLS_G_SONGRUN 0x04 /* the song plays (the arrangement clock runs) */
#define SLS_G_FRESH   0x08 /* fresh: set when the engine starts, cleared by the first change counted (SLS_CHG or
                            * SLS_CFG_CHG) or by a take (TAKEN OK) */
#define SLS_SEC_USED  229  /* u8: bit s, section s holds a loop (arrangement_ready) */
#define SLS_SEC_LIVE  230  /* i8: the section playing, lit (live_sec while the song does not play), -1 none */
#define SLS_SEC_NEXT  231  /* i8: the section asked for at the next bar, framed (live_req, else the next of a quick
                            * chain), -1 none */
#define SLS_CHAIN_N   232  /* u8: the sections of the quick chain playing, or of the taps so far while two or more
                            * were made on SLV_SAVE; 0 none */
#define SLS_CHAIN     233  /* u8[8]: those sections, 0..3 (the first SLS_CHAIN_N; the others zero) */
#define SLS_SONG_N    241  /* u8: the song order entry count, 1..16 */
#define SLS_SONG_POS  242  /* u8: the entry playing, 0xFF when the song does not play */
#define SLS_SONG_BAR  243  /* u8: its bar, from 0 (0 when the song does not play) */
#define SLS_SONG_CUR  244  /* u8: the SONG cursor, the entry 0..SLS_SONG_N - 1 */
#define SLS_SONG_E    245  /* u8[16][2]: every entry, its section 0..3 and its bars 1..64 (the ones past the count
                            * too: they come back as the count grows) */
/* the counters and the file job (sloop_cmd.h SLC_USER, SLC_FAV, SLC_FILE). The song is unsaved while SLS_CHG and
 * SLS_CHG_SAVED differ, the settings while SLS_CFG_CHG and SLS_CFG_SAVED differ. SLS_CHG moves (one place,
 * edit_changed) at SLC_GLOBAL, SLC_PARAM, SLC_SOUND, SLC_NEW, SLC_CLEAR, SLC_STEP, SLC_GRID, SLC_EDIT (every field
 * but SLE_PEN, SLE_N_CURSOR and SLE_S_ENTRY), an SLC_UNDO that undid or redid, an erase that took something out,
 * the end of a recording pass (a loop round while recording, the end of recording, a free take closed), a note of
 * the NOTES step entry, SLC_SECTION STORE LOAD and ERASE, SLC_SECTION PLAY while stopped (a load; while playing
 * not), SLC_SONG MODE STORE and LOAD, the parts SONG REC writes, SLC_TOOL, SLC_USER LOAD, a key down in KEY (the
 * key of the song), a MUTE tile of MIX, a tap of MIX that set the tempo, SLC_PAGE (but on HOME), and TAKEN OK of a
 * song (which also sets SLS_CHG_SAVED to it); not a solo of MIX (as SLC_SOLO) nor its fills. An op answered
 * NBNX_RS_BADARG does not move it, nor an SLC_SECTION, SLC_SONG, SLC_TOOL, SLC_USER or SLC_UNDO that only asked
 * AGAIN or said STOP FIRST, EMPTY or NOTHING TO UNDO; the other ops listed move it whenever taken (an SLC_EDIT field
 * off its screen too). SLS_CFG_CHG moves at SLC_USER SAVE and ERASE, an SLC_FAV that added or removed, an SLC_PAGE on
 * HOME that changed a setting, and TAKEN OK of the settings (which also sets SLS_CFG_SAVED to it). Both wrap at
 * 65536. */
#define SLS_CHG       277  /* u16: the change counter of the song */
#define SLS_CHG_SAVED 279  /* u16: as the last SLF_SAVED set it, or a take */
#define SLS_CFG_CHG   281  /* u16: the settings counter (the user sounds, favourites and HOME settings) */
#define SLS_CFG_SAVED 283  /* u16: as the last SLF_CFG_SAVED set it, or a take */
#define SLS_JOB       285  /* u8: the file job, SLS_J_* */
#define SLS_J_IDLE    0    /* none (at start, and after a detach ended one MAKING or TAKING) */
#define SLS_J_MAKING  1    /* an image made, the Pi writing it into the file area */
#define SLS_J_MADE    2    /* the area holds it (SLS_JOB_RES OK; NOROOM: no image) */
#define SLS_J_TAKING  3    /* the Pi reading the image the Next wrote */
#define SLS_J_TAKEN   4    /* read and applied (SLS_JOB_RES OK), or not (BAD, NEWER) */
#define SLS_JOB_KIND  286  /* u8: SLF_K_SONG or SLF_K_CFG (sloop_cmd.h), 0 when idle */
#define SLS_JOB_RES   287  /* u8: SLF_R_* */
#define SLF_R_OK      0
#define SLF_R_BAD     1    /* BAD FILE: not an image of this kind, a bad CRC, a bad chunk, or the read failed */
#define SLF_R_NEWER   2    /* NEWER FILE: made by a newer SLOOP */
#define SLF_R_NOROOM  3    /* NO ROOM: the image does not fit the file area (not with the sizes of spec 10.5) */
#define SLS_JOB_CHG   288  /* u16: the change counter a song image was made at (a settings image: the settings
                            * counter); kept until the next make. 290..291 zero */

#define SLS_ENGINE_DRUMS 0xFF
#define SLS_SOUND_NONE   0xFFFF   /* the loaded preset is in no bank row */

#endif
