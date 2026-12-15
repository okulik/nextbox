---
title: First steps
weight: 3
---

# First steps

This chapter starts Nextbox, walks round its home screen, plays a few notes and sounds, and ends with the demo song
playing. It names keys as `S+O` (hold `SYMBOL SHIFT`, press `O`) and `C+P` (hold `CAPS SHIFT`, press `P`);
chapter 4, [How the keys work](04-keys.md), explains them all.

## Starting the app

Start `C:/NEXTBOX/NEXTBOX.NEX` from the Next's Browser. TRACKS, the home screen, comes up at once, and the app
connects to the Pi in the background. Until it is connected, the bottom line says what it is doing, for example
`PI: WAITING FOR NEXTBOXD`; chapter 2, [Installing](02-installing.md), lists these messages.

The first time, the song is a new, empty one, named SONG-001. After that, Nextbox comes back to the song you worked on
last.

## A tour of TRACKS

TRACKS shows the whole song at a glance: the four tracks, what each one plays, and the four dials. The picture shows
House One, the demo song, playing; the last section of this chapter opens it.

![TRACKS: House One playing in song mode, the four tracks with their sounds, levels and steps, and the dials of the selected track](images/tracks.png)

**The header**, across the top:

- the tempo in large figures, `122` BPM;
- the transport: a white triangle while the song plays, a grey square while it is stopped;
- the bar and the beat, `3.3` (bar 3, beat 3), and under them four beat lights: the light of the beat playing is
  lit, red on the first beat. While the song is stopped, LOOP stands in place of the bar and beat;
- SONG, with the four sections A to D in their colours, and under them the name of the song, HOUSE ONE. A white dot
  before the name means the song has changes that are not saved yet. Switching a song to play in song mode counts
  as a change, which is why the pictures of House One, played in song mode, show the dot;
- the name of the screen, TRACKS, on the right.

**The four tracks**, one row each, in the colours they keep on every screen: track 1 blue, track 2 green, track 3
yellow and track 4 orange. Tracks 1 to 3 are synth tracks; track 4 is the drum track. Each row shows:

- the track's number on a tile in its colour. The selected track's tile is lit, and its name is white: here track 2;
- the [sound](synthesis-basics.md#sound-and-synthesis) and the engine that plays it, such as FM PLUCK on DIGITAL. On the
  drum track, the kit and DRUMS;
- LVL, PAN and LEN: the track's level as a percentage, its place between
  [left and right](synthesis-basics.md#level-and-pan), and its length in
  [steps](synthesis-basics.md#tempo-steps-and-patterns);
- the 64 steps of the pattern, in four groups of 16. A lit step holds a note, and the white mark under them is the
  playhead, the step playing now;
- on the right, a bar that shows the track's level.

**The four dials** at the bottom:

- [SWING](synthesis-basics.md#tempo-steps-and-patterns), for the whole song: how far every second step is pushed late,
  for a shuffle;
- LEVEL, STEPS and PAN, for the selected track: the same values as LVL, LEN and PAN in its row.

The white frame marks the dial the arrow keys change; "The dials" below shows how.

**The key hints** fill the bottom line: `SPACE PLAY  S+1..4 TRACK  , . SOUND  ; " TEMPO  ARROWS DIALS  1 0 OCTAVE`.
Messages show there for a moment too.

## Playing notes

The letter and number keys are a [piano](synthesis-basics.md#notes-octaves-and-velocity). The bottom letter row plays
the lower octave, and the row of keys from `Q` the octave above it:

```
  2 3   5 6 7      the black keys, upper octave
 Q W E R T Y U     C4 to B4
  S D   G H J      the black keys, lower octave
 Z X C V B N M     C3 to B3
```

`1` moves both octaves down by one, and `0` moves them up, two octaves down and three up at most. Every note plays at
the same strength: like the FM-1's keys, the Next's keys have no velocity.

Play a chord: the Next's keyboard reads up to four keys at once cleanly.

The song's key and scale can change what the keys play: chapter 5 explains KEY.

## Choosing a track

Hold `SYMBOL SHIFT` and press `1`, `2`, `3` or `4` to select a track. Its tile lights, the dials show its values,
and the keyboard plays its sound.

Track 4 is the drum track. With it selected, the keys are 16 drum pads, laid out four by four:

```
 1 2 3 4
 Q W E R
 A S D F
 Z X C V
```

The block to their right, `5` to `8`, `T` to `I`, `G` to `K` and `B` to `M`, plays the same pads again, so you can
roll two hands over one drum. Chapter 4 shows the full map.

## Picking a sound

On TRACKS, `,` and `.` step the selected track to the previous and the next sound. Its name shows in the track's
row, and you hear it on the next note. On the drum track, they step through the kits.

To see the whole list, press `C+P`. This opens PRESETS, the first card of SAVE's page screen.

![The PRESETS card (C+P): the sounds of the selected track, with the other cards of SAVE beside it](images/presets.png)

PRESETS lists SLOOP's sounds down the left, grouped by kind: BASS, KEYS, ORGN (organs), PAD, LEAD, PLCK (plucks),
STAB and FX. On the drum track, the list holds the kits. Your own sounds load from the USER card (chapter 7).

The white bar marks a sound. `UP` and `DOWN` move it, and `ENTER`, `LEFT` or `RIGHT` loads it on the selected track.
The piano keys still play, so you can try each sound as you go.

The line at the top shows the transport, the tempo (`BPM 122`), the selected track (`TRACK 2`) and the page screen's
name, SAVE. The footer shows the selected track's steps, its engine and its sound.

The other cards, USER, SECTION, TOOLS and FILE, are for chapters 7 and 8. `BREAK` goes back to TRACKS.

## Play and stop

`SPACE` starts the song, and `SPACE` again stops it. While it plays, the triangle in the header is white, the bar and
beat count, and the playhead runs along each track's steps. Stopped, the transport is a grey square and LOOP
stands in place of the bar and beat.

Mind `ENTER`: on TRACKS it is REC, which records what you play (chapter 6). While the song is stopped, it opens the
red REC READY screen; press `ENTER` again to leave it. While the song plays, `ENTER` records at once into the
selected track, adding to what is there, and `ENTER` again stops recording. `EDIT` undoes the take.

## The tempo

`;` lowers the [tempo](synthesis-basics.md#tempo-steps-and-patterns) by 1 BPM, and `"` raises it by 1. With `CAPS SHIFT`
held they change it by 10. Held down, they repeat. The header shows the tempo in large figures.

## The dials

`UP` and `DOWN` move the white frame from dial to dial. `LEFT` and `RIGHT` change the framed dial by 1, and by 10
with `CAPS SHIFT` held. Held down, they repeat.

STEPS sets how many of the 64 steps the selected track plays before it starts again from its first step.

## Opening House One

House One is the demo song that the install puts on the card: "House One" by Teachie Beachie, from the TATER project.

OPEN lists the songs even while the music plays, but `ENTER` loads one only while it is stopped; otherwise the
bottom line says `STOP FIRST`. Press `SPACE` to stop, there or on TRACKS.

Press `S+O`. This opens the SAVE layer, whose title reads SONG. Its 16 tiles sit like the keys
`1 2 3 4 / Q W E R / A S D F / Z X C V`, and each tile shows its key in its corner. The third row holds the files:
OPEN, SAVE, SAVE AS and NEW SONG.

![The SAVE layer (S+O; its title is SONG): the sections, the files and the song](images/save-layer.png)

Press `A` for OPEN. It lists the songs in `C:/NEXTBOX/SONGS/`, with the sections each one holds and, when the Next
has a clock, the date it was saved.

![OPEN (S+O, then A): the songs on the card](images/open.png)

`UP` and `DOWN` move the bar to HOUSE ONE. Press `ENTER` to load it. If the song you had has unsaved changes, the
bottom line asks `ENTER AGAIN: LOSE CHANGES`: press `ENTER` again within 3 seconds to load House One anyway; any
other key keeps your song. `BREAK` goes back to the SAVE layer without loading.

Once it has loaded, Nextbox goes back to TRACKS, with HOUSE ONE in the header. `SPACE` would now play the loop that
is loaded, over and over: song mode, which plays the sections in the song's order, is not saved with a song, so it
is off after loading.

To hear the whole song, switch song mode on:

1. Press `S+O` to open the SAVE layer again.
2. Press `Z`. Its tile, in the bottom row, reads LOOP and turns to SONG with a white band, and the line under the
   title says SONG MODE. The picture of the SAVE layer above shows it on. `Z` again switches it off.
3. Press `S+O` to close the layer.

Press `SPACE`: House One plays its sections in the order of its song, A, B, C, C, D and C, four bars each. Switching
song mode on counts as a change, so the white dot shows before HOUSE ONE in the header.

While it plays, try `S+1` to `S+4` and the keys of each track, `,` and `.` for other sounds, and the tempo. Nextbox
saves your changes into House One's file by itself, once the music is stopped and no key has been pressed for 10
seconds (chapter 8). Chapter 2 tells you how to get the original
back.
