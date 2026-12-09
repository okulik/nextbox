# nextbox

A synth platform for the ZX Spectrum Next. A Raspberry Pi Zero inside the Next does all the synthesis; the Next
supplies the keyboard and the screens, and the two talk over SPI. Its first module is SLOOP, a port of the SLOOP synth
firmware (from the M-VAVE FM-1).

## You need the Pi accelerator

**nextbox does not work on a Next without the Raspberry Pi Zero accelerator.** The Pi was an optional extra when the
Next was ordered, so not every Next has one. The Z80 cannot synthesise sound, so on a Next without the Pi the app
starts but shows `NO PI: NEXTBOXD NOT RUNNING` and makes no sound.

What it is built and tested on:

| Part | Tested with |
|---|---|
| The Next | KS3 (board issue 5), System/Next 26.11a: NextZXOS 2.10a, core 3.03.03. The core must have the Pi SPI link ("Pi debug control"); Next boards without it are not supported. |
| The Pi | Raspberry Pi Zero Rev 1.3 (the plain Zero; a Zero W has the same processor), running AlpineNext 0.5.9 |
| Pi clock | 1 GHz (`arm_freq=1000` in `/boot/usercfg.txt`): SLOOP's heaviest mix needs it |

**There is no release yet.** Today the app is run through the development loop: a Mac joined to the Pi over USB
builds both halves and loads them (see [platform/docs/devloop.md](platform/docs/devloop.md)). A single
`nextbox-sloop.nex` that launches on a stock AlpineNext is the last milestone.

## Sound

**None of the sound comes from the Next's own sound chips.** The AY/Turbosound chips, the beeper and the 8-bit
sample DACs are not used: they are far below what SLOOP needs, and the Z80 runs only the screens and the keys. All the
sound is SLOOP 2.8.5's own engines, rendered on the Pi.

**The engines.** Each of the three synth tracks plays one of SLOOP's twelve engines:

| Engine | What it is |
|---|---|
| ANALOG | virtual-analog subtractive: oscillators, filter, drive |
| DIGITAL | operator (FM-style) synthesis |
| FM6 | six-operator FM with algorithms |
| PHASE | phase-distortion synthesis |
| LOFI | chip-style, bit-crushed sounds |
| SAMPLE | a built-in sample set |
| VOICE | formant (vowel) synthesis |
| TRIO | a three-oscillator voice |
| WHEEL | drawbar organ |
| GRAIN | granular synthesis |
| PHYS | physical modelling: a body and an exciter (plucked, struck, bowed) |
| NOISE | noise-based sounds |

The drum track has sampled kits (a General MIDI kit, ACOUSTIC, and four treatments of it: DEEP, TIGHT, BRIGHT,
DUST) and synthesised kits (SLOOP's own, among them 808-style kits, and SYN1–SYN4), up to six drum voices at once.
On top of the tracks come SLOOP's effects: reverb, delay, filter, slicer and inserts. Your own samples (the FM-1's
user sample slots) are not in this version.

**From the Pi to your ears** (read from the Next's FPGA core,
[ZX_Spectrum_Next_FPGA](https://gitlab.com/SpectrumNext/ZX_Spectrum_Next_FPGA), `cores/zxnext/src`):

1. The Pi renders 16-bit stereo at 44.1 kHz and sends it to the Next over **I2S**, digitally; the Pi Zero has no
   analogue audio output of its own. The app turns the Pi's I2S input on with Next register 0xA2.
2. The FPGA keeps the **top 10 bits** of each Pi sample (`audio/i2s.vhd`) and adds it to the Next's other sources
   in its mixer (`audio/audio_mixer.vhd`), running at 28 MHz.
3. **The 3.5 mm jack and the internal speaker:** a first-order delta-sigma DAC inside the FPGA (`audio/dac.vhd`,
   after Xilinx XAPP154), clocked at 28 MHz, turns the 12-bit mix into a 1-bit stream on one pin per channel; an RC
   low-pass filter on the board makes it analogue. There is no separate DAC chip in this path.
4. **HDMI:** the mix goes to the TV as digital PCM at 48 kHz, and the TV does the conversion.

So the sound reaches the jack and HDMI at about 10 bits of resolution (roughly 60 dB of dynamic range), not the
16 bits SLOOP renders: that is a limit of the Next's Pi audio input.

## What SLOOP on the Next does today

Milestones 2 and 3 are done and accepted on the hardware. Key by key: [firmware/sloop/docs/README.md](firmware/sloop/docs/README.md).

**Playing**
- Four tracks through SLOOP 2.8.5's own engines, voices, FX and sequencer: three synth tracks and a drum track.
- Play live on the Next's keyboard as a piano over two octaves, with octave up and down; on the drum track the keys are 16 drum pads, doubled for fast rolls.
- Pick tracks and sounds; SLOOP's factory presets and drum kits, with the PRESETS card.
- Play / stop, tempo, and the metronome click.
- Key to sound in 10 ms on average, 12.7 ms at worst (measured end to end).

**Screens**
- TRACKS, the home screen, laid out like SLOOP's, with dials you change from the arrow keys.
- The GLOBAL card (including the click) and the PRESETS card.
- A Kempston mouse can click, drag and scroll dials and values (built, not yet checked on hardware).

**Recording and editing**
- REC: record what you play into the pattern, always as an overdub, with REC READY, count-in and free take.
- STEPS (SEQ layer): all 64 steps as four 4 × 4 blocks; set and clear steps, and edit a step's note, velocity, ratchet, nudge, parameter lock and fill.
- NOTES: SEQ's piano roll, with copy and delete, and its PATTERN page.
- DRUMS: the drum grid, kit and sound on one screen.
- ERASE: hold a note or pad to erase it while playing or stopped; MUTE mode for drum sounds.
- Undo and redo (one level, as SLOOP has), and clearing a track by holding DELETE.

## Coming next

- **Milestone 4, song and files (in progress):** sections A–D, the quick chain, song mode and SONG REC; the SONG screen; save, save as, open and new song as `.nxb` files in `C:/NEXTBOX/SLOOP/` on the Next's card, with autosave; and the app coming back to its song after a power cycle. Songs are stored as unchanged SLOOP project data, so SLOOP 2.8.5 can read them.
- **Milestone 5, sound and performance:** the ENV, LFO, FX, SEL, EDIT and ARP pages for every engine; the punch FX, roll, key and mix layers; the HOME menu.
- **Milestone 6, packaging:** one `nextbox-sloop.nex` that runs on a stock AlpineNext, with no Mac needed.
- Later: the visualiser, more firmware modules (SIDOU, ChoralRoot, Hortator), and a MIDI controller as a second source of notes.

Not planned: recording or exporting audio (only notes are stored), and running without the Pi.

## The repository

It holds the **nextbox platform** (`platform/`, MIT): the Pi daemon `nextboxd`, the Next-side apps, the wire protocol and the dev tools, reusable for any synth engine. On top of it sits the **SLOOP module** (`firmware/sloop/`, GPL-3.0-only): the SLOOP engine and its screens. See [LICENSING.md](LICENSING.md) for which folder carries which licence and why; `platform/` is MIT, the SLOOP `.nex` and `nextboxd` with the SLOOP engine are GPL-3.0-only.

It builds on [SLOOP](https://github.com/isod89/sloop-fm1) by isod89 and on Felucca by Leo Kuroshita (Hügelton Instruments).

- Licences: [LICENSING.md](LICENSING.md); the platform: [platform/README.md](platform/README.md)
- SLOOP on the Next (build, run, keys): [firmware/sloop/docs/README.md](firmware/sloop/docs/README.md)
- Platform split design: [docs/superpowers/specs/2026-12-02-platform-split-design.md](docs/superpowers/specs/2026-12-02-platform-split-design.md)
- Design: [docs/superpowers/specs/2026-11-30-next-sloop-design.md](docs/superpowers/specs/2026-11-30-next-sloop-design.md)
- Development loop (build, run, debug, recovery): [platform/docs/devloop.md](platform/docs/devloop.md)
- Pi access: [platform/docs/pi-access.md](platform/docs/pi-access.md)
- Milestone 0/1 report (spike results, decisions, open issues): [docs/spikes/README.md](docs/spikes/README.md)
