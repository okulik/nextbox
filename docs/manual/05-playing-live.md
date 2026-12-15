---
title: Playing live
weight: 5
---

# Playing live

Four layers turn the keyboard into a performance tool while the song plays: PUNCH for effects, ROLL for repeats,
KEY for the song's key and chords, and MIX for mutes, solos and fills. This chapter takes them one by one, and ends
with the soft and hard hits of the drum track.

## The four layers

Each layer opens with `SYMBOL SHIFT` and a letter, and stays open until you close it: the same keys again, or
`BREAK`, which goes back to the screen you opened it from. Opening one layer while another is open replaces it.

| Keys | Layer | What it is for |
|:-----|:------|:------------------------------------------|
| `S+F` | PUNCH | an effect on the whole mix while you hold a key |
| `S+A` | ROLL | notes or drums that repeat while you hold them |
| `S+K` | KEY | the song's key, its scale and the chords the keys play |
| `S+G` | MIX | mute, solo, fills, the tap tempo and the levels |

Inside a layer, these keys work as they do on TRACKS:

- `SPACE` plays and stops;
- `S+1` to `S+4` select a track;
- `,` and `.` change the selected track's sound;
- `;` and `"` change the tempo, except in PUNCH, which takes them for FADE;
- `EDIT` and `C+EDIT` undo and redo.

`UP` and `DOWN` pick a dial at the bottom of the layer, and `LEFT` and `RIGHT` turn it, by 10 with `CAPS SHIFT`
held. The bottom line lists the layer's keys, and its messages show there for a moment.

The header of every layer shows its name in large letters, a short line under it, the transport, the bar and beat,
the tempo and the selected track.

## PUNCH: effects you punch in

`S+F` opens PUNCH. Each key holds an [effect](synthesis-basics.md#effects): hold the key and the effect runs on the
whole mix; let go and it stops. One effect runs at a time: a new key takes over from the one before.

![PUNCH (S+F): an effect on each key while it is held, and the dials FILTER, DUST, DUCK and TRK FLT](images/punch.png)

The 16 keys of the block `1 2 3 4 / Q W E R / A S D F / Z X C V` hold these effects, on the left of the screen:

| Keys | Effects |
|:-----|:---------------------------------------------------|
| `1` to `4` | LOOP 4, LOOP 8, LOOP16, LOOP32: a 1/4, 1/8, 1/16 or 1/32 note of the mix, played again and again |
| `Q` to `R` | STUTT (a stutter in 1/16 triplets), REV (reverse), STOP (a tape stop), HALF (half speed) |
| `A` to `F` | LOW and HIGH (a low-pass and a high-pass sweep), PHONE (a telephone sound), CRUSH (fewer bits) |
| `Z` to `V` | ALIAS (a lower sample rate), GATE (a 1/16 gate), ECHO (a dotted 1/8 echo), WOBBLE (a tape wobble) |

The block to their right holds 11 more, on the right of the screen:

| Keys | Effects |
|:-----|:---------------------------------------------------|
| `5` `6` `7` | K LOW, K MID, K HIGH: the lows, the mids or the highs cut away |
| `T` `Y` `U` | REWIND (a record pulled back), OCT UP (the mix an octave up), FLANGE (a flanger sweep over a bar) |
| `G` `H` `J` | PAN (the mix in mono, swung left and right once a beat), FREEZE (the mix held in the reverb), LOOP8T (a 1/8 triplet loop) |
| `B` `N` | MONO (left and right in one), FADE (the mix fades out over two beats) |

`8`, `I`, `K` and `M` do nothing here. The loops and the gate follow the tempo and start on the beat grid. The tile of
the effect you hold turns white. A held effect goes on over a stop, until you let go.

**The throws.** Hold `TRUE VIDEO` for REV THROW: every track's reverb send goes full while you hold it. Hold
`INV VIDEO` for ECHO THROW: the same for the delay [sends](synthesis-basics.md#effects). Hold both for both. The line
under the title says which throw is on (HOLD + KEY when none is). A throw works alone or with an effect key, and changes
nothing in the song.

**FADE.** `;` and `"` set FADE, from 0 to 15, shown at the top. At 0 the effects start and stop at once; higher, they
ease in and out, up to about a third of a second.

**The dials:**

- FILTER: a [filter](synthesis-basics.md#filters) on the whole mix. Left of OFF it is a low-pass (LP), right of OFF a
  high-pass (HP);
- DUST: the mix through an old sampler and a worn record, as a percentage;
- DUCK: every kick pushes the synth tracks down for an eighth note, [the pumping sound](synthesis-basics.md#effects);
- TRK FLT: the same filter as FILTER, on the selected track alone. It is the FILT value of the FX page screen
  ([chapter 7](07-sounds.md)).

FILTER, DUST and DUCK are also on the MASTER card of GLO (chapter 7).

In PUNCH the keys never play notes, and neither `1` nor `0` moves the octave: `1` is an effect key, and `0` does
nothing. Nothing you punch in is
recorded.

## ROLL: notes that repeat

`S+A` opens ROLL. Hold a key and it repeats on the beat grid at the rate RATE sets, for as long as you hold it. Hold
several keys and each repeats. Rolls play only while the song plays; stopped, a key sounds once.

![ROLL (S+A): held keys repeat at RATE while the song plays](images/roll.png)

On a synth track, the screen shows the piano keys of both rows with the note each plays. A note that is in the
pattern has white letters and a band in the track's colour: in the picture, G4, A4 and B4. A key you hold turns
white. `1` and `0` move the octave.

On the drum track, the screen shows the 16 pads with their drum names, and the block to their right rolls the same
pads. Hold `TRUE VIDEO` for a ghost roll or `INV VIDEO` for a hard one (see "Ghost and hard hits" below).

RATE, the one dial, sets the speed: 1/8, 1/16, 1/32, 32T (1/32 triplets) or 1/64. `LEFT` and `RIGHT` change it. It is
the ROLL value of GLO's MASTER card too.

While REC records ([chapter 6](06-recording.md)), a roll is recorded as repeats inside the steps, called ratchets.

## KEY: the song's key and chords

`S+K` opens KEY. Press any piano key to make its note the [key](synthesis-basics.md#keys-scales-and-chords) of the song:
the root of every synth track. The bottom line says `KEY D`, for example. In this layer the keys set the key and play no
notes.

![KEY (S+K): the song key, the scale and the chords on the piano keys](images/key.png)

The keys on the screen show what each key plays with these settings: the root green, the notes of the scale white,
the others grey. With CHORD on, each key shows the chord it plays: `M` after a note is a minor chord, `5` a power
chord, and a dash a key that plays nothing. The line under the title reads, for example, `KEY: C CHR`: the root and
the scale.

**The dials:**

- CHORD: OFF, TRIAD, 7TH, 9TH, SUS4 or POWER, for the selected track. With a chord on, each white key plays a whole
  [chord](synthesis-basics.md#keys-scales-and-chords) built from the scale: C4 the chord on the root, D4 the one on the
  second note, and on up the scale;
- SCALE: the [scale](synthesis-basics.md#keys-scales-and-chords) of all three synth tracks: CHR (chromatic, every note),
  MAJ, MIN, DOR, MIX, PEN, MPEN, HARM, PHRY, LYD, LOC, MEL, BLUES, WHOLE, DIMHW or DIMWH;
- KEYS: what the keys of the selected track play. OFF, every note as the keyboard map in [chapter 4](04-keys.md) has
  it. SNAP, every key moved down to the nearest note of the scale. WHITE, the white keys walk up the scale from the
  root at C4, and the black keys are silent;
- TRANSP: the selected track up or down, in semitones, up to 24 either way.

With CHORD on, a black key held while you play a white one changes the chord: F# swaps major and minor, G# adds the
seventh, A# makes it a sus4, C# adds the ninth and D# plays an inversion. You can hold several.

On the drum track, KEY shows only SCALE.

The SEL card of the SEL ARP page screen (chapter 7) shows the same settings for the selected track.

## MIX: mute, solo, fill and tap

`S+G` opens MIX.

![MIX (S+G): mutes, solos, fills, the tap tempo and the track levels](images/mix.png)

| Key | Tile | Does |
|:-------|:---------------|:-----------------------------------------------|
| `1` to `4` | MUTE 1 to MUTE 4 | mute or unmute the track. A muted track's tile turns grey, and TRACKS shows MUTE in its row |
| `Q` to `R` | SOLO 1 to SOLO 4 | solo or unsolo the track. Several solos add up. TRACKS shows SOLO in the row |
| `A` | FILL | a fill, for as long as you hold it |
| `S` | BAR | a fill for the whole next bar; press it again before the bar to cancel |
| `V` | the tempo | tap the tempo: two taps or more |

A muted track fades out in a few milliseconds and its pattern runs on in time, so it comes back on the beat.

**Fills.** A fill plays the steps you marked FILL and leaves out the steps you marked NO FILL (chapter 6, "STEPS").
The FILL and BAR tiles turn white while their fill plays; BAR has a white band while it waits for the next bar. `S`
says `FILL: NEXT BAR`, and again `FILL BAR OFF`.

**Tap tempo.** Tap `V` on the beat. From the second tap the tempo follows the last three gaps between taps; a pause
of over 2 seconds starts a new count. The tile shows the tempo and flashes on each beat. The tile `C` reads TAP> and
points at it.

**The dials** 1 to 4 are the levels: tracks 1 to 3, and the drum level for 4. `UP` and `DOWN` pick one, `LEFT` and
`RIGHT` change it, whatever track is selected.

Set the drums' loudness with dial 4 here, or with LEVEL on DRUMS (chapter 6): both set the drum level, which GLO's
DRUMS card shows as LVL (chapter 7). MIX and DRUMS show it as a percentage, GLO in SLOOP's own steps from 0 to 127,
so the pictures of House One show 24 here and on DRUMS, and 31 on GLO. The LVL in track 4's row on TRACKS is another
value, 81 in the pictures: the drum level is the one to use.

In MIX, neither `1` nor `0` moves the octave: `1` is a tile, and `0` does nothing. The keys play no notes.

## Ghost and hard hits

The Next's keys have no velocity, so the drum track plays each hit at one of four levels: GHOST, SOFT, NORM and HARD.
A plain hit is NORM. Hold `TRUE VIDEO` while you hit a pad for a ghost hit, soft and dark, or `INV VIDEO` for a hard
one. The screens write them as `TV` and `IV`.

This works wherever the pads play: on TRACKS, in ROLL and in DRUMS' KIT and SOUND groups, for example. While REC
records, each hit is recorded at its level. SOFT is set by hand, in STEPS or DRUMS (chapter 6).

On a synth track, `TRUE VIDEO` and `INV VIDEO` do nothing except in PUNCH, where they are the throws.
