---
title: Recording
weight: 6
---

# Recording

Each track has a [pattern](synthesis-basics.md#tempo-steps-and-patterns) of up to 64 steps, which the song plays round
and round. This chapter fills it: live with REC, by hand on STEPS, note by note on NOTES and DRUMS, and takes notes out
again with ERASE, undo and the clear.

## REC: recording what you play

`ENTER` is REC. It records the selected track, and it always adds to what the pattern holds: a take never wipes the
notes already there. This is overdub. A few screens take `ENTER` for their own work: PRESETS loads a sound, SONG
stores the loop, OPEN loads a song and SAVE AS saves one.

**While the song plays**, `ENTER` records at once. The bottom line says `RECORDING`, the header of TRACKS shows a red
REC, and the track's row shows REC in white on red. Play, and each note goes into the step nearest to when you played
it. Press `ENTER` again to stop recording (`REC OFF`); the song plays on.

**While the song is stopped**, `ENTER` arms REC and opens REC READY (below). `ENTER` again leaves it.

`S+1` to `S+4` move REC to another track, while it records or waits: the take goes on there without stopping.

In song mode ([chapter 8](08-songs-and-files.md)), REC records only while the song is stopped: `ENTER` while the song
plays says `STOP THE SONG FIRST`. Arming REC switches song mode off, to LOOP.

## REC READY

REC READY waits for you to start. It shows a red ring that blinks, three lines that say how to start, the four tracks
with the armed one framed in red, and four dials. The header is that of TRACKS: while the song is stopped, LOOP stands
in place of the bar and beat, and the section badges light the section last played, as on TRACKS (chapter 8). The
picture shows none lit: no section has played with the section keys since House One opened, and the song order's
entries light only while it plays.

![REC READY: ENTER while stopped](images/rec-ready.png)

There are two ways to start:

- play a note: the song starts with it, and the note is the first step of the loop;
- press `SPACE`: the song starts and records from its first step.

The dials, `UP` and `DOWN` to pick, `LEFT` and `RIGHT` to change:

- MODE: FREE or TEMPO, only while every track is empty (see "The free take" below). It is blank otherwise, as in the
  picture;
- LENGTH: the length of the selected track, 1 BAR, 2 BARS or 4 BARS (16, 32 or 64 steps). A length set otherwise
  shows in steps, such as `12 ST`;
- START: NOTE, where a note or `SPACE` starts, or COUNT, where `SPACE` starts a count-in;
- QUANT: ON puts each note on its step. OFF keeps your timing too: each note still goes into the nearest step, and how
  far off the beat you played it becomes the step's nudge (see "STEPS").

In an empty song with MODE set to FREE, only MODE and QUANT show: LENGTH and START are blank, as the free take makes
its own length.

The keys of the other screens wait on REC READY: the page keys, the layer keys and `BREAK` do nothing until you start
or leave.

## The count-in

With START set to COUNT, the lines read `PRESS SPACE`, `4 CLICKS, THEN REC` and `ENTER: CANCEL`. `SPACE` starts one
bar of clicks: the screen counts 4, 3, 2, 1 in large figures, and recording starts on the next beat.

![COUNT-IN: REC READY with START set to COUNT, then SPACE](images/rec-count.png)

Notes you play during the count-in sound, but are not recorded. `ENTER` cancels it.

## The free take

In an empty song, with MODE set to FREE, you need no tempo: you play, and the loop and the tempo follow you. To start
from an empty song, clear each track with `DELETE` held (see "Clearing a track"), or start a new song (chapter 8).

1. Press `ENTER`. REC READY reads `PLAY FREELY`, `THEN ENTER ON THE 1` and `THE TEMPO FOLLOWS YOU`.
2. Play. Your first note starts the take, with no click and no grid. The screen turns to FREE TAKE: the seconds
   since you started in large figures, and the loop it would make of what you played so far, in bars and BPM.
3. Press `ENTER` on the first beat after your last bar. The take closes: Nextbox picks 1, 2 or 4 bars at the tempo
   nearest the one set, puts your notes on the steps and plays the loop at once. The bottom line says what it made,
   for example `LOOP 2 BARS 92 BPM`. All four tracks take that length.

![FREE TAKE: in an empty song (each track cleared with DELETE held), ENTER and a note, three seconds in](images/rec-free.png)

`SPACE` drops the take (`TAKE DROPPED`). A take closes by itself after 24 seconds, the longest loop: 4 bars at 40
BPM.

With MODE set to TEMPO, an empty song records at the tempo set, as a song with notes does.

## What a take records

- On a synth track, the notes with their lengths, and chords. A track whose VOICE is POLY ([chapter 7](07-sounds.md))
  records up to four notes a step. A MONO, LEG or UNI track records one note at a time; a key over a held
  one replaces it, and the first time it does since nextboxd started, the bottom line says `MONO: SET VOICE POLY`.
  Set VOICE to POLY for chords.
- On the drum track, the hits with their levels: GHOST, NORM or HARD, as you played them
  ([chapter 5](05-playing-live.md)).
- Rolls (chapter 5), as ratchets: repeats inside a step.

The effects of PUNCH are never recorded, nor are the keys of a layer that uses them for something else.

**The click.** CLICK on GLO's GLOBAL card (chapter 7) sets the metronome: OFF, REC (only while a track records) or ON
(whenever the song plays). The count-in always clicks. While CLICK is not OFF, TRACKS shows CLICK in its header.

## STEPS: setting steps by hand

`S+S` opens STEPS: the 64 steps of the selected track as four blocks of 16, four by four.

![STEPS (S+S): the 64 steps of the selected track as four 4 x 4 blocks](images/steps.png)

The keys `1 2 3 4 / Q W E R / A S D F / Z X C V` are the 16 steps of the block in the white frame, and its tiles show
their key letters. `5`, `6`, `7` and `8` move the frame to steps 1-16, 17-32, 33-48 and 49-64; KEY 5 to KEY 8 above
the blocks say which. The line under the title reads, for example, `TRACK 2   PAGE 1/4`.

Each tile shows its step:

- a note's name for a step that plays, such as C5, its fill showing its level: GHOST dim, SOFT mid, NORM full and HARD
  white;
- `--` for a step that holds the note before it longer (a tie);
- the step's number for an empty step;
- black past the track's length;
- a white band over the step playing, a red band over a step you hold, and a dot in the corner when the step has a
  nudge or a lock.

On the drum track, the tiles show the steps of one drum: the one the SOUND dial picks.

**Tap a key** to set an empty step, or to clear a set one. A new step takes the note the NOTE dial shows: the note you
played last, until you turn the dial. On the drum track it takes the drum of the SOUND dial.

While the song plays in song mode (chapter 8), a step key says `STOP THE SONG FIRST`.

**Hold a key** to edit its step. The dials change to that step's values, and the bottom line reads, for example,
`HOLDING Q: ARROWS NOTE VEL RATCHET NUDGE LOCK FILL  DELETE CLEARS`. Hold several keys and you edit their steps
together. A step you edited while you held it stays set when you let go.

With no step held, the dials are:

- NOTE (SOUND on the drum track): what a new step gets;
- DIV: how long a step lasts, from 1/4 down to 1/32, triplets (8T, 16T), and up to 1/2, 1BAR and 2BAR;
- [SWING](synthesis-basics.md#tempo-steps-and-patterns): the track's own swing, added to the song's;
- STEPS: the track's length, as on TRACKS.

The panel on the right counts the track's LOCKS (out of 24), FILL STEPS and NUDGED steps.

With a step held, the dials are:

- NOTE: the step's note; a chord's notes move together. On the drum track, SOUND: which of the step's drums the next
  two edit;
- VEL, the step's [velocity](synthesis-basics.md#notes-octaves-and-velocity), from 1 to 127; on the drum track, LEVEL:
  GHOST, SOFT, NORM or HARD;
- RATCHET: X1 to X4, the step played up to four times within itself;
- NUDGE: the step early (minus) or late (plus), in 64ths of a step, from -32 to +31.

`DOWN` past NUDGE frames the panel's values:

- LOCK: a parameter and its value for this step alone. A [lock](synthesis-basics.md#tempo-steps-and-patterns) gives a
  sound value, such as the filter or the delay send, another setting on one step; the next step without a lock goes
  back. A track holds up to 24 locks; the panel shows STEP n and LOCKS ON IT;
- FILL: NORMAL plays always, FILL only during a fill, NO FILL always but during a fill. MIX starts the fills
  (chapter 5).

A tap of `DELETE` while you hold a step clears its nudge, its locks and its fill.

`S+S` again or `BREAK` closes STEPS.

## NOTES: the piano roll

`C+S` on a synth track opens NOTES: the selected track's pattern as a piano roll, each note a bar as long as it lasts,
with the PATTERN card under it.

![NOTES (C+S): the piano roll of the selected track, and its pattern](images/notes.png)

One note is under edit: it has a white outline and its name above it, E5 in the picture. The C rows are named on the
left, the lines mark the beats, and the playhead is a white line. A note's fill shows its force: GHOST dim, SOFT
hollow, NORM and HARD solid, and ACC with a white cap.

**The values**, `UP` and `DOWN` to walk them, `LEFT` and `RIGHT` to change:

- NOTE: which note is under edit. It shows the step and the pattern's length, `1/64` for step 1 of 64. `RIGHT` goes to
  the next note: a chord's notes one by one, then the next step, empty steps too, so you can put a note there;
- PITCH: the note's pitch, and which note of the step's chord it is (`E5 1/1`);
- LEN: how many steps the note lasts, for example `3 STEP`;
- FORCE: GHOST, SOFT, NORM, HARD or ACC (an accent on the whole step);
- the sheet on the right: SLIDE (ON or OFF: a glide into the next note), NUDGE, FILL (NORMAL, FILL or NO FILL), MOVE
  (`LEFT` and `RIGHT` move the note a step), COPY and DELETE. On COPY and DELETE, `RIGHT` asks `AGAIN: COPY` or
  `AGAIN: DELETE`, and a second `RIGHT` does it. COPY puts a copy just after the note;
- the PATTERN card: LEN (the length, as STEPS on TRACKS), DIV, SWG (swing) and GATE (how long each note sounds, as a
  percentage of its steps).

**The piano keys** play, and write the note under edit: the keys you press together become its step, and when you
let go of them all, the next step is under edit. With STEP ADVANCE OFF in HOME (chapter 9), the same step stays
under edit. `1` and `0` move the octave; the top line shows it, as `OCT 0`.

A tap of `DELETE` deletes the note under edit.

`,` and `.` zoom out and in: 64, 32, 16 or 8 steps across. `C+S` again moves the frame to the PATTERN card; there,
`C+S` shows `NOT YET`. `BREAK` goes back to TRACKS.

NOTES shows its messages over the top line. On the drum track, `C+S` opens DRUMS.

## DRUMS: the drum track

With the drum track selected (`S+4`), `C+S` or `C+E` opens DRUMS: the grid of the 16 drums by the 64 steps, the kit,
and the sounds, on one screen.

![DRUMS (S+4, then C+S): the grid, KIT and SOUND of the drum track](images/drums.png)

The header is that of TRACKS, with the section playing lit (C in the picture), and the kit's name on the right. The
band under it shows the kit's number and name, 16 HOUSE in the picture. Each row of the grid is a drum, named on
the left; a hit's colour is its level (GHOST dim, SOFT mid, NORM orange, HARD white), with a notch for each extra
ratchet. The selected drum has an orange marker. A name flashes orange when its pad plays, and a small orange square
by the marker shows a drum whose sound you changed.

The dials at the bottom are in three groups. `UP` and `DOWN` walk them, and `C+S` or `C+E` moves the frame to the next
group. The group of the frame decides what the keys do; the bottom line says it.

**GRID**: the keys `1 2 3 4 / Q W E R / A S D F / Z X C V` are 16 steps of the selected drum: press one to set or
clear a hit (they play nothing). `5` to `8` pick which 16 steps, as PAGE shows. The dials:

- SOUND: the selected drum;
- STEP: a step;
- HIT: `RIGHT` puts a hit of the selected drum on that step (ON), `LEFT` clears it;
- LEVEL: the hit's level, GHOST to HARD.

The sheet on the right edits that hit: RATCHET (X1 to X4), NUDGE, FILL, MOVE, COPY (to the next step) and DELETE. On
DRUMS, COPY and DELETE act at the first `RIGHT`.

**KIT**: the keys play the pads. The dials: KIT (its number), LEVEL (the drum level),
REVERB (the drums' reverb send) and PAN.

**SOUND**: the keys play a pad and pick its drum. The dials: SOUND, TUNE (from -8 to +7 semitones), DECAY (from -4,
short, to +3, long; 0 is as the kit has it) and LEVEL (the drum level again). A drum's tuning and decay stay with the
song and each of its sections, whatever kit you choose.

In every group, `,` and `.` change the kit.

With DRUM PREVIEW ON in HOME ([chapter 9](09-settings.md)), the drum you pick with SOUND sounds, and in GRID so do the
hits of the step that STEP moves to.

`BREAK` goes back to TRACKS. `S+1` to `S+3` select a synth track and go back to TRACKS too. `C+O` opens SONG
(chapter 8).

## ERASE: taking notes out

`S+E` opens ERASE. You erase a note with the key that plays it.

![ERASE (S+E): hold a key to erase its notes as the song plays](images/erase.png)

On a synth track, the screen shows the piano keys of both rows. A key whose note is in the pattern has white letters
and a red band: G4, A4 and B4 in the picture. **Hold a key**:

- while the song plays, its note goes from each step the playhead passes while you hold it: hold a key for a bar, and
  that bar loses the note. The line under the title reads AS IT PLAYS;
- while it is stopped, its note goes from every step at once: EVERY STEP.

With CHORD on (chapter 5), a key erases the whole chord it plays. `1` and `0` move the octave.

On the drum track, the screen shows the 16 pads, and a pad erases its drum the same way. Any key of the block to their
right, `5 6 7 8 / T Y U I / G H J K / B N M`, switches to MUTE mode: then a pad mutes or unmutes its drum, live,
erasing nothing. A muted drum shows OFF on red. Another key of that block switches back. The mutes last until you
unmute the drum; a song loaded or a new one starts with every drum playing.

The bottom line says `ERASED` when a key took something out, and the line under the title then reads
`EDIT: UNDO  C+EDIT: REDO`.

**The dials**, one step for each key press:

- SHIFT: `RIGHT` moves every step one later, `LEFT` one earlier, round the pattern;
- LENGTH: `RIGHT` doubles the pattern, copying it after itself, up to 64 steps; `LEFT` halves it. The bottom line
  says the new length, as `STEPS 32`;
- TRANSP, synth tracks only: every note a semitone up or down.

The dial changes of one opening of ERASE are one step to undo. `S+E` again or `BREAK` closes it.

## Undo and redo

`EDIT` undoes and `C+EDIT` redoes, on every screen. There is one level, for one track: the last take, erase, clear,
step edit or pattern change. The bottom line says `UNDO` or `REDO`, or `NOTHING TO UNDO` and `NOTHING TO REDO`.

Undo brings back the notes, their nudges and the length; it does not bring back locks.

## Clearing a track

Hold `DELETE` for 2 seconds to clear the selected track's pattern. As you hold it, the bottom line shows a bar that
fills:

```
CLEAR  TRACK 2  KEEP HOLDING  [-------------]
```

Let go before it is full and nothing happens. When it is full, the pattern is empty and the line says
`TRACK 2 CLEARED`. The sound, the level and the length stay. `EDIT` brings the pattern back.

This works on every screen but OPEN and SAVE AS, where `DELETE` is a key of their own. On SAVE's cards, the page
screens and NOTES, the bar shows on the top line. On NOTES the press deletes the note under edit, as a tap does; after
0.7 seconds of holding the note comes back, and at 2 seconds the track clears.
