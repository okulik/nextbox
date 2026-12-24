---
title: Settings
weight: 9
---

# Settings

HOME holds Nextbox's settings: the colours of the screens, the resonance of the track filters, and two settings for
editing notes and drums. Its last tab opens ABOUT, and on a Pi set up for a USB link to a computer it also holds PI
USB, the role of the Pi's USB port. The settings belong to Nextbox, not to a song: they stay the same whatever song
you open.

## HOME

`S+BREAK` opens HOME. Its title reads HOME, and the top right names the tab shown and its number, such as
`SCREEN 1/4`. The tabs and their rows come from the Pi. Until Nextbox is connected, HOME shows its frame and its key
hints with no tabs, and the top line shows the link's text, such as `NO PI: NEXTBOXD NOT RUNNING`, in place of the
title.

![HOME (S+BREAK): the SCREEN tab, COLOR MONO (as a fresh install has it)](images/home-mono.png)

HOME has four tabs, SCREEN, AUDIO, SEQ and SYSTEM, each with one or two rows:

| Tab | Row | Values | A fresh install has |
|:-------|:--------------|:----------------------------|:--------|
| SCREEN | COLOR | MONO, GREEN, AMBER, CYAN, RED | MONO |
| AUDIO | FILTER RESO | OFF, 1 to 10 | OFF |
| AUDIO | VOL | 0 to 100, in steps of 5 | 100 |
| SEQ | STEP ADVANCE | ON, OFF | ON |
| SEQ | DRUM PREVIEW | ON, OFF | OFF |
| SYSTEM | ABOUT | opens ABOUT | |
| SYSTEM | PI USB | LINK, CARD (only on a Pi set up for a computer link) | |

The keys, as the two lines at the bottom list them:

- `;` and `"` pick the tab;
- `UP` and `DOWN` pick the row, framed in white;
- `LEFT` and `RIGHT` set its value;
- `0` (`0 OK`) steps the value on as `RIGHT` does, and on the ABOUT row opens ABOUT;
- `1` or `BREAK` closes HOME, back to TRACKS.

The piano keys play no notes on HOME, and the tempo keys pick the tab in place of the tempo.

Nextbox keeps the settings in `C:/NEXTBOX/SETTINGS.CFG` and writes the file by itself when one changes, once the music
is stopped, whatever song is open, so they come back at the next start. PI USB is not one of them: its role is the
Pi's boot config, which the row shows (below). After a card error (`NO CARD`) leaves the song
without a name (the header shows none), the write waits until the song has a name again, after a save, say. The autosave time is on SAVE's
FILE card ([chapter 8](08-songs-and-files.md)), and the metronome is CLICK on GLO ([chapter 7](07-sounds.md)).

At every start, Nextbox gives the Pi the settings on the card, also when nextboxd still runs from the run before. So a
HOME change that is not written yet when the app restarts is lost: the card's settings come back. When the card's
file cannot be read at a start, Nextbox writes no settings in that run; chapter 10,
[When something goes wrong](10-troubleshooting.md), says what to do.

## COLOR

COLOR sets the colours of the page screens, SAVE's cards, HOME and ABOUT. MONO is plain greys, as the other screens
are; GREEN, AMBER, CYAN and RED tint the greys and the titles in that colour. White stays white, and the knob colours
of the labels stay as they are. TRACKS, the layers and the other screens keep their own colours with every setting.

`RIGHT` steps from MONO to GREEN, AMBER, CYAN, RED and round to MONO again; `LEFT` steps back.

| | |
|:--------------------------------------|:--------------------------------------|
| ![HOME with COLOR GREEN (RIGHT once)](images/home-green.png) | ![HOME with COLOR AMBER (RIGHT twice)](images/home-amber.png) |
| HOME with COLOR GREEN (RIGHT once) | HOME with COLOR AMBER (RIGHT twice) |
| ![HOME with COLOR CYAN (RIGHT three times)](images/home-cyan.png) | ![HOME with COLOR RED (RIGHT four times)](images/home-red.png) |
| HOME with COLOR CYAN (RIGHT three times) | HOME with COLOR RED (RIGHT four times) |

## FILTER RESO

FILTER RESO sets the [resonance](synthesis-basics.md#filters) of the track filter: the FILT value on FX's FILTER card,
which PUNCH calls TRK FLT ([chapter 5](05-playing-live.md)). One setting serves every track, the drum track too. OFF
is the plain filter. From 1 to 10 the filter gains a peak at the point where it cuts, so a sweep of FILT sings and
whistles more the higher you set it.

It does not change the filter of the whole mix, PUNCH's FILTER, nor the FILTER card of an ANALOG sound, which has its
own RES.

FILTER RESO stops at OFF and at 10.

## VOL

VOL sets the level of the whole mix: the three synth tracks, the drums and the texture together, after the effects.
100 is full level, the level the tracks' LVL values are set against. Each step down makes the mix quieter, and the
steps get larger the lower it goes: 50 is a quarter of the level (12 dB down), and 0 is silence. The change is
smooth, without a click, so you can turn it down while the song plays.

![HOME, the AUDIO tab: FILTER RESO, and VOL framed](images/home-audio.png)

VOL is a setting of the Next, not of the song: it stays when you open another song, and a song sounds as loud on
another Next as its LVL values make it. It stops at 0 and at 100.

## STEP ADVANCE

STEP ADVANCE decides what NOTES does after you write a note with the piano keys ([chapter 6](06-recording.md)):

- ON: when you let go of the keys, the next step is under edit, so you can play a line in step by step;
- OFF: the same step stays under edit, so you can try another note or chord there.

`RIGHT` sets ON and `LEFT` sets OFF.

## DRUM PREVIEW

DRUM PREVIEW lets you hear the drums as you pick them:

- ON: the drum you pick with the SOUND dial sounds, on DRUMS and on STEPS with the drum track selected, and on DRUMS'
  GRID the hits of the step you move to with STEP sound;
- OFF: picking makes no sound; the pads still play.

`RIGHT` sets ON and `LEFT` sets OFF.

## PI USB

PI USB sets the role of the Pi's USB port — the one port the Pi Zero has, which the Next wires to its own USB
socket. A Pi as AlpineNext sets it up has no such row: its port takes a USB sound card as it is
([chapter 1](01-what-is-nextbox.md#where-the-sound-comes-out)). The row shows only on a Pi set up for a USB link to a
computer, the line `dtoverlay=dwc2` in its `/boot/usercfg.txt`, where the port is one or the other:

- LINK: the port is a USB peripheral, the Ethernet gadget that links the Next to a computer;
- CARD: the port is a USB host, so a USB sound card plugged into the socket works, and Nextbox plays through it at
  the full 16 bits, through the card's own output, instead of the Next's audio jack and HDMI. The computer link is
  down while the port is a host.

`RIGHT` sets CARD and `LEFT` sets LINK, but the row asks first: the flip reboots the Pi, so the key is held, as
`DELETE` is held to clear a track ([chapter 6](06-recording.md)). The press shows the question over the title and
sends nothing:

```
REBOOT THE PI?  KEEP HOLDING  [-------------]
```

The ring fills as the hold goes on, and at 2 seconds the step goes out. The direction is the key still held then:
`LEFT` sets LINK, `RIGHT` or `0` sets CARD. Let go earlier, or press any other key, and nothing changes. The row
shows the role the Pi's boot config holds, so it names what the next boot of the Pi will use.

The role is the Pi's boot config, not a setting in `SETTINGS.CFG`: a confirmed hold writes it and restarts the Pi to
apply it, the way the `reboot` command does. The music stops while the Pi reboots — about two minutes — and the song the Pi holds in its memory is
lost with the reboot, so save it first ([chapter 8](08-songs-and-files.md)); the file on the card is safe, and OPEN
brings it back. While the Pi is gone the bottom line shows `PI REBOOTING` with the same ring, filling as the wait
goes on (it is not precise), and then the `PI:` lines once Nextbox tries to start nextboxd again by itself. `ENTER`
on TRACKS still starts the connection by hand, as [chapter 10](10-troubleshooting.md) describes.

## ABOUT

On the SYSTEM tab, `0` on the ABOUT row opens ABOUT.

![ABOUT (HOME, the SYSTEM tab, 0 on the ABOUT row)](images/about.png)

ABOUT shows the Nextbox logo and name, who made it, where it lives (NEXTBOX.NISDOM.COM), its licence and the
version installed, such as `VERSION V0.6.1`. Under the rule it names what Nextbox is built on: SLOOP for the M-VAVE
FM-1 by isod89, and Felucca by Leo Kuroshita, Hügelton Instruments. [Credits](credits.md) says more.

`1` or `BREAK` goes back to HOME, on the SYSTEM tab. The other keys of HOME do nothing on ABOUT.
