# nextbox

<img src="docs/logo/nextbox.svg" alt="The Nextbox logo: a falling sawtooth as four diagonal bands in blue, green, yellow and orange, making an N" width="128" height="128">

A synth platform for the ZX Spectrum Next. A Raspberry Pi Zero inside the Next does all the synthesis; the Next
supplies the keyboard and the screens, and the two talk over SPI. Its first module is SLOOP, a port of the SLOOP synth
firmware (from the M-VAVE FM-1).

## You need the Pi accelerator

**nextbox does not work on a Next without the Raspberry Pi Zero accelerator.** The Pi was an optional extra when the
Next was ordered, so not every Next has one. The Z80 cannot synthesise sound, so on a Next without the Pi the app
waits for the Pi for two minutes, says `THE PI DOES NOT ANSWER`, and makes no sound.

What it is built and tested on:

| Part | Tested with |
|---|---|
| The Next | KS3 (board issue 5), System/Next 26.11a: NextZXOS 2.10a, core 3.03.03. The core must have the Pi SPI link ("Pi debug control"); Next boards without it are not supported. |
| The Pi | Raspberry Pi Zero Rev 1.3 (the plain Zero; a Zero W has the same processor), running AlpineNext 0.5.9 |
| Pi clock | 1 GHz (`arm_freq=1000` in `/boot/usercfg.txt`): SLOOP's heaviest mix needs it |

## Install

**What you need:**
- a Next with the Pi accelerator (above);
- AlpineNext 0.5.9 or newer on the Pi's card (AlpineNext is the Pi's system; [SUPPORTED.md](SUPPORTED.md) says how
  to see which version you have);
- [SUPPORTED.md](SUPPORTED.md) lists the exact setup it was tested on.

**1. Download** `nextbox-installer.nex` and `nextbox-installer.nex.sha256` from the
[releases page](https://github.com/okulik/nextbox/releases). Check that the download is whole. In a terminal, in the
folder you downloaded to:
- on a Mac: `shasum -a 256 -c nextbox-installer.nex.sha256`
- on Linux: `sha256sum -c nextbox-installer.nex.sha256`

Both should print `nextbox-installer.nex: OK`. On Windows, run `Get-FileHash nextbox-installer.nex` in PowerShell
and compare the hash with the one in `nextbox-installer.nex.sha256`.

**2. Copy** `nextbox-installer.nex` to the Next's SD card, into any folder (for example `C:/DOWNLOAD/`).

**3. Start it once from the Browser.** The file is an installer. It puts the app on the Next's card and nextboxd, the
program that makes the sound, on the Pi's own card. Its screen has the Nextbox logo at the top, with NEXTBOX in large
letters and `VERSION` and the version beside it; under them it shows each step:
- `WAITING FOR THE PI 12 S`, only while the Pi is still starting up (it waits up to two minutes);
- `CHECKING THE PI`;
- `SENDING NEXTBOXD 45 %`, `SAVING ON THE PI CARD`, `STARTING NEXTBOXD` and `WAITING FOR NEXTBOXD`;
- `COPYING TO C:/NEXTBOX/NEXTBOX.NEX 40 %`;
- `INSTALLED` and `FROM NOW ON START C:/NEXTBOX/NEXTBOX.NEX`. Press ENTER, and you can play.

The install takes about 18 seconds with the Pi already running, and about 23 seconds right after you switch the
Next on (it waits for the Pi to start up first). Do not switch off while it
runs; if you do, start the download again. If a step fails, the screen says why (see "If something goes wrong"
below): ENTER tries again, BREAK goes on without the Pi (and without sound).

**4. From then on, start `C:/NEXTBOX/NEXTBOX.NEX`.** The screen comes up at once. Until the app is connected to the
Pi, the status bar says what it is doing:
- `PI: WAITING FOR ALPINENEXT 12 S` while the Pi starts up;
- `PI: CHECKING THE PI`, `PI: STARTING NEXTBOXD`, `PI: WAITING FOR NEXTBOXD`.

With the Pi already running it connects in about a second. Right after you switch the Next on it connects once
AlpineNext has started, about 15 seconds. The keys work while it waits, and the sound comes once it is connected. If connecting fails,
the status bar says why, followed by `ENTER RETRY`: press ENTER to try again.

You can delete the download after the install, or keep it.

### Upgrading

Download the newer release and start it once, as in steps 1 to 3. It installs the new version on both cards.

If the download is older than the installed version, it asks first, before it changes anything:

```
C:/NEXTBOX/NEXTBOX.NEX HAS V0.6.1
THIS FILE IS V0.6.0
IT IS OLDER
ENTER INSTALL V0.6.0   BREAK KEEP V0.6.1
```

It asks the same way, with `THEIR ORDER IS UNKNOWN`, when it cannot tell which version is newer (a test build, for
example). ENTER installs the download. BREAK changes nothing: the screen says `NOTHING CHANGED. START
C:/NEXTBOX/NEXTBOX.NEX`, and the next key restarts the Next.

### If something goes wrong

The install screen shows the first text; a start shows the second in the status bar.

| Message | What to do |
|---|---|
| `THE PI DOES NOT ANSWER` (`PI: NO ANSWER`) | Check that the Pi is fitted and that AlpineNext is on its card. If the Pi was only just switched on, press ENTER to try again. |
| `THE PI SPI LINK IS OFF` (`PI: SPI LINK OFF`) | The Next's core has no SPI link to the Pi. See [SUPPORTED.md](SUPPORTED.md) for the core it was tested with. |
| `ALPINENEXT IS TOO OLD` (`PI: ALPINENEXT TOO OLD`) | Update AlpineNext to 0.5.9 or newer. |
| `THE PI HAS NO PYTHON WITH SPIDEV AND LZMA` (`PI: NO PYTHON`) | AlpineNext's Python is incomplete. Update or reinstall AlpineNext. |
| `NEXTBOXD ARRIVED DAMAGED` (`PI: NEXTBOXD DAMAGED`) | Press ENTER to try again. If it happens again, download the file again, check its SHA-256 and copy it again. If it happens every time `C:/NEXTBOX/NEXTBOX.NEX` sends nextboxd after an install, that copy is damaged (the install checks the rest of it, not nextboxd): delete `C:/NEXTBOX/NEXTBOX.NEX` and start the download again, which installs it afresh. |
| `CANNOT READ OR WRITE THE .NEX FILE` (`PI: FILE ERROR`) | Copy the download to the card again, and check that the card has room (the app takes about 600 KB). |
| `THE PI CANNOT WRITE ITS CARD` (`PI: CANNOT WRITE ITS CARD`) | The Pi's card is full or read-only. |
| `NEXTBOXD DID NOT START` (`PI: NEXTBOXD DID NOT START`), `NEXTBOXD DOES NOT ANSWER` (`PI: NEXTBOXD DOES NOT ANSWER`) | Press ENTER to try again. The install screen says `ITS LOG: /TMP/NEXTBOXD.LOG ON THE PI`: nextboxd's log is `/tmp/nextboxd.log` on the Pi, until the Pi is switched off. |
| `THE PI STOPPED ANSWERING` (`PI: STOPPED ANSWERING`), `THE TRANSFER STOPPED` (`PI: TRANSFER STOPPED`), `THE PI CANNOT READ THE NEXT OVER SPI` (`PI: CANNOT READ THE NEXT`), `THE PI LOADER FAILED (E1)` (`PI: LOADER FAILED E1`, or another number) | Press ENTER to try again. If it keeps failing, switch the Next off and on, and start again. |
| `THE PI LOADER DOES NOT KNOW THIS FILE` (`PI: UNKNOWN FILE`) | The file is not a Nextbox release this loader knows. Download it again; if it still happens, use a matching release. |
| `NOT ENOUGH MEMORY` (`PI: NO MEMORY`) | Switch the Next off and on, and start the app before anything else. |
| `ALPINENEXT COULD NOT SAVE TO ITS CARD` (`PI: NOT SAVED ON THE PI CARD`) | Only in AlpineNext's read-only mode. The app works until the Pi is switched off; the next start sends nextboxd again. |

### What is written where

- **On the Next's card:** `C:/NEXTBOX/NEXTBOX.NEX`, the app. It carries nextboxd too, so if the Pi's copy goes
  missing, the next start puts it back (the status bar shows `PI: SENDING NEXTBOXD 45 %`). Your settings are in
  `C:/NEXTBOX/SETTINGS.CFG` and your songs in `C:/NEXTBOX/SONGS/`. The app reads nothing else on the card: a folder
  `C:/NEXTBOX/SLOOP/` from an older version is not read, and you can delete it.
- **On the Pi's card:** in the folder `/opt/nextbox/release/`, nextboxd (`nextboxd-<version>`) and a file `current`
  that names it. The Pi holds one release: an install removes any other `nextboxd-*` there. If AlpineNext runs in
  its read-only overlay mode, the install saves these files to the card with AlpineNext's own
  `nextpi-admin_persist`, which also saves any other change on the Pi that was not saved yet.
- **nextboxd never starts when the Pi starts up**; only the app starts it. Once started, it stays running (idle when
  the app is not running) until the Pi is switched off, so the next start of the app connects at once.

If you use AlpineNext's `tzxkeys`, stop it while you play: it shares the Pi's link to the Next.

### The source

Each release has `nextbox-<version>-source.tar.gz`: the whole source of that release, with SLOOP's source included
(GitHub's own "Source code" archives leave it out). The same source is in this repository under the tag
`v<version>`. Licences: [LICENSING.md](LICENSING.md). To build it yourself, see
[platform/docs/devloop.md](platform/docs/devloop.md).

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

### From the Pi to your ears

**Why the Next has this path at all.** The Pi Zero has no analogue audio output of its own. The Next wires the Pi's
digital audio interface (I2S, which the Pi calls PCM) to the FPGA, and the FPGA core gives it two routes
(Next register 0xA2, "PI I2S Audio Control", in the core's `nextreg.txt`):
- **Into the mixer**, next to the Next's own sound chips. That makes the Pi a sound card for the Next. The Pi's stock
  OS uses this route: AlpineNext ships players for MOD, MP3, SID, SNDH, VGM and MIDI files (`nextpi-play_mod`,
  `_mp3`, `_sid` and so on in `/opt/nextpi/bin`).
- **Into the tape input.** Bit 0 of register 0xA2 sends the Pi's audio to the EAR bit of port 0xFE, the bit the
  ROM's tape loader reads. The Pi can then play a tape file as a real cassette signal, and the Next loads it as it
  would from a tape recorder ([The MagPi on the Next and the
  Pi](https://magazine.raspberrypi.com/articles/zx-spectrum-next-raspberry-pi-project-showcase)). Because the
  program's own loader runs, tapes with turbo or custom loaders, which the Next's quick tape-file loading cannot
  handle, still load.

**SLOOP uses the first route.** It is a software synthesiser on the Pi, with the Next as its keyboard, screen and
sound card. The steps below are read from the Next's FPGA core,
[ZX_Spectrum_Next_FPGA](https://gitlab.com/SpectrumNext/ZX_Spectrum_Next_FPGA), `cores/zxnext/src`:

1. **On the Pi.**
   - nextboxd, the platform daemon, runs SLOOP's engines on a real-time audio thread. Every 1.45 ms it renders a
     period of 64 frames (two of SLOOP's 32-frame blocks) as 16-bit stereo at 44.1 kHz.
   - It writes each period to ALSA's `hw:0`, which is the Pi's I2S interface. The device is opened for nextboxd
     alone, so the stock players and SLOOP cannot play at the same time.
   - The buffer is 4 periods (5.8 ms) long. This is the main part of the time from a key to its sound.
2. **The I2S wires.** The Pi sends the samples digitally, and it drives the I2S clocks: the core's register 0xA2
   fixes the FPGA as the clocked side, and the core's own clock setting (register 0xA3) is commented out. So the
   Pi's 44.1 kHz sets the sample rate.
3. **Turning the route on.** The Next app writes **0xD2** to register 0xA2:
   - bits 7–6 = 11: stereo;
   - bit 4 = 1: data from the Pi;
   - bit 1 = 1: required by the core;
   - bits 3–2 = 00: neither side muted;
   - bit 0 = 0: not into the tape input, so SLOOP's sound never reaches the EAR bit.
4. **The FPGA mixer.**
   - The core keeps the **top 10 bits** of each Pi sample (`audio/i2s.vhd`).
   - Its mixer (`audio/audio_mixer.vhd`, at 28 MHz) adds the Pi to the Next's other sources: the AY/Turbosound
     chips, the 8-bit DACs, the beeper and the EAR/MIC sound. SLOOP leaves those silent.
   - The mix is an unsigned 13-bit value, 0–8191. The Pi's share of it is 0–1023.
5. **The 3.5 mm jack and the internal speaker.**
   - A first-order delta-sigma DAC inside the FPGA (`audio/dac.vhd`, after Xilinx XAPP154), clocked at 28 MHz,
     turns the low 12 bits of the mix into a 1-bit stream on one pin per channel.
   - An RC low-pass filter on the board makes it analogue. There is no separate DAC chip in this path.
6. **HDMI.** The HDMI encoder (`video/hdmi/hdmidataencoder.v`, wired up in `zxnext_top_issue5.vhd`) sends the same
   mix to the TV as 16-bit digital PCM at 48 kHz, and the TV does the conversion. The 10-bit limit applies here too,
   and 48 kHz is only the rate of the HDMI stream, not a better copy of SLOOP's sound:
   - **No real rate conversion.** At each 48 kHz tick the encoder takes whatever value the mixer holds at that
     moment; its averaging code is commented out. The Pi's samples change 44,100 times a second, so about one HDMI
     sample in twelve repeats the one before. This sample-and-hold step adds a little distortion at high
     frequencies.
   - **Quiet, with an offset.** The 13-bit mix goes into the 16-bit word as `'0' & mix & "00"`, so it is always
     positive: a constant DC offset, which carries no sound. The Pi's 0–1023 then peaks about 24 dB below HDMI's
     full scale.

So the sound reaches the jack and HDMI at about 10 bits of resolution (roughly 60 dB of dynamic range), not the
16 bits SLOOP renders. That is a limit of the Next's Pi audio input, not of SLOOP.

## What SLOOP on the Next does

All of it runs on a KS3 with a Pi Zero, installed from one file (see Install); only the mouse is not checked on the hardware. Key by key: [firmware/sloop/docs/README.md](firmware/sloop/docs/README.md).

**Playing**
- Four tracks through SLOOP 2.8.5's own engines, voices, FX and sequencer: three synth tracks and a drum track.
- Play live on the Next's keyboard as a piano over two octaves, with octave up and down; on the drum track the keys are 16 drum pads, doubled for fast rolls.
- The keyboard plays like the FM-1's keybed: the song key, SCALE, KEYS (SNAP or WHITE), CHORD and TRANSP change what the keys play, and a key can sound a whole chord.
- Pick tracks and sounds; SLOOP's factory presets and drum kits, with the PRESETS card.
- Play / stop, tempo, and the metronome click.
- Key to sound in about 10.5 ms on average, 12.8 ms at worst, measured end to end (7.5 / 9.7 ms from the key tick to the DAC), with the performance layers on.

**Performance**
- PUNCH (S+F): SLOOP's 27 punch effects on the keys, one at a time, with REV and ECHO throws on the TRUE VIDEO and INV VIDEO keys, FADE on `;` and `"`, and the filter, dust, duck and track filter dials.
- ROLL (S+A): hold pads or piano keys to repeat them at a chosen rate while the music plays or records.
- KEY (S+K): press a piano key to set the song key; pick the scale, chord mode, the KEYS snap and the transpose, with the chord each key plays shown on it.
- MIX (S+G): mute and solo the four tracks, play a FILL or arm the next BAR as a fill, tap the tempo, set the track levels.
- On the drum track, hold TRUE VIDEO for a ghost hit and INV VIDEO for a hard one, while playing or recording.
- The Pi keeps the render CPU under 52 % with a roll and under 42 % with a punch and both throws (the demo playing).

**Sound**
- The ENV, LFO, FX, SEL, EDIT and ARP pages for every engine, and GLO (GLOBAL with the click, MASTER, DRUMS, TEXTURE), as screens of cards: ENV and LFO share one screen (C+N, C+L), SEL and ARP another (C+K, C+A), FX (C+F), EDIT (C+E) and GLO (C+G) have one each. A page and its second page (VOICE and VOICE 2, LFO and LFO 2 ...) are one card, and every value has one size and a fixed place.
- The envelope, LFO waves, slicer pattern and the scale (a small piano keyboard) are drawn, and the values are SLOOP's, with SLOOP's units.
- A value changes without flicker, and the note keys still play, so you hear a sound as you shape it. A page screen draws in full in under 100 ms (93 ms at worst on the KS3), a value step in 4-5 ms.
- The drum track shows only what applies to it: FX has six cards, and ENV, LFO, SEL and ARP say `DRUM TRACK`.
- HOME (S+BREAK): COLOR (five palettes, recolouring the page screens), FILTER RESO, STEP ADVANCE, DRUM PREVIEW and ABOUT, with the Nextbox logo and the credits. The settings come back after a power cycle (checked on the KS3).
- With a page open the render CPU is about 41 % on average (49 % at most); key to sound is unchanged, about 11-12 ms end to end.

**Screens**
- TRACKS, the home screen, laid out like SLOOP's, with dials you change from the arrow keys.
- The PRESETS card.
- A Kempston mouse can click, drag and scroll dials and values (built, not yet checked on hardware).

**Recording and editing**
- REC: record what you play into the pattern, always as an overdub, with REC READY, count-in and free take.
- STEPS (SEQ layer): all 64 steps as four 4 × 4 blocks; set and clear steps, and edit a step's note, velocity, ratchet, nudge, parameter lock and fill.
- NOTES: SEQ's piano roll, with copy and delete, and its PATTERN page.
- DRUMS: the drum grid, kit and sound on one screen.
- ERASE: hold a note or pad to erase it while playing or stopped; MUTE mode for drum sounds.
- Undo and redo (one level, as SLOOP has), and clearing a track by holding DELETE.

## Coming next

- **MIDI:** an external MIDI keyboard on the Pi's USB port as a second source of notes, GLO's MIDI pages and MIDI LEARN. It gets its own design round first.
- Later: the visualiser and more firmware modules (SIDOU, ChoralRoot, Hortator).

Not planned: recording or exporting audio (only notes are stored), and running without the Pi.

## The repository

It holds the **nextbox platform** (`platform/`, MIT): the Pi daemon `nextboxd`, the Next-side apps, the wire protocol and the dev tools, reusable for any synth engine. On top of it sits the **SLOOP module** (`firmware/sloop/`, GPL-3.0-only): the SLOOP engine and its screens. See [LICENSING.md](LICENSING.md) for which folder carries which licence and why; `platform/` is MIT, the release `nextbox-installer.nex` and `nextboxd` with the SLOOP engine are GPL-3.0-only.

It builds on [SLOOP](https://github.com/isod89/sloop-fm1) by isod89 and on Felucca by Leo Kuroshita (Hügelton Instruments).

- Licences: [LICENSING.md](LICENSING.md); the platform: [platform/README.md](platform/README.md)
- SLOOP on the Next (build, run, keys): [firmware/sloop/docs/README.md](firmware/sloop/docs/README.md)
- Development loop (build, run, debug, recovery, making a release): [platform/docs/devloop.md](platform/docs/devloop.md)
- Pi access: [platform/docs/pi-access.md](platform/docs/pi-access.md)

### Records

These are the project's history, kept as they were written; the guides above say how things are.

- The design specs and the plans, as the project's history: the design
  ([docs/superpowers/specs/2026-11-30-next-sloop-design.md](docs/superpowers/specs/2026-11-30-next-sloop-design.md)),
  the platform split
  ([docs/superpowers/specs/2026-12-02-platform-split-design.md](docs/superpowers/specs/2026-12-02-platform-split-design.md))
  and the plans in [docs/superpowers/plans/](docs/superpowers/plans/).
- [docs/spikes/](docs/spikes/README.md): the experiments, as run (results, decisions, open issues).
