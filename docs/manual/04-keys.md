---
title: How the keys work
weight: 4
---

# How the keys work

Nextbox has no buttons or knobs of its own: the Next's keyboard does everything. This chapter shows the keyboard as a
piano and as drum pads, the two shift keys that open the layers and the pages, and the keys that move around the
screens. Chapter 11 sums every key up on one page.

## How this manual writes keys

Keys are written as the Next prints them: `ENTER`, `SPACE`, `BREAK`, `DELETE`, `EDIT`, `GRAPH`, `TRUE VIDEO`,
`INV VIDEO`. The arrow keys are `UP`, `DOWN`, `LEFT` and `RIGHT`, as the app's own key hints name them.

**S+ means `SYMBOL SHIFT` held.** `S+O` is: hold `SYMBOL SHIFT`, press `O`, let go of both.

**C+ means `CAPS SHIFT` held.** `C+P` is: hold `CAPS SHIFT`, press `P`, let go of both.

Nextbox reads the Next's own keys for `;`, `"`, `,`, `.` and the arrows. So `S+O` is never `;`, as it would be in
BASIC, and `C+5` to `C+8` are not the arrows: each key and each combination does exactly what this manual says.
`SYMBOL SHIFT` and `CAPS SHIFT` held together do nothing.

## The piano

On a synth track (tracks 1 to 3), the letter and number keys are a piano of two octaves:

```
  2 3   5 6 7      the black keys of the upper octave
 Q W E R T Y U     the white keys of the upper octave, C4 to B4
  S D   G H J      the black keys of the lower octave
 Z X C V B N M     the white keys of the lower octave, C3 to B3
```

Key by key:

```
Key    Z   S    X   D    C   V   G    B   H    N   J    M
Note   C3  C#3  D3  D#3  E3  F3  F#3  G3  G#3  A3  A#3  B3

Key    Q   2    W   3    E   R   5    T   6    Y   7    U
Note   C4  C#4  D4  D#4  E4  F4  F#4  G4  G#4  A4  A#4  B4
```

`1` moves the piano down an octave and `0` moves it up, two octaves down and three up at most. The page screens and
PRESETS show the octave in their top line, for example `OCT +1`, whenever it is not the starting octave, `OCT 0`.
NOTES shows it always.

The table holds while KEY's settings KEYS and CHORD are OFF and TRANSP is 0. KEY (chapter 5) can make the keys
follow a [scale](synthesis-basics.md#keys-scales-and-chords), play chords or transpose, just as on the FM-1.

The Next's keyboard reads up to four keys at once cleanly, so chords of three and four notes play whole.

## The drum pads

On the drum track (track 4), the same keys are 16 drum pads, four by four. The block to their right plays the same
pads again, so two hands can roll on one drum:

```
 1 2 3 4    5 6 7 8      pads 1 to 4, and again
 Q W E R    T Y U I      pads 5 to 8, and again
 A S D F    G H J K      pads 9 to 12, and again
 Z X C V    B N M        pads 13 to 16, and again (pad 16 has no double)
```

Which drum each pad plays depends on the kit. DRUMS (chapter 6) names them.

Held while you hit a pad, `TRUE VIDEO` makes a soft ghost hit and `INV VIDEO` a hard one (chapter 5). The octave keys
do nothing on the drum track.

## The keys on TRACKS

| Keys | Do |
|:-------------|:------------------------------------------|
| `SPACE` | play and stop |
| `ENTER` | REC: record what you play (chapter 6) |
| `S+1` to `S+4` | select track 1 to 4 |
| `,` and `.` | the previous and the next sound; on the drum track, the kit |
| `;` and `"` | the tempo down and up by 1; with `CAPS SHIFT` held, by 10 |
| `1` and `0` | the octave down and up |
| `UP` and `DOWN` | pick a dial |
| `LEFT` and `RIGHT` | change the dial by 1; with `CAPS SHIFT` held, by 10 |
| `EDIT` and `C+EDIT` | undo and redo (chapter 6) |
| `DELETE`, held for 2 seconds | clear the selected track (chapter 6) |
| `S+BREAK` | HOME, the settings |

Most of these work on the other screens too, unless a screen uses the key for something of its own: SAVE AS, for
one, takes the letters, the digits and `SPACE` to type a name. The bottom line of each screen lists its keys.

`GRAPH` says `NOT YET`: Nextbox has no visualiser.

## The layers: S+ and a letter

A layer lays 16 tiles over the screen, in four rows of four. The tiles sit like the keys
`1 2 3 4 / Q W E R / A S D F / Z X C V`, and each tile shows its key in its corner. In a layer, the keys do the layer's
work: mostly they work its tiles, and they play notes only where the layer is about notes, as ROLL is.

![MIX (S+G): mutes, solos, fills, the tap tempo and the track levels](images/mix.png)

| Keys | Layer | What it is for | The FM-1's button |
|:-----|:-------------|:------------------------------|:-----------|
| `S+F` | PUNCH | effects you punch in while you hold a key (chapter 5) | FX |
| `S+A` | ROLL | notes and drums that repeat while you hold them (chapter 5) | ARP |
| `S+K` | KEY | the song's key, scale and chords (chapter 5) | SEL |
| `S+G` | MIX | mute, solo, fills and the tap tempo (chapter 5) | GLO |
| `S+S` | STEPS | the 64 steps of the track, to set by hand (chapter 6) | SEQ |
| `S+E` | ERASE | erase notes as the song plays (chapter 6) | EDIT |
| `S+O` | SAVE, titled SONG | the sections, the files and the song (chapter 8) | SAVE |

A layer stays open until you close it: the same keys again, or `BREAK`. On the FM-1 a layer shows only while you hold
its button; on the Next it stays, so both hands are free. Opening one layer while another is open replaces it.

The bottom line of each layer lists its keys. On MIX it reads:

```
1-4 MUTE  Q-R SOLO  A FILL  S BAR  V TAP  ARROWS LEVELS  S+G CLOSE
```

## The page screens: C+ and a letter

A page screen shows all of one button's pages at once, as cards. Each card holds the values of one page, each value
in the colour of the FM-1 knob that turns it.

![The ENV and LFO page screen (C+N)](images/page-env.png)

| Keys | Page screen |
|:-------------|:------------------------------------------|
| `C+N` or `S+N` | ENV LFO, with the frame on ENV, the envelope |
| `C+L` or `S+L` | ENV LFO, with the frame on LFO |
| `C+F` | FX, the effects |
| `C+K` | SEL ARP, with the frame on SEL |
| `C+A` | SEL ARP, with the frame on ARP, the arpeggiator |
| `C+E` | EDIT, the engine's own pages; on the drum track, DRUMS |
| `C+G` | GLO, the global pages |
| `C+P` or `S+P` | SAVE's page screen, with the frame on PRESETS |
| `C+S` | NOTES, the piano roll; on the drum track, DRUMS |
| `C+O` | SONG, on TRACKS and on DRUMS; on other screens, SAVE's page screen |

On a page screen:

- `UP` and `DOWN` walk the values, card by card, in reading order;
- `LEFT` and `RIGHT` change the framed value by 1, and by 10 with `CAPS SHIFT` held;
- the keys that opened the screen, pressed again, move the frame to the next card of their own family: on ENV LFO,
  `C+N` stays on ENV and `C+L` steps through LFO and LFO DEST. The key hints call it `SAME KEY NEXT PAGE`;
- the piano keys play, so you hear a sound as you shape it;
- `BREAK` goes back to TRACKS.

The top line shows the transport, the tempo, the selected track and the family of the key that opened the screen,
such as ENV. The footer shows the track's
steps, its engine and sound, and the page screen's pages, such as `ENV LFO  5 PAGES`. A line above the footer lists
the keys.

On the drum track, ENV LFO and SEL ARP do not open: they say `DRUM TRACK`, since the drums have no such pages.
Chapter 7 goes through every page screen.

## The arrow keys and the dials

The arrow keys are the FM-1's knobs. `UP` and `DOWN` choose what to change: a dial on TRACKS, a value on a page
screen. The white frame shows the choice. `LEFT` and `RIGHT` turn it.

With `CAPS SHIFT` held, `LEFT` and `RIGHT` take steps of 10. Held down, the arrows repeat: the first repeat comes after
400 ms, then one every 80 ms, still in steps of 10 if `CAPS SHIFT` was held at the press. On PRESETS, `LEFT` and
`RIGHT` do not repeat, since each press loads the sound under the bar.

`;` and `"`, the tempo keys, repeat the same way. No other key repeats.

A Kempston mouse can do the same on TRACKS and on the page screens: click or hover a dial or a value, then drag or
turn the wheel to change it. Clicking a track's row selects the track. The mouse is not tested on a
real Next.

## BREAK and HOME

`BREAK` goes back. From a layer, it goes back to the screen the layer was opened from. From a page screen, NOTES,
DRUMS or SONG, it goes back to TRACKS. From OPEN and SAVE AS, it goes back to the SAVE layer. On TRACKS it does
nothing.

The REC screens do not take `BREAK`: `ENTER` leaves REC READY (chapter 6).

`S+BREAK` opens HOME, the settings menu, whose title reads MENU. It holds four tabs: SCREEN, AUDIO, SEQ and SYSTEM.

![HOME (S+BREAK): the SCREEN tab, COLOR MONO (as a fresh install has it)](images/home-mono.png)

On HOME:

- `;` and `"` pick the tab;
- `UP` and `DOWN` pick the row;
- `LEFT` and `RIGHT` set its value;
- `0` is OK (`0 OK` in the key hints): it steps the value on, and on the ABOUT row it opens ABOUT;
- `1` or `BREAK` closes HOME.

The piano keys play no notes on HOME. Chapter 9 explains each setting.
