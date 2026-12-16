---
title: Shaping sounds
weight: 7
---

# Shaping sounds

Every [sound](synthesis-basics.md#sound-and-synthesis) of Nextbox is a set of values on SLOOP's sound pages, and the
page screens show them all. This chapter goes through each page screen card by card, then SAVE's cards: the presets,
your own sounds and the tools.

## How the page screens work

[Chapter 4](04-keys.md) shows the keys that open the page screens. In short:

| Keys | Page screen |
|:-----|:--------------------------------------|
| `C+N` or `S+N`, `C+L` or `S+L` | ENV LFO |
| `C+F` | FX |
| `C+K`, `C+A` | SEL ARP |
| `C+E` | EDIT |
| `C+G` | GLO |
| `C+P` or `S+P` | SAVE's cards |

A page screen shows the pages of the selected track. Each card holds one page, or a page and the one that continues
it (ENV and ENV DEST, for example), as a second row of values. Each value's label is in the colour of the FM-1 knob
that turns it: blue, green, yellow and orange.

`UP` and `DOWN` walk the white frame over the values in reading order, `LEFT` and `RIGHT` change the framed one (by 10
with `CAPS SHIFT` held), and the key that opened the screen moves the frame to the next card. The piano keys play, so
you hear the change as you make it. `S+1` to `S+4` show another track's pages; `BREAK` goes back to TRACKS.

A card marked GLOBAL holds values of the whole song, the same whatever track is selected. The others belong to the
selected track and its sound.

The cards show a graph where SLOOP draws one: the envelope's curve, the LFO's wave, the effect sends, the slicer's
steps and the scale. The graphs are in the selected track's colour.

On the drum track, ENV LFO and SEL ARP do not open (`DRUM TRACK`), and `C+E` opens DRUMS
([chapter 6](06-recording.md)). FX and GLO open, FX without its FX card.

## ENV LFO

`C+N` opens ENV LFO with the frame on ENV, and `C+L` with the frame on LFO.

![The ENV and LFO page screen (C+N)](images/page-env.png)

**ENV**, the [envelope](synthesis-basics.md#envelopes): how the sound's level moves from the moment you press a key.

- ATK (attack): how long the sound takes to rise;
- DEC (decay): how long it then takes to fall to SUS;
- SUS (sustain): the level it holds while the key is down;
- REL (release): how long it takes to die away once the key is up.

Its second row, ENV DEST, sends the same envelope elsewhere: FLT to the brightness (the filter), PIT to the pitch, SHP
to the engine's own shape, each up or down. ESYNC ON makes ATK, DEC and REL note lengths of the tempo in place of
milliseconds.

**LFO**, [a slow wave](synthesis-basics.md#lfos) that moves a value up and down:

- RATE: its speed, in Hz;
- WAVE: SIN, TRI, SAW, SQR or S&H (a random step);
- PHS: where in its cycle it starts;
- FADE: how long it takes to come in.

Its second row: SYNC locks the wave to a note length of the tempo (OFF, 4BAR down to 1/32; RATE is then left
aside), TRIG NOTE starts it again at each new phrase where FREE lets it run on, and POL BI swings both ways where UNI
swings up only.

**LFO DEST**: where the LFO goes, and how far. PIT gives a vibrato, FLT a filter wobble, SHP moves the engine's shape,
AMP gives a tremolo.

## FX

`C+F` opens FX: the track's [effects](synthesis-basics.md#effects), and the delay and reverb they send to.

![The FX page screen (C+F)](images/page-fx.png)

- **FX**: DST, the track's drive; then how much of it goes to the chorus (CHO), the delay (DLY) and the reverb (REV):
  its [sends](synthesis-basics.md#effects), also drawn as bars.
- **FILTER**: FILT, the track's own one-knob filter. Left of OFF it is a low-pass, right a high-pass. PUNCH's TRK FLT
  ([chapter 5](05-playing-live.md)) is the same value.
- **SLICER**: SLCR chops the sound in time with the tempo: OFF, GATE or STUT (stutter). PAT picks one of 16
  patterns, RATE the speed (1/8 to 32T), DEPTH how deep. The graph shows the pattern's 16 steps.
- **INSERT**: INSRT is one more effect on this track alone: OFF, SOFT, HARD, FOLD, FUZZ, CRUSH, PHASR, FLANG or CHOR.
  INS A, INS B and INS C set it, and change meaning with the type: drive, tone and level for SOFT to FUZZ; bits,
  sample rate and a low-pass for CRUSH; rate, depth and feedback for PHASR, FLANG and CHOR. MIX, on the second row,
  sets how much of it you hear.
- **DLY**, GLOBAL: the delay all tracks send to. TIME as a note length of the tempo, FDBK (how much each echo feeds
  the next), COLR (the tone of the echoes) and MIX.
- **REV/CHO**, GLOBAL: the reverb's SIZE and DAMP (how dull its tail is), and the chorus's rate (CRT) and depth
  (CDP).

On the drum track, the FX card is missing; FILTER, SLICER and INSERT work on the whole kit. The drums' own reverb and
delay sends are on GLO's DRUMS card.

## SEL ARP

`C+K` opens SEL ARP with the frame on SEL, and `C+A` with the frame on ARP.

![The SEL and ARP page screen (C+K)](images/page-sel.png)

**SEL**: what the keys of this track play.

- ROOT: the track's [key](synthesis-basics.md#keys-scales-and-chords). KEY (chapter 5) sets it for all three synth
  tracks at once;
- SCL: the track's [scale](synthesis-basics.md#keys-scales-and-chords). KEY's SCALE sets all three synth tracks; SCL
  here sets this track alone;
- QNT: OFF, SNAP or WHITE, the setting that KEY calls KEYS;
- CHORD: OFF, TRIAD, 7TH, 9TH, SUS4 or POWER.

The keyboard on the card shows the scale: the root white, the scale's notes in the track's colour.

Its second row, SEL 2: TRN transposes the track, in semitones. STRUM plays a chord's notes one after another, like a
strummed guitar: right of 0 from low to high, left from high to low. VLEAD ON voices each chord nearest the one before,
so a chord progression moves smoothly.

**ARP**, the [arpeggiator](synthesis-basics.md#arpeggiators): hold a chord and it plays the notes one by one.

- MODE: OFF, UP, DN, UPDN, RND, ORD (the order you pressed them), REPEAT, DNUP, UP+8, CONV, DIVG, PINKY, THUMB, WALK
  or CHORD;
- RATE: the speed, as a note length;
- OCT: how many octaves it climbs, 1 to 4;
- GATE: how long each note sounds.

Its second row: SWG (swing), PROB (the chance each note plays), HOLD (ON keeps the notes going after you let go; with
MODE OFF it holds the chord you play, without an arpeggio) and ORD (NOTE plays the notes in pitch order, PLAY in the
order you played them).

## EDIT

`C+E` opens EDIT: the values of the track's [engine](synthesis-basics.md#the-engines), and how its
[voices](synthesis-basics.md#polyphony-and-voices) play.

![The EDIT page screen (C+E): the pages of the track's engine, and VOICE](images/page-edit.png)

The first two cards are the engine's own, named as SLOOP names them: on DIGITAL, OPS and MOD, as in the picture. The
values change with the engine:

| Engine | Its sound | First card | Second card |
|:-------|:----------|:-----------|:------------|
| ANALOG | virtual analogue: two [oscillators](synthesis-basics.md#oscillators) and a filter | OSC: WAVE, DTN, MIX, NOIS | FLT: CUT, RES, DRV, KTR |
| DIGITAL | FM with four operators | OPS: ALG, R2, R3, R4 | MOD: IDX, MDEC, FB |
| PHASE | phase distortion, as the Casio CZ | PHS: WAVE, WAVE2, DCW, ENV | LINE: DTN, LINE, SUB |
| LOFI | an 8-bit sound chip | CHIP: CHIP, WAVE, DUTY, CRSH | MOTN: SWP, VIB, ARP, TONE |
| SAMPLE | recorded instruments | SET: SET, TUNE, BITS, LOOP | TONE: CUT, DRV |
| VOICE | a singing voice: choirs, talkbox | VOWL: VOWL, VOWL2, TALK, SHIFT | TONE: BUZZ, BRTH, Q, RAND |
| TRIO | three oscillators | OSC: WAVE, INT2, INT3, DTN | TONE: MODE, CUT, RES, PW |
| WHEEL | a tonewheel organ | BARS: REG, SUB, BODY, TOP | TONE: PERC, CLICK, DRV, ROTR |
| GRAIN | granular | GRAN: SRC, POS, SIZE, DENS | SPRY: PTCH, SPRD, RAND, TONE |
| FM6 | FM with six operators, from DX7 patches | OPS: ALG, FB, MLVL, MRAT | PATCH: MEG, VMOD, DTUN, PTCH |
| PHYS | physical models: strings, bars, drum heads | BODY: MODEL, STRC, BRIT, DAMP | EXCT: POS, ACC, BOW, EXC |
| NOISE | noise, from analogue to digital | SRC: MODE, COLR, FREQ, RES | MOVE: TRK, DENS, DRFT, CRSH |

On ANALOG a FILTER card follows: TYPE (LP, BP or HP), CUT, RES and KTR, the same filter as the FLT card with its type.

**VOICE**: VCE is POLY (chords), MONO (one note at a time), LEG (one note, gliding on without a new start) or UNI
(voices stacked and detuned). GLD sets the glide from note to note, GLMOD whether it is a RATE or a TIME, and PRIO which
note a MONO track plays when you hold several: LAST, LOW or HIGH.

Its second row, VOICE 2: ALLOC (ROT or REUSE, how voices are handed out), DTUNE (the detune of UNI), PAN and MUTE.

The three synth tracks share eight voices. ANALOG, DIGITAL, PHASE, LOFI, SAMPLE, TRIO, WHEEL and NOISE play up to eight
notes at once, FM6 six, VOICE four, GRAIN and PHYS three.

## GLO

`C+G` opens GLO: the values of the whole song.

![The GLO page screen (C+G)](images/page-glo.png)

- **GLOBAL**: BPM, the [tempo](synthesis-basics.md#tempo-steps-and-patterns), from 40 to 240; SWING, the song's swing,
  as SWING on TRACKS; CLICK, the metronome: OFF, REC (while a track records) or ON (whenever the song plays); TUNE, the
  tuning of the whole song, up to 50 cents either way.
- **MASTER**: DUST, DUCK and FILT, as PUNCH's DUST, DUCK and FILTER (chapter 5); ROLL, the rate of ROLL.
- **DRUMS**: LVL, the drum level, as a percentage from 0 to 100: the same value as dial 4 of MIX and LVL in track 4's
  row on TRACKS (chapter 5); REV and DLY, the drums' reverb and delay sends.
- **TEXTURE**: a sound bed under the whole mix. SRC picks it: OFF, VINYL, TAPE, RAIN, WIND, RADIO, ROOM, or USR1 to
  USR4. LEVEL and TONE (a low-pass left of OFF, a high-pass right) shape it, and MOVE sets how much it breathes. On
  the second row, RATE is how many bars a breath takes, WHEN is PLAY (only while the song plays) or ALWAYS, and DUCK
  ON lets the kick pump it.

## SAVE's cards

`C+P` or `S+P` opens SAVE's page screen with the frame on PRESETS. So does `C+O` on any screen but TRACKS and DRUMS,
where it opens SONG. The same key again moves the frame to the next card: PRESETS, USER, SECTION, TOOLS, FILE, and
round to PRESETS. Its messages show on the top line.

![The PRESETS card (C+P): the sounds of the selected track, with the other cards of SAVE beside it](images/presets.png)

On USER, SECTION, TOOLS and FILE, `UP` and `DOWN` walk the values across the four cards, and `LEFT` and `RIGHT` change
the framed one. A value that does something reads GO: `RIGHT` asks first, `AGAIN: SAVE` for example, on the top line,
and a second `RIGHT` within 1.5 seconds does it. Any other key, or 1.5 seconds without the second `RIGHT`, cancels
it, and that key then does its own job: `SPACE` still plays and stops.

SECTION and FILE belong to the song: [chapter 8](08-songs-and-files.md) explains them.

## Presets

PRESETS lists SLOOP's 153 factory sounds, grouped by kind: BASS, KEYS, ORGN (organs), PAD, LEAD, PLCK (plucks and
bells), STAB and FX. On the drum track it lists the kits. The sound the track has is marked `>`.

`UP` and `DOWN` move the white bar, and `ENTER`, `LEFT` or `RIGHT` loads the sound under it onto the selected track.
On TRACKS, `,` and `.` step through the same list.

A new sound changes only the sound: the track's pattern, level, pan, key, scale, chord and filter stay.

PRESETS lists the factory sounds in SLOOP's order.

## Your own sounds

USER keeps up to 32 sounds of your own. Shape a sound, then:

- SLOT picks a place, 1 to 32;
- SAVE (GO) keeps the selected track's sound there, as `SAVED U01`;
- LOAD (GO) puts the sound of the slot onto the selected track, as `LOADED U01`, even while the song plays;
- ERASE (GO) empties the slot.

SAVE, LOAD and ERASE work while the song plays too. An empty slot says `EMPTY SLOT`, and the drum track has no sound
to keep (`DRUM TRACK: NO SOUND`).

Your sounds are kept with your settings in `C:/NEXTBOX/SETTINGS.CFG`, not in a song, so every song can load them.
PRESETS does not list them: USER loads them.

## TOOLS

TOOLS holds three GO values, for the selected track or the loop:

- CLRSQ: clears the selected track's pattern, as `DELETE` held does (`PATTERN CLEARED`). `EDIT` brings it back;
- INIT: the selected track's sound back to its engine's first sound and its starting values (`SOUND INIT`);
- NEW: a new loop: the four tracks back to their starting sounds, empty patterns and 90 BPM. It stops the song, in
  loop mode and in song mode alike. The sections A to D, the song order and the mode stay (`NEW LOOP, A-D KEPT`).
  Chapter 8's NEW SONG empties those too.
