---
title: "Appendix B: Credits"
weight: 13
---

# Appendix B: Credits

Nextbox is made by Orest Kulik, on the work of the people below. ABOUT in HOME ([chapter 9](09-settings.md)) names
SLOOP and Felucca on the Next's screen too.

## SLOOP

SLOOP is an open firmware for the M-VAVE FM-1, written by isod89: the sound engines, the effects, the sequencer and
the sounds that Nextbox plays, and the screens and pages it lays out on the Next. Nextbox runs SLOOP 2.8.5. Its
source is at [github.com/isod89/sloop-fm1](https://github.com/isod89/sloop-fm1), under the GNU General Public
License, version 3 only.

## Felucca

SLOOP is based on Felucca, the open firmware for the FM-1 by Leo Kuroshita, Hügelton Instruments. "Felucca" and
"Hügelton Instruments" are names of Hügelton Instruments.

SLOOP and Felucca carry the work of others in turn, among them msfa from Dexed (FM6), DaisySP and Rings' sympathetic
strings (PHYS), and sample recordings from Versilian Studios and Sonic Pi (SAMPLE). SLOOP's `LICENSING.md` names them
all, with their licences.

## TATER and House One

The demo song, House One, comes from the TATER project,
[github.com/davydegravy/tater-sloop2](https://github.com/davydegravy/tater-sloop2). Its author is credited as
Teachie Beachie (original). The song is licensed GPL-3.0-only.

## The fonts

- The app's font on the Next's screen is unscii-8, by viznut, in the public domain.
- The source also carries font8x8_basic, by Daniel Hepper after the public domain IBM VGA fonts by way of Marcel
  Sondaar, in the public domain; the app's font tool can read it.
- This manual is set in Inter, by Rasmus Andersson, under the SIL Open Font License 1.1, with keys and code in
  DejaVu Sans Mono, under the Bitstream Vera and DejaVu licences.

## Nextbox's licences

What you download, `nextbox-installer.nex`, is licensed GPL-3.0-only as a whole: it combines the app with SLOOP's
screens and nextboxd with SLOOP's engine. The release carries the whole source beside it. The nextbox platform's own
source in `platform/` (the Pi daemon, the Next-side apps, the wire protocol and the tools) is MIT, and stays MIT inside
the GPL whole; the Pi loader in the download is platform code too.
`LICENSING.md`, in the [source archive](https://nextbox.nisdom.com/download/), says which part carries which
licence, and why.

Nextbox comes with no warranty, as the GPL says.

"M-VAVE" and "FM-1" are trademarks of their owners. Nextbox is not affiliated with them.
