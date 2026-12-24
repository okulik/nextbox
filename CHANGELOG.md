# What's new

What changes in each release of Nextbox, newest first. Each release's installer, manual and source are on its
[GitHub release](https://github.com/okulik/nextbox/releases), and the latest on the
[download page](https://nextbox.nisdom.com/download/).

## Unreleased

- VOL on HOME's AUDIO tab sets the level of the whole mix, from 0 to 100 in steps of 5. It is kept in
  `SETTINGS.CFG` with the other settings, and a fresh install has it at 100.
- nextboxd can play through a USB sound card on the Pi: the full 16 bits through the card's own output, in place of
  the Next's jack, speaker and HDMI, which carry about 10 bits. It uses the card when the Pi has one ready, and the
  Next otherwise.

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
