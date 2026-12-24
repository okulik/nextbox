---
title: What Nextbox is
weight: 1
---

# What Nextbox is

Nextbox turns a ZX Spectrum Next into a groovebox: a synthesiser, a drum machine and a step sequencer in one box,
made for building a song out of short loops and playing over it live. You play it on the Next's keyboard and watch it
on the Next's screen. A Raspberry Pi Zero inside the Next makes all of the sound.

## SLOOP and the FM-1

The M-VAVE FM-1 is a small hardware synthesiser with 27 keys, four knobs, three encoders and 14 buttons. SLOOP is an
open firmware for it, written by isod89 and based on Felucca by Leo Kuroshita (Hügelton Instruments). It turns the
FM-1 into a four-track groovebox.

Nextbox runs SLOOP 2.8.5's own sound engines, effects and sequencer on the Pi. The Next gives them a new face:
SLOOP's screens, laid out on the Next's 80-column screen, with keys in place of the FM-1's buttons and knobs.

You need not know the FM-1 or SLOOP to use Nextbox: this manual explains every screen and key from the start. If you
do know SLOOP, you find everything where you expect it, under the same names: the tracks, the layers, the pages and
the sounds.

## What it does

- **Four tracks.** Three synth tracks and a drum track. Each synth track plays one of SLOOP's twelve sound
  [engines](synthesis-basics.md#the-engines), from virtual analogue and FM to organ, formant voice and physical
  modelling. The drum track plays a drum kit, sampled or synthesised.
- **Playing live.** The keyboard is a piano of two octaves, or 16 drum pads on the drum track. Four performance
  layers add effects you punch in, rolls, a song key and scale, and a mixer.
- **Recording.** Each track has a pattern of up to 64 steps. You record what you play into it, or set the steps by
  hand, and edit each note.
- **Shaping sounds.** Every value of SLOOP's sound pages is on the Next's screen: the
  [envelope](synthesis-basics.md#envelopes), the [LFO](synthesis-basics.md#lfos), the
  [effects](synthesis-basics.md#effects), the engine's own controls and more.
- **Songs.** Four sections, A to D, and a song order that plays them. Songs are files on the Next's SD card, and a
  demo song, House One, comes with the install.

A key sounds about 11 ms after you press it. Nextbox records notes, not audio: a song holds the patterns and the
sounds, and the Pi plays them afresh each time. Nextbox has no MIDI.

## What you need

**A Next with the Pi Zero accelerator.** The Pi was an optional extra when the Next was ordered, so not every Next has
one. The Next's own processor, a Z80, cannot make SLOOP's sound: on a Next without the Pi, Nextbox waits two minutes
for it, says `THE PI DOES NOT ANSWER` (`PI: NO ANSWER` once installed), and makes no sound.

**A Next core with the Pi SPI link.** The Next and the Pi talk over SPI, which the Next's core has to provide. If it
does not, Nextbox says `THE PI SPI LINK IS OFF` (`PI: SPI LINK OFF` once installed). Nextbox is tested on a KS3
(board issue 5) with System/Next 26.11a: NextZXOS 2.10a and core 3.03.03.
[SUPPORTED.md](https://nextbox.nisdom.com/supported/) lists the exact setup.

**AlpineNext 0.5.9 or newer** on the Pi's own SD card. AlpineNext is the Pi's system. On the Next, the dot command
`.term` opens the Pi's console. To see which AlpineNext you have, run this there:

```
/opt/nextpi/bin/nextpi-admin_version
```

It prints the version, for example `0.5.9`. If it prints a version older than 0.5.9, update AlpineNext. The installer
checks for itself too, and says `ALPINENEXT IS TOO OLD` (`PI: ALPINENEXT TOO OLD` once installed).

**The Pi at 1 GHz.** The Pi Zero is made to run at 1 GHz, but AlpineNext starts it at 700 MHz. SLOOP's heaviest sounds
and songs need the full speed: at 700 MHz they can run out of time and break up. To set it, run these three commands
on the Pi's console:

```
mount -o remount,rw /boot
printf '\n[pi0]\narm_freq=1000\n[all]\n' >> /boot/usercfg.txt
reboot
```

The first makes the Pi's boot folder writable, the second adds `arm_freq=1000` for the Pi Zero to
`/boot/usercfg.txt`, on a line of its own, and the third restarts the Pi. The restart takes about two minutes, and
`.term` loses the Pi meanwhile. The setting stays on the Pi's card.

## Where the sound comes out

The Pi sends its sound to the Next, and the Next plays it wherever it plays its own: the 3.5 mm jack, the speaker,
and the TV over HDMI. The Next's own sound chips stay silent.

**A USB sound card plays instead, at full quality.** The Next keeps only the top 10 bits of each of the Pi's
samples, so its jack and HDMI carry about 10 bits of the 16 the Pi makes. A USB sound card on the Pi bypasses the
Next: Nextbox finds the card by itself and plays the full 16 bits through the card's own output, falling back to
the Next when no card is attached. To use one, power the Next off, plug the card into the Next's USB socket, which
leads to the Pi's one USB port, and power the Next on: Nextbox loads the card's driver when it starts, with nothing
to set up on the Pi. Plug the card in and out only while the Next is off; a card plugged in while Nextbox runs is
found at its next start. With DEV MODE ON ([chapter 9](09-settings.md#dev-mode)), the switch for developing
Nextbox over a USB cable, no card plays: the port links the Pi to a computer instead.
