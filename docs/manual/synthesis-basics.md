---
title: "Appendix A: Synthesis basics"
weight: 12
---

# Appendix A: Synthesis basics

This page explains the words of sound and music that the manual uses, for a reader who has never played a
synthesiser. Each section stands on its own: the chapters link to the one they need.

## Sound and synthesis

A synthesiser makes sound from numbers. It does not play recordings of an instrument, or not only: it builds each
sound from a few parts, and each part has values you can change. A *sound*, which other synthesisers call a patch or
a preset, is one set of those values. Change the values and you change the sound.

The parts follow the same chain on most synthesisers, and on SLOOP too: an oscillator makes the raw tone, a filter
shapes its colour, an envelope shapes how its level moves in time, an LFO moves a value up and down, and effects
colour the result. The sections below take them in that order. What differs from one synthesiser to another is mostly
the first part, the way the raw tone is made: SLOOP has twelve ways, its engines.

![The chain of a sound: the oscillator makes the raw tone, the filter colours it, the level shapes its loudness and the effects finish it; an LFO and an envelope move them as it plays](images/syn-chain.svg)

## Oscillators

An oscillator makes a tone that repeats, many times a second: the more often it repeats, the higher the note. The
shape of each repeat, its *wave*, decides the tone's colour:

- SIN, a sine wave: pure and soft, a tone with nothing on top;
- TRI, a triangle: still soft, a little brighter;
- SQR, a square: hollow and woody, as a clarinet;
- SAW, a sawtooth: bright and buzzy, as brass and strings;
- PWM, a pulse whose width moves: a square that shifts from hollow to thin, and sounds alive.

![The five waves, two repeats of each; the pulse of PWM grows thinner from one repeat to the next](images/syn-waves.svg)

Two oscillators a little out of tune with each other beat slowly against each other, which makes a sound fuller: that
is what *detune* (DTN) does. *Noise* (NOIS) adds a hiss of every pitch at once, for breath and percussion.

![Detune: two waves a little apart drift in and out of step, so their sum swells and fades, a slow beat](images/syn-detune.svg)

## Filters

A filter takes part of the sound away, by pitch. Most sounds start bright and are filtered darker.

- A *low-pass* filter (LP) lets the low part through and cuts the high part: the sound gets darker and rounder.
- A *high-pass* filter (HP) does the opposite: the sound gets thinner, its bass goes.
- A *band-pass* filter (BP) keeps a band in the middle: a nasal, telephone-like sound.

The *cutoff* (CUT) is the pitch where the filter starts to cut. Sweeping it is the classic synthesiser move: a
low-pass that opens slowly brightens a sound from a muffle to a buzz. The *resonance* (RES, Q) adds a peak at the
cutoff, so the filter sings and whistles as it sweeps. *Key tracking* (KTR) moves the cutoff with the note, so high
notes stay as bright as low ones. *Drive* (DRV) pushes the sound into the filter harder, for a rougher edge.

![How much of each pitch the three filters let through, from the low pitches on the left to the high ones on the right: each starts to cut at its cutoff (CUT); the dashed curve is a low-pass with resonance, a peak at the cutoff](images/syn-filters.svg)

Nextbox has filters in several places: on ANALOG and TRIO sounds, a FILT on every track (FX), and a FILTER on the
whole mix (PUNCH and GLO). FILT and FILTER are one knob: left of OFF a low-pass, right of OFF a high-pass.

## Envelopes

An envelope shapes how a value moves over time, from the moment you press a key. On SLOOP the envelope sets the
sound's level, in four stages, known by their first letters as ADSR:

- *attack* (ATK): how long the sound takes to rise to full level. Short for a pluck or a drum, long for a pad that
  swells in;
- *decay* (DEC): how long it then takes to fall to the sustain level;
- *sustain* (SUS): the level it holds for as long as the key is down;
- *release* (REL): how long it takes to die away after you let go.

![An envelope: the level rises in ATK, falls in DEC to the SUS level, holds it while the key is down, and dies away in REL once the key is let go](images/syn-adsr.svg)

A piano is a short attack, a long decay and no sustain; an organ is all sustain, starting and stopping at once. The
same envelope can also move other values: SLOOP's ENV DEST sends it to the filter, to the pitch or to the engine's
shape, so a sound can brighten as it starts and darken as it fades.

## LFOs

An LFO, a low-frequency oscillator, is an oscillator too slow to hear: a wave that rises and falls a few times a
second, or once every few bars. It does not make sound; it moves a value up and down. Sent to the pitch it makes a
vibrato, to the level a tremolo, to the filter a wobble or a slow sweep.

![An LFO sent to the pitch: where the slow wave is high the note is higher and its repeats bunch up; where it is low they spread out](images/syn-lfo.svg)

Its RATE is how fast it moves, its WAVE the shape of the movement (a smooth sine, a triangle, a ramp, a square that
jumps between two values, or S&H, a random step each cycle), and its depth how far it moves the value. SYNC ties its
speed to the tempo, so a wobble falls in time with the beat.

![The waves of an LFO, its WAVE; S&H holds a new random value each cycle](images/syn-lfo-waves.svg)

## Effects

Effects change a sound after it is made.

- *Drive* (DST) and distortion push the sound until it clips: warm at a little, fuzzy at a lot.
- *Chorus* (CHO) plays slightly delayed, slightly moving copies of the sound beside it: wider and shimmering.
- *Delay* (DLY) repeats the sound as echoes. Its TIME is set as a note length, so the echoes fall on the beat, and
  its feedback (FDBK) decides how many echoes follow.
- *Reverb* (REV) is the sound of a room or a hall: the sound's reflections, which fade slowly after it.
- A *bit crusher* (CRUSH) keeps fewer bits of the sound or a lower sample rate: the grit of old computers and
  samplers.
- A *slicer* chops the sound in time with the tempo, into a rhythm.

![The sound and its echoes: the delay repeats it on the beat, each echo quieter than the one before; the reverb follows it with many reflections that fade slowly](images/syn-echoes.svg)

![A sine wave, driven (DST) until its peaks flatten, and crushed (CRUSH) into steps](images/syn-drive-crush.svg)

SLOOP has one chorus, one delay and one reverb for the whole song. Each track sends some of its sound to them: these
amounts are its *sends*. A track with a large reverb send sounds far away, one with none sounds close and dry. A track
also has an *insert*, an effect for itself alone.

![The path of a track: its insert, then a send of its own amount to each of the song's effects, and the dry sound, all into the mix](images/syn-sends.svg)

*Ducking*, which studios call sidechain, turns some sounds down each time another one plays. On SLOOP, DUCK turns the
synth tracks down at every kick and lets them swell back, the pumping sound of house music.

![Ducking: at each kick the synth tracks drop, then swell back before the next](images/syn-duck.svg)

## Polyphony and voices

A *voice* is what plays one note: its oscillators, its filter and its envelope. A synthesiser has a fixed number of
voices. *Polyphony* is how many notes it can play at once: a chord of three notes takes three voices.

SLOOP's three synth tracks share eight voices; the drum track has six of its own. Some engines need more work per
voice and play fewer notes at once: FM6 six, VOICE four, GRAIN and PHYS three. When all the voices are busy, a new note
takes the voice of the oldest one, which stops.

A track can play its voices in four ways (VCE on EDIT's VOICE card):

- POLY: every key a note of its own, for chords;
- MONO: one note at a time, a new key cuts the note before, as on many bass and lead synthesisers;
- LEG, *legato*: one note at a time, and a key played while another is held glides on without starting the note
  again;
- UNI, *unison*: several voices on each note, a little out of tune with each other, for a big, thick sound.

*Glide* (GLD) makes the pitch slide from one note to the next instead of jumping.

![Two keys, the second pressed while the first is held, in each way of playing: POLY plays both notes, MONO cuts the first, LEG moves on to the second without starting again, UNI plays each note with several voices, and GLD slides the pitch](images/syn-voices.svg)

## The engines

SLOOP's engine is the way a sound's raw tone is made. Each synth track plays one engine at a time, and each engine
has its own two pages of values on EDIT ([chapter 7](07-sounds.md)).

**ANALOG** is virtual analogue: the classic synthesiser of the 1970s and 80s, rebuilt in software. Two oscillators
with the waves above, a noise source, and a filter with cutoff, resonance, drive and key tracking. It suits basses,
leads, pads and brass, and its filter is the one to sweep.

**DIGITAL** is FM, frequency modulation, with four operators. An operator is an oscillator; in FM one operator
wobbles the pitch of another so fast that the wobble becomes a new tone. The algorithm (ALG) decides which operators
modulate which, the ratios (R2 to R4) their pitches, and the index (IDX) how strong the modulation is: the brighter
the sound. FM makes electric pianos, bells and hard basses.

![FM: a modulator wobbles the pitch of a carrier so fast that the carrier's wave changes shape, a new tone](images/syn-fm.svg)

**PHASE** is phase distortion, as on Casio's CZ synthesisers. It bends a plain sine wave as it plays, so it turns into
brighter waves; DCW sets how far it bends, and an envelope (ENV) can move it. It sounds like analogue with a glassy,
digital edge.

**LOFI** is an 8-bit sound chip, the sound of home computers and game consoles: pulse waves of a set duty, triangles,
noise, a crush to fewer bits, and the tricks of chip music, a pitch sweep, a vibrato and a fast chip arpeggio.

**SAMPLE** plays recordings of real instruments, such as a piano, a bass, vibes, horns, strings and a flute, coloured
like an old sampler. TUNE shifts them, BITS roughens them, and LOOP holds a note on.

**VOICE** is a singing voice made from formants, the resonances of a mouth shaping a vowel. VOWL and VOWL2 pick two
vowels and TALK moves from one to the other, for choirs and talkbox sounds; BUZZ and BRTH set how much buzz and breath
the voice has.

**TRIO** is three oscillators played together, the second and third at an interval from the first (INT2, INT3), as a
chord on one key, with a filter of four types.

**WHEEL** is a tonewheel organ, the kind of a Hammond: REG picks a registration of its drawbars, SUB, BODY and TOP
shape it, PERC adds a short, bright harmonic at the start of each note, and CLICK the click of the keys. ROTR spins a
rotary speaker, slow or fast.

**GRAIN** is granular synthesis: it plays a recording as a cloud of tiny pieces, grains, a few hundredths of a second
each. POS picks where in the recording the grains come from, SIZE how long they are and DENS how many play, so a
plain sample turns into a drifting texture.

![Granular synthesis: grains taken from the recording at POS, each SIZE long, play over each other; DENS sets how many](images/syn-grain.svg)

**FM6** is FM with six operators, as on the Yamaha DX7, and plays DX7 patches (PTCH). Its values on EDIT move a whole
patch at once: its brightness (MLVL), its feedback, its envelopes.

**PHYS** is physical modelling: it computes how a real object vibrates. MODEL picks the object, a struck bar or bell,
a plucked or bowed string, a drum head, or a string with strings that ring in sympathy; BRIT and DAMP set how bright
it is and how fast it stops, and POS where it is struck.

**NOISE** makes sounds from noise: hiss of every colour from white to brown, crackle, the buzzes of shift registers
and metallic tones, shaped by a resonant filter that can follow the keys (TRK).

The drum track plays a kit instead of an engine: 16 drums, sampled or synthesised, one on each pad.

## Notes, octaves and velocity

A *note* is one pitch: C, C#, D and on up to B, twelve in all, then C again, higher. The twelve notes from one C to
the next are an *octave*, and the number after a note's name says which octave it is in: C3, then C4 an octave
higher. On a piano the white keys are C, D, E, F, G, A and B, and the black keys the sharps (#) between them.

![Two octaves of a keyboard, C3 to B4: the white keys C to B, the black keys the sharps between them](images/syn-keyboard.svg)

*Velocity* is how hard a note is played, from 1 to 127 on SLOOP. On a keyboard that senses it, a harder press sounds
louder and often brighter. The Next's keys do not sense it, so every note you play has the same velocity, except the
ghost and hard hits on the pads, and STEPS sets it note by note.

## Keys, scales and chords

A *scale* is a set of notes that sound well together, such as the seven notes of a major or a minor scale. The *key*
of a song is the note its scale starts from, its root: a song in D minor uses the notes of the minor scale that starts
on D. CHR, chromatic, is the scale of all twelve notes.

A *chord* is several notes played together. A triad is three: the root, and the notes two and four steps up the scale
from it. A major chord sounds bright, a minor one darker. A seventh or ninth adds one more note further up, and a
power chord is the root and the fifth alone.

![The seven notes of the C major scale, and two triads: C major and A minor, each a root and the notes two and four steps up the scale from it](images/syn-chords.svg)

## Tempo, steps and patterns

The *tempo* is the speed of the music, in beats per minute (BPM): 120 BPM is two beats a second. House music is about
120 to 128.

A *step sequencer* divides time into *steps*, by default 16 to a bar, four to each beat. A step either plays a note
or is silent. The steps of a track, up to 64 on SLOOP, are its *pattern*, which plays round and round.

*Swing* pushes every second step a little late, which turns a straight rhythm into a shuffle. A *parameter lock*
gives one step its own value of a sound setting, such as the filter, so one note can sound brighter than the rest.

![A bar of 16 steps, four to a beat; under it, a note on every step, played straight and then with swing, every second note a little late](images/syn-steps.svg)

## Arpeggiators

An *arpeggio* is a chord played one note after another instead of all at once. An *arpeggiator* does it for you: hold
a chord and it plays the notes in turn, up, down or in another order, at a speed tied to the tempo, and over one or
more octaves.

![A chord plays its three notes at once; an arpeggio plays them one after another, here up, four to a beat](images/syn-arp.svg)

## Level and pan

A track's *level* is how loud it is in the mix. Its *pan* is where it sits between the left and the right speaker:
in the middle, both play it equally; turned left, only the left one does.

![Pan: turned left, only the left speaker plays the track; in the middle both play it equally; turned right, only the right one](images/syn-pan.svg)
