# What's new

What changes in each release of Nextbox, newest first. Each release's installer, manual and source are on its
[GitHub release](https://github.com/okulik/nextbox/releases), and the latest on the
[download page](https://nextbox.nisdom.com/download/).

## Unreleased

- The manual's Synthesis basics appendix has a diagram for each idea it explains: the chain of a sound, the waves,
  detune, the filters, the envelope, the LFO, the effects and sends, ducking, the voice modes, FM and granular
  synthesis, the keyboard, scales and chords, steps and swing, the arpeggiator and pan.

## v0.6.7 (2026-12-24)

- A USB sound card plays the full 16 bits through its own output, in place of the Next's jack, speaker and HDMI,
  which carry about 10 bits. Power the Next off, plug the card into the Next's USB socket and power it on: Nextbox
  loads the card's driver and plays through it, with nothing to set up on the Pi, and plays through the Next when
  no card is there.
- DEV MODE on HOME's SYSTEM tab is for developing Nextbox over a USB cable to a computer, and turns USB audio off
  while it is ON. The switch is held for 2 seconds, says what it does to USB audio, and restarts the Pi; Nextbox
  connects again by itself once the Pi is back.
- VOL on HOME's AUDIO tab sets the level of the whole mix, from 0 to 100 in steps of 5. It is kept in
  `SETTINGS.CFG` with the other settings, and a fresh install has it at 100.
- The site has a What's new page, and each release's notes start with what is new in it.

## v0.6.6 (2026-12-20)

- The install screen and the start picture draw NEXTBOX and its tagline in smooth type, and the tagline lines up
  with the coloured N, as the site's header image does.
- The manual's Installing chapter is shorter: one picture of the install screen, without the stripes and the tape
  sound.
- For developers: Nextbox runs in the CSpect emulator on a Mac, with nextboxd playing through the Mac's speakers
  (`make emu`); `make help` prints in colour; CONTRIBUTING.md lists the routine tasks and the rules.
- The site can publish a manual fix between releases.

## v0.6.5 (2026-12-18)

- A start of Nextbox shows its picture for 2 seconds. Any key skips it and does nothing else.
- The installer shows the picture as it loads, line by line in the order of a 48K tape game, with stripes in the
  border, the tape sound on the AY and its messages at the bottom.
- A Ko-fi button on the site and in the README, for anyone who wants to support Nextbox.

## v0.6.4 (2026-12-17)

- The site and the README open with the Nextbox header image: the logo, the Next and the TRACKS screen. The
  manual's PDF has it on its cover.

## v0.6.3 (2026-12-17)

The first release published, with the site nextbox.nisdom.com. The tags v0.6.0 to v0.6.2 have no published release.

- Four tracks, twelve synth engines and drums, played on the Next's keys. SLOOP makes the sound on the Pi, and the
  Next plays it from its jack, speaker and HDMI.
- Play live: PUNCH runs an effect on the whole mix, ROLL repeats notes on the beat grid, KEY sets the key, scale
  and chords, and MIX mutes, solos, fills and taps the tempo.
- Record: patterns of up to 64 steps, REC, STEPS, NOTES on a piano roll and DRUMS with the 16 drums by the 64
  steps; a free take in an empty song needs no tempo.
- Shape sounds: the page screens ENV, LFO, FX, SEL, EDIT, ARP and GLO; SLOOP's 153 factory sounds in PRESETS, and
  up to 32 of your own in USER.
- Make songs: four sections, A to D, a song order of up to 16 entries, song mode and SONG REC; OPEN, SAVE AS and
  autosave on the Next's card; the demo song House One.
- HOME: COLOR, FILTER RESO, STEP ADVANCE and DRUM PREVIEW, kept in `SETTINGS.CFG`, and ABOUT.
- One installer, `nextbox-installer.nex`: it installs the app on the Next's card and nextboxd on the Pi, which it
  starts when the app starts.
- The manual on the site, and as a PDF and HTML with each release.
