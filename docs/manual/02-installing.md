---
title: Installing
weight: 2
---

# Installing

Nextbox comes as one file, `nextbox-installer.nex`. You start it once on the Next, and it installs everything: the app
on the Next's SD card, and nextboxd, the program that makes the sound, on the Pi's own card.

## Downloading

Download `nextbox-installer.nex` and `nextbox-installer.nex.sha256` from the
[Nextbox site](https://nextbox.nisdom.com/download/). The second file holds the checksum of the first.

Check that the download is whole. In a terminal, in the folder you downloaded to:

- on a Mac: `shasum -a 256 -c nextbox-installer.nex.sha256`
- on Linux: `sha256sum -c nextbox-installer.nex.sha256`

Both print `nextbox-installer.nex: OK`. On Windows, run `Get-FileHash nextbox-installer.nex` in PowerShell and
compare the hash it prints with the one in `nextbox-installer.nex.sha256`.

## Installing

Copy `nextbox-installer.nex` to the Next's SD card, into any folder, for example `C:/DOWNLOAD/`.

Start it from the Next's Browser. The border stripes red and cyan, as when a tape loads, while the installer waits for
the Pi and checks it, and the Next plays the steady leader tone of a tape. The screen is black, with the version
(`NEXTBOX V0.6.4`) and the step it is on at the bottom.

![The install screen, installing: checking the Pi](images/install.png)

When nextboxd goes to the Pi, the border stripes blue and yellow, and the tone turns into the warble of the data,
until the app is copied to the Next's card (`SENDING NEXTBOXD` to the end of `COPYING`). The Nextbox picture builds up
line by line, as a 48K Spectrum screen loads from tape, and is whole when the transfer is done. The sound stops with
the stripes. If NextZXOS has given the app the memory the picture is drawn in, the install shows no picture: the
screen stays black, with the stripes in the border and the messages.

![The install screen, installing: sending nextboxd](images/install-sending.png)

The steps, in order:

- `WAITING FOR THE PI 12 S`, only while the Pi is still starting up, with the seconds waited. It waits up to two
  minutes.
- `CHECKING THE PI`.
- `SENDING NEXTBOXD 45 %`, then `SAVING ON THE PI CARD`, `STARTING NEXTBOXD` and `WAITING FOR NEXTBOXD`: nextboxd goes
  to the Pi, onto its card, and starts.
- `COPYING TO C:/NEXTBOX/NEXTBOX.NEX 40 %`: the app goes onto the Next's card.

If AlpineNext runs in its read-only mode, `SAVING ON THE PI CARD` also says
`ALPINENEXT SAVES ALL ITS PENDING CHANGES TO ITS CARD`. AlpineNext saves nextboxd to its card, and with it any other
change on the Pi that is not saved yet.

The install takes about 18 seconds with the Pi already running, and about 23 seconds right after you switch the Next
on, while it waits for the Pi to start. Do not switch off while it runs. If you do, start `nextbox-installer.nex`
again.

At the end the border is black, and the screen says `INSTALLED` and
`FROM NOW ON START C:/NEXTBOX/NEXTBOX.NEX`. Press `ENTER` (`ENTER GO ON`),
and Nextbox opens on TRACKS, its home screen.

![The install screen, installed](images/installed.png)

You can delete the download after the install, or keep it.

## Starting Nextbox

From then on, start `C:/NEXTBOX/NEXTBOX.NEX` from the Browser. The screen comes up at once, and the app connects to
the Pi in the background.

The Nextbox picture shows for 2 seconds first. Press any key, or click the mouse, to skip it at once: the key does
nothing else. A key you already hold when the app starts, such as the `ENTER` that started it, does not skip it.
Right after an install there is no picture: the app opens on TRACKS.

![The picture at the start](images/splash.png)

Until it is connected, the bottom line of the screen says what it is doing, in place of the key hints:

- `PI: WAITING FOR ALPINENEXT 12 S` while the Pi starts up;
- `PI: CHECKING THE PI`, `PI: STARTING NEXTBOXD` and `PI: WAITING FOR NEXTBOXD`.

With the Pi already running, it connects in about a second. Right after you switch the Next on, it connects once
AlpineNext has started, after about 15 seconds. The keys work while it waits, and the sound comes once it is
connected.

If the Pi's copy of nextboxd is missing, or is not the one the app carries, the app sends it again: the bottom line
shows `PI: SENDING NEXTBOXD 45 %` and `PI: SAVING ON THE PI CARD` first.

If connecting fails, the bottom line says why, followed by `ENTER RETRY`, for example `PI: NO ANSWER   ENTER RETRY`.
Press `ENTER` to try again.

## Upgrading

Download the newer release and start it once, as above. It installs the new version on both cards. Your songs and
settings stay.

If the download is older than the installed version, it asks first, before it changes anything:

```
C:/NEXTBOX/NEXTBOX.NEX HAS V0.6.1
THIS FILE IS V0.6.0
IT IS OLDER
ENTER INSTALL V0.6.0   BREAK KEEP V0.6.1
```

It asks the same way, with `THEIR ORDER IS UNKNOWN` in place of `IT IS OLDER`, when it cannot tell which version is
newer: a test build, for example. If the installed file has no version, the first line says
`C:/NEXTBOX/NEXTBOX.NEX HAS NO VERSION` and the keys say `BREAK KEEP IT`.

`ENTER` installs the download. `BREAK` changes nothing: the screen says
`NOTHING CHANGED. START C:/NEXTBOX/NEXTBOX.NEX` and `ANY KEY RESTARTS THE NEXT`, and the next key restarts the Next.

## If something goes wrong

When a step fails, the install screen says what failed in red, with a hint under it. At the bottom it offers
`ENTER TRY AGAIN   BREAK GO ON WITHOUT THE PI`. Once Nextbox is installed, a start shows the same failures in a
short form on the bottom line, such as `PI: SPI LINK OFF   ENTER RETRY`; the table gives both.

![The install screen, a failure: the Pi does not answer](images/install-failed.png)

`ENTER` starts again from the first step. `BREAK` goes on to TRACKS without the Pi, and so without sound: the bottom
line says `NO PI: NEXTBOXD NOT RUNNING`, and `ENTER` on TRACKS tries again in the background (chapter 10). When the
installer cannot read its own file, it offers only `BREAK`, and `ENTER` on TRACKS stays REC.

The messages you are most likely to meet:

| Message | What to do |
|:----------------------|:----------------------------------------|
| `THE PI DOES NOT ANSWER` (`PI: NO ANSWER`) | Check that the Pi is fitted and that AlpineNext is on its card. If the Pi was only just switched on, press `ENTER` to try again. |
| `THE PI SPI LINK IS OFF` (`PI: SPI LINK OFF`) | The Next's core has no SPI link to the Pi. Use a core with the link ([SUPPORTED.md](https://nextbox.nisdom.com/supported/) names the tested one). |
| `ALPINENEXT IS TOO OLD` (`PI: ALPINENEXT TOO OLD`) | Update AlpineNext to 0.5.9 or newer. |
| `NEXTBOXD ARRIVED DAMAGED` (`PI: NEXTBOXD DAMAGED`) | Press `ENTER` to try again. If it happens again, download the file again, check its checksum and copy it again. |

For any other failure, press `ENTER` to try again. If it keeps failing, switch the Next off and on, and start again.
Chapter 10, "When something goes wrong", lists every message and what to do about it.

If you use AlpineNext's `tzxkeys`, stop it while you play Nextbox: it shares the Pi's link to the Next.

## What is written where

**On the Next's card:**

- `C:/NEXTBOX/NEXTBOX.NEX`, the app. It carries nextboxd too, so if the Pi's copy goes missing, the next start puts
  it back.
- `C:/NEXTBOX/SONGS/`, your songs, one `.nxb` file each.
- `C:/NEXTBOX/SETTINGS.CFG`, your settings: the HOME settings, your own sounds, the autosave time and
  the name of the current song.

**On the Pi's card**, in the folder `/opt/nextbox/release/`: nextboxd (`nextboxd-<version>`) and a file `current` that
names it. The Pi holds one release: an install removes any other `nextboxd-*` there.

**nextboxd never starts when the Pi starts up.** Only the app starts it. Once started, it keeps running, idle when the
app is not running, until the Pi is switched off. So the next start of the app connects at once, and finds the song
as you left it.

## The demo song

The download also carries a demo song, House One; the installed `C:/NEXTBOX/NEXTBOX.NEX` does not. When you start
the download, the app copies the song to `C:/NEXTBOX/SONGS/HOUSE ONE.nxb` once it has connected to the Pi, when no
file of that name is in the folder, and makes the folder when it is missing.

The copy takes about 2.5 seconds and shows nothing of its own. If you press a file key meanwhile (SAVE, OPEN or the
FILE card), the screen says `BUSY`: try again a moment later.

![BUSY: a file key pressed while the demo song is copied to the card](images/busy.png)

A song that is there is never touched, changed or not, so your changes to House One stay. To get the original back,
delete the song in OPEN (chapter 8) and start `nextbox-installer.nex` again. Over the same version it installs
nothing: it starts the app, which copies the missing song. Chapter 3,
[First steps](03-first-steps.md), opens House One and plays it.
