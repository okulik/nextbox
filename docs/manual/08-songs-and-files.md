---
title: Songs and files
weight: 8
---

# Songs and files

A song is more than one loop. This chapter shows how a song keeps four sections, how you play them live or in order,
and how songs go onto the Next's card and come back.

## What a song holds

A song holds:

- **the loop**: the four tracks as they play, with their sounds, patterns and kit, and the tempo, the swing and the
  key. Everything in the chapters before changes the loop;
- **the sections A to D**: four loops kept in the song, each a whole loop as above. You keep the loop in a section,
  and bring a section back into the loop;
- **the song order**: up to 16 entries, each a section and how many bars it plays.

Each song is one file on the Next's card. Song mode, which plays the song order, is not kept in the file: a song
opens in song mode when its song order is its own ("Song mode" below).

## The SAVE layer

`S+O` opens the SAVE layer, whose title reads SONG. It holds the sections, the files and the song.

![The SAVE layer (S+O; its title is SONG): the sections, the files and the song](images/save-layer.png)

| Keys | Tiles | Do |
|:-----|:------|:----------------------------------------------|
| `1` to `4` | A, B, C, D | play a section |
| `Q` to `R` | SAVE A to SAVE D | keep the loop in a section |
| `A` | OPEN | open a song |
| `S` | SAVE | save the song into its file |
| `D` | SAVE AS | save the song under a new name |
| `F` | NEW SONG | start a new, empty song |
| `Z` | LOOP MODE or SONG MODE | switch song mode off or on |
| `X` | SONG REC | record the song order as you play |
| `V` | SONG | open SONG, the song order |

The header shows the line SONG MODE, SONG REC, or PLAY  STORE when neither is on; then the song's name, after a white
dot while it has unsaved changes; the tempo, and STOPPED or PLAYING. The panel on the right lists the keys, and under
the tiles SECTION names the section playing in the loop; it shows `-` while the song order plays, as in
the picture.

The section tiles show the sections: one that holds a loop in its colour, an empty one grey. The section playing
outside the song order is lit (none while the order plays, as in the picture), and the one asked for next has a
white band.

`S+O` again or `BREAK` closes the layer, back to the screen you opened it from. `A`, `S`, `D`, `F` and `V` close it
too, on their way. Another layer key closes it and opens that layer.

`SPACE`, `ENTER` and `S+1` to `S+4` work here as on TRACKS. The arrows do nothing.

## Sections A to D

**Keep the loop in a section.** `Q`, `W`, `E` or `R` copy the loop into section A, B, C or D: `SAVED A`. Over a
section that holds a loop, the first press asks `AGAIN: A`, and a second press within 3 seconds replaces it.

**Play a section.** `1` to `4`:

- while the song plays, the section starts at the next bar, every track from its first step: `NEXT: B`. You never lose
  the beat;
- while it is stopped, the section becomes the loop at once: `LOADED B`;
- an empty section says `EMPTY B`.

A section loaded while the song is stopped replaces the loop: keep the loop in a section first if you want it
back.

The TRACKS header shows A to D in their colours and lights the section playing: while the song order plays, the
section of the entry playing; otherwise the section last played with the section keys or the quick chain, loaded or
kept, which stays lit while the song is stopped. The song order's entries light only while it plays. Once a song
opens, none is lit until a section plays. REC and DRUMS show the same. The SAVE layer lights the section playing
outside the song order (none while the order plays); SONG marks the entry playing.

**The SECTION card.** SAVE's page screen ([chapter 7](07-sounds.md)) has a SECTION card. SECT picks a section, and
three GO values work on it, only while the song is stopped:

- SAVE keeps the loop in it, asking `AGAIN: SAVE` first: `SAVED SECTION A`;
- LOAD makes it the loop: `LOADED SECTION A`;
- ERASE empties it, and takes it out of the song order: `ERASED SECTION A`. There is no undo.

While the song plays, ERASE says `STOP BEFORE ERASE`, LOAD `STOP BEFORE LOAD` and SAVE `STOP BEFORE SAVE`.

## The quick chain

While the song plays, open the SAVE layer and tap several section keys: `1`, `2`, `2`, `3`, say, up to 8 taps. The
first plays at the next bar, and the line under the title reads `CHAIN A B B C`. Close the layer: each section then
plays in turn for the length of its longest pattern, and the chain goes round and round.

A single section tap ends the chain, and so does stopping the song.

## Song mode

A song opens in song mode when its song order is its own: an order that differs from the one a new song starts
with, and names only sections that hold a loop. Any other song opens in loop mode, as does a song opened while SONG
REC runs.

`S+O`, then `Z`, switches song mode on: the tile reads SONG MODE with a white band, and the bottom line says
`SONG MODE`. `Z` again switches it off: the tile reads LOOP MODE, and the bottom line says `LOOP MODE`. The switch
changes nothing in the song, so it leaves no white dot.

In song mode, `SPACE` plays the song order from its first entry and stops at its end; then the loop you had comes back.
A song order that names an empty section does not start: `EMPTY SECTION: REC`.

While the song plays in song mode, REC waits (`STOP THE SONG FIRST`) and the section keys say `SONG PLAYS`.

Arming REC switches song mode off.

## SONG REC

SONG REC writes the song order as you play it. Press `S+O`, then `X`:

1. If no section plays yet, `X` says `PICK A PART`: play one with `1` to `4`.
2. From the next bar (`REC: NEXT BAR`), every section you play, and for how many bars, goes into the song order. The
   SONG REC tile has a red band.
3. `X` again, or a stop, ends it. The bottom line says how many entries it wrote, for example `SONG PARTS 5`.

SONG REC records what a quick chain plays too. While it runs, `Z` says `REC IS ON`. Starting it switches song mode
off; switch it on to hear the order back. While the song plays in song mode, `X` says `STOP FIRST`.

## SONG: the song order

`C+O` on TRACKS or DRUMS opens SONG, and so does `V` in the SAVE layer.

![SONG (C+O): the song order and the sections](images/song.png)

The list shows the 16 entries. Each has its number, its section as a lettered tile, a bar for its length and its bars;
EMPTY marks an entry whose section is empty. The `>` marks the entry the dials change, and the bar of the entry
playing shows how far it has played. Entries past the song's length are dim. On the right, SECTIONS says which hold a
loop (USED) and which are EMPTY. The header says SONG MODE in orange or LOOP MODE.

The picture shows House One's order: A, B, C, C, D and C, four bars each.

**The dials**, `UP` and `DOWN` to pick, `LEFT` and `RIGHT` to change:

- ENTRY: the entry under the `>`, and how many there are (`1/6`);
- SECTION: that entry's section, A to D;
- BARS: how many bars it plays, 1 to 64;
- LENGTH: how many entries the song has, 1 to 16.

SECTION, BARS and LENGTH change only while the song is stopped (`STOP FIRST`).

**The keys**, as the bottom line lists them:

- `ENTER` keeps the loop in the section of the entry under the `>`. Over a section that holds a loop it asks
  `ENTER AGAIN: REPLACE`;
- `1` switches LOOP and SONG mode;
- `0`, then `0` again within 3 seconds (`0 AGAIN: LOAD`), loads that entry's section into the loop. Unsaved work in the
  loop is replaced;
- `SPACE` plays and stops;
- `BREAK` goes back to TRACKS.

`ENTER`, `1` and `0` work only while the song is stopped (`STOP FIRST`).

## Where songs are kept

Songs are kept in `C:/NEXTBOX/SONGS/`, one `.nxb` file each, named after the song: `HOUSE ONE.nxb`. A new song is
named SONG-001, SONG-002 and on, the lowest number free in the folder.

A save writes the new file beside the old one first, as `~SAVING.TMP`, and replaces the old file only once the new one
is whole and checked. If the Next loses power during a save, the next start finds the song whole, old or new.

`C:/NEXTBOX/SETTINGS.CFG` keeps your settings, your own sounds and the name of the song you worked on last, so the
next start opens it again.

## OPEN

`S+O`, then `A`, opens OPEN: the songs in `C:/NEXTBOX/SONGS/`.

![OPEN (S+O, then A): the songs on the card](images/open.png)

Each row shows a song's name, OPEN in green for the song you have open, the sections it holds as coloured letters,
and, when the Next has a clock, the date of its last save (SAVED). The count of songs is under the list. The panel under
it shows the song under the bar: its name, how many sections it holds, and `ENTER: LOAD`, with the song it replaces.

- `UP` and `DOWN` move the bar;
- `,` sorts the list by name, `.` by date, newest first. BY NAME or BY DATE shows at the top right. Without a clock,
  by date keeps the card's order;
- `ENTER` loads the song under the bar;
- `SPACE` plays and stops the song, as on TRACKS;
- `DELETE` deletes its file;
- `BREAK` goes back to the SAVE layer.

OPEN lists the songs while the song plays, but loads and deletes only while it is stopped: otherwise the bottom line
says `STOP FIRST`: press `SPACE` to stop, then `ENTER` or `DELETE` again.

**Loading.** If your song has unsaved changes, `ENTER` first asks `ENTER AGAIN: LOSE CHANGES`: press `ENTER` again
within 3 seconds to load anyway; any other key keeps your song. Once loaded, Nextbox goes back to the screen under the
SAVE layer, with the new song's name in the header, in song mode when the song's order is its own ("Song mode"
above), else in loop mode.

**Deleting.** `DELETE` asks `DELETE AGAIN: GONE`, and a second `DELETE` within 3 seconds deletes the file. The row
goes at once. The song you have open cannot be deleted: `OPEN SONG`. A deleted song cannot be brought back.

## SAVE

`S+O`, then `S`, saves the song into its file, and only while the song is stopped (`STOP FIRST`). A song without a
name gets the next free SONG-nnn.

While it saves, the top right corner of TRACKS and of the SAVE layer shows SAVING, then SAVED for 2 seconds, and the
white dot before the name goes.

## SAVE AS

`S+O`, then `D`, opens SAVE AS, to save the song under another name.

![SAVE AS (S+O, then D): the name of the song, to type](images/saveas.png)

The field starts with the song's name, the cursor after it, and counts its characters (`9/32`). The songs already in
the folder are listed under it.

- The letter keys type capitals, the digits their digits, and `SPACE` a space. `S+J` types `-`, `S+0` types `_`, and
  `.` a full stop. A name holds 1 to 32 characters;
- `DELETE` rubs out the character before the cursor;
- `LEFT` and `RIGHT` move the cursor;
- `ENTER` saves;
- `BREAK` goes back to the SAVE layer, and the song keeps its name.

`ENTER` saves only while the song is stopped (`STOP FIRST`). A name with only spaces and dots says `NAME?`. If
another song has the name, `ENTER` asks `ENTER AGAIN: REPLACE`, and a second `ENTER` within 3 seconds replaces that
file.

Once saved, the song has the new name, and the file under the old name stays unchanged.

In SAVE AS, `SPACE` types a space. To stop the song, press `BREAK`, `SPACE`, then `D`: SAVE AS comes back with the
name you typed and the cursor where you left it. The name you typed stays until a save starts; once another song is
open, SAVE AS starts from that song's name.

## NEW SONG

`S+O`, then `F`, starts a new song: an empty loop at 90 BPM with the starting sounds, empty sections, the default song
order, and loop mode. Its name is the next free SONG-nnn, and it is not written to the card until you save it or the
autosave does.

If your song has unsaved changes, `F` first asks `AGAIN: NEW SONG`: press `F` again within 3 seconds. Any other key
cancels the question and then does its own job. NEW SONG works only while the song is stopped (`STOP FIRST`).

## The autosave and the FILE card

Nextbox saves the song into its file by itself, once:

- it has unsaved changes;
- the song is stopped, and REC is not armed;
- no key has been pressed for the time AUTOSAVE sets;
- neither OPEN nor SAVE AS is on the screen, and no question (an AGAIN) waits for its answer.

A key that plays (`SPACE`, `ENTER`, a section key) during an autosave stops it at once; it comes again later. The
corner shows SAVING and SAVED as for SAVE.

The FILE card, the last of SAVE's cards (chapter 7), shows the song's file:

![The FILE card of SAVE (C+P five times): autosave, the song name, when it was saved, its changes](images/file.png)

- AUTOSAVE: how long Nextbox waits after the last key: OFF, 10 S, 30 S, 1 MIN or 5 MIN. A fresh install has 10 S.
  `LEFT` and `RIGHT` change it, and it is kept in the settings;
- NAME: the song's name;
- LAST: the time since the last save: `5 MIN AGO`, say. `--` when the song came from its file and is not saved since,
  and NOT SAVED for a new song never written;
- CHANGES: NONE, or UNSAVED after a white dot.

Nextbox also saves `SETTINGS.CFG` by itself, when your settings change ([chapter 9](09-settings.md)).

## When a file action fails

The bottom line of the screen shown says why (on SAVE's cards, the top line):

| Message | Means |
|:--------|:-------------------------------------------|
| `STOP FIRST` | the song plays, or REC is armed or recording: stop first |
| `BUSY` | another file action is running: try again a moment later |
| `NO PI` | Nextbox is not connected to the Pi |
| `NO CARD` | the folder cannot be made or opened |
| `CARD FULL` | the card has no room for the song |
| `SAVE ERROR` | the save failed; the song stays unsaved |
| `BAD FILE`, `LOAD ERROR` | the file cannot be read; your song stays |
| `NEWER FILE` | the file comes from a newer Nextbox; your song stays |
| `NAME?` | the name typed in SAVE AS is not a name |
| `NO MEMORY` | the Next has no memory for the action |

Chapter 10 lists every message.

## The demo song

House One, the demo song, comes with the download: "House One" by Teachie Beachie, from the TATER project. OPEN lists
it as HOUSE ONE, with all four sections and a song order of its own, so it opens in song mode
([chapter 3](03-first-steps.md) plays it).

It is a song like any other: your changes go into its file, by SAVE or the autosave. To keep it as it is, save your
version under another name with SAVE AS first. [Chapter 2](02-installing.md) tells you how to get the original back.
