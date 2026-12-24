---
title: Settings
weight: 9
---

# Settings

HOME holds Nextbox's settings: the colours of the screens, the resonance of the track filters, and two settings for
editing notes and drums. Its last tab opens ABOUT and holds DEV MODE, the switch for developing Nextbox over a USB
cable, which turns USB audio off. The settings belong to Nextbox, not to a song: they stay the same whatever song you
open.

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
| SYSTEM | DEV MODE | OFF, ON (ON: no USB sound card plays) | OFF |

The keys, as the two lines at the bottom list them:

- `;` and `"` pick the tab;
- `UP` and `DOWN` pick the row, framed in white;
- `LEFT` and `RIGHT` set its value;
- `0` (`0 OK`) steps the value on as `RIGHT` does, and on the ABOUT row opens ABOUT;
- `1` or `BREAK` closes HOME, back to TRACKS.

The piano keys play no notes on HOME, and the tempo keys pick the tab in place of the tempo.

Nextbox keeps the settings in `C:/NEXTBOX/SETTINGS.CFG` and writes the file by itself when one changes, once the music
is stopped, whatever song is open, so they come back at the next start. DEV MODE is not one of them: it is the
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

## DEV MODE

DEV MODE is for developing Nextbox, with a USB cable from the Next's USB socket to a computer. It sets what the
Pi's USB port does — the one port the Pi Zero has, which the Next wires to that socket:

- OFF, as a fresh install has it: the port takes a USB sound card, and Nextbox plays through the card when one is
  plugged in ([chapter 1](01-what-is-nextbox.md#where-the-sound-comes-out)). Leave it OFF to play.
- ON: the port links the Pi to a computer, and **no USB sound card plays**. The sound comes from the Next's jack,
  speaker and HDMI, even with a card plugged in. The rest of a development link, the network over the cable and SSH
  on the Pi, is set up by hand, as the developer notes in `platform/docs/pi-access.md` describe.

`RIGHT` or `0` sets ON and `LEFT` sets OFF, but the row asks first: the switch restarts the Pi, so the key is held,
as `DELETE` is held to clear a track ([chapter 6](06-recording.md)). The press sends nothing, and shows over the
title what the switch does to USB audio:

```
DEV MODE ON: USB AUDIO OFF. REBOOT THE PI?  [-------------]
DEV MODE OFF: USB AUDIO ON. REBOOT THE PI?  [-------------]
```

The ring fills as the hold goes on, and at 2 seconds the switch goes out. Let go earlier, or press any other key,
and nothing changes. A key toward the value the row shows already does nothing.

DEV MODE is the Pi's boot config, not a setting in `SETTINGS.CFG`: the line `dtoverlay=dwc2` in the Pi's
`/boot/usercfg.txt`, which OFF comments out and ON puts back, or adds. The row shows what the next start of the Pi
will use. A confirmed hold writes it and restarts the Pi to apply it, the way the `reboot` command does. The music
stops while the Pi restarts — about two minutes — and the song the Pi holds in its memory is lost with the restart,
so save it first ([chapter 8](08-songs-and-files.md)); the file on the card is safe, and OPEN brings it back. While
the Pi is gone the bottom line shows `PI REBOOTING` with the same ring, filling as the wait goes on (it is not
precise), and then the `PI:` lines once Nextbox tries to start nextboxd again by itself. `ENTER` on TRACKS still
starts the connection by hand, as [chapter 10](10-troubleshooting.md) describes.

## ABOUT

On the SYSTEM tab, `0` on the ABOUT row opens ABOUT.

![ABOUT (HOME, the SYSTEM tab, 0 on the ABOUT row)](images/about.png)

ABOUT shows the Nextbox logo and name, who made it, where it lives (NEXTBOX.NISDOM.COM), its licence and the
version installed, such as `VERSION V0.6.1`. Under the rule it names what Nextbox is built on: SLOOP for the M-VAVE
FM-1 by isod89, and Felucca by Leo Kuroshita, Hügelton Instruments. [Credits](credits.md) says more.

`1` or `BREAK` goes back to HOME, on the SYSTEM tab. The other keys of HOME do nothing on ABOUT.
