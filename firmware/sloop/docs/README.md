# SLOOP on the Next: build, run and keys

This module is SLOOP, the open firmware of the M-VAVE FM-1 synth, on the ZX Spectrum Next KS3 with its Raspberry Pi
Zero. The Pi runs SLOOP's sound engines inside `nextboxd` (the platform's daemon, with the engine `fm1`). The Next
runs the interface, a Z80 app, `nextbox.nex`, and the two talk over the SPI mailbox (NBNX v5). The app has TRACKS,
playing notes on four tracks, sounds, tempo, play/stop, the click, the PRESETS card, recording (REC), the steps
(STEPS), NOTES and PATTERN, DRUMS, ERASE, undo and clear, the song and its files, the performance layers PUNCH, ROLL,
KEY and MIX, the sound pages ENV, LFO, FX, SEL, EDIT, ARP and GLO, and HOME and ABOUT. Users get it as one installer,
`nextbox-installer.nex`, for a stock AlpineNext (below, and the manual's chapter 2, `docs/manual/02-installing.md`).

Other documents here:
- [next-memory.md](next-memory.md): the Z80 memory map and the screen;
- [ui-inventory.md](ui-inventory.md): what SLOOP 2.8.5 shows on the FM-1, as input for the Next screens (a
  record, as made).

## Build

From the repo root; `make` prints the commands. The Pi and Z80 builds run in Docker (see `platform/docs/devloop.md`).
The module's build is `module.mk` (the engine, the generated headers, the tests) and `next/app.mk` (the app and its
host tests), read by the root Makefile between the platform's definitions and its rules: one make sees the whole
graph.

| Target | Does |
|---|---|
| `make gen` | SLOOP's generated tables, the sound bank and the font, in `build/gen` |
| `make pi` | cross-builds nextboxd for the Pi, with the SLOOP engine (`build/pi/nextboxd-fm1`, `--engine fm1`) |
| `make nextbox` | builds the Next app, `build/next/nextbox.nex`, with z88dk in Docker |
| `make clean` | removes `build/`; `dist/` and `dist-test/` are removed by hand |
| `make fm1-test` | the module's host tests (SLOOP's core on the Pi side, `test_fm1_files` and the others) |
| `make fm1-next-test` | the host tests of the app's portable C, without Docker |
| `make fm1-golden-song` | the golden-song renders against the core's acceptance hash; `PI=1` runs them in the Pi image, the check after a toolchain or image change |
| `make filesmoke`, `make perfcheck` | checks on the KS3: the song save and load through the card (below), and the render CPU with punches and rolls running |
| `make test` | all host tests (Pi side, Next side, the Python tests of nxdev and the lint tools, the module's) |
| `make lint` | ruff, cppcheck, shellcheck, SPDX, the platform boundary, JSONC, the docs (`lint-docs`), GitHub Actions |
| `make check-standalone` | tests and lints the platform alone (`make test lint`), without the modules |

## Run

The Mac is joined to the Pi by the USB gadget link (`ssh nextpi`); see `platform/docs/pi-access.md`.

1. `make run-pi FOLLOW=0` builds nextboxd, copies it to the Pi and restarts the service. `FOLLOW=0` does not tail
   the log.
2. `make welcome RESET=1` soft-resets the Next and presses Space on the Welcome screen, so the dev launcher comes up.
   Needed after a reset or after another app ran.
3. `make run-next APP=nextbox` builds the app and loads it through the launcher (3 to 6 s).
4. `make smoke` (with the app running) writes 16 notes into the ring from the Pi and checks that nextboxd played them.
5. `make filesmoke`: the save and load through the card. Run it with the app from this build running (it reads
   the addresses from `build/next/nextbox.map`), stopped, nobody at the keys, and nextboxd started with
   `--dump-dir /tmp/nbdump` for the run only:
   `ssh nextpi 'printf "NEXTBOXD_ARGS=\"--dump-dir /tmp/nbdump\"\n" > /etc/conf.d/nextboxd; rc-service nextboxd restart'`,
   and after it `ssh nextpi 'printf "NEXTBOXD_ARGS=\n" > /etc/conf.d/nextboxd; rc-service nextboxd restart'`.
   On the Pi, `tools/filesmoke.py` types keys into the app: a pattern on track 1, the sections A-D, SAVE, NEW SONG,
   OPEN and Enter on the saved song, SAVE again. It checks that the image read back from the card equals the one
   written and that the second save writes it again, and prints the times, the longest frames, render CPU, and what
   files.c timed itself (`files_tm`: each job and the longest esxDOS call, in CTC ticks). Then
   the card's file comes to the Mac, and `test_fm1_files --accept` plays it for 20 s (`FILESMOKE_SECONDS`) in
   SLOOP's own host build (`nxb_render`) and in a fresh core: the same hash. It ends with `accept OK`. It stores into
   the sections and saves the current song: run it on a song you can lose.

If nextboxd is not running, the app says `NO PI: NEXTBOXD NOT RUNNING` after 3 s and redraws everything when it
attaches again.

## The release and the install

`make release` (root) writes `dist/nextbox-installer.nex` and `dist/nextbox-installer.nex.sha256`: the app `nextbox`
built with its dev hooks off (`PAGES_CANNED=0 LAUNCH_DEVFILE=`), with nextboxd-fm1 and the platform's Pi loader as its
payload, and the demo song in the payload's files part; firmware id `fm1`, installed name `C:/NEXTBOX/NEXTBOX.NEX`
(`module.mk`). `nbpack verify` checks the song in it too (`--expect-file`). It ends by verifying it and running
`tools/namecheck.py` (`NB_RELEASE_CHECKS`), which fails on a release file name holding `sloop`, and on a string of the
app or nextboxd holding it (ABOUT's credit lines excepted) or naming an older wire magic. `make release-broken` writes
`dist-test/nextbox-installer-broken.nex` (version `<VERSION>-broken`, nextboxd damaged on arrival) and runs the same
check, which then sees both files. The version is `git describe --tags --always --dirty` unless `VERSION=` is given;
ABOUT shows it in capitals (`VERSION V0.6.0`), and so does the install screen's header. Making a release:
`platform/docs/devloop.md`. The release also carries the manual, `dist/nextbox-manual.pdf` (and `.html`), which
`make manual` writes from `docs/manual` (`NB_RELEASE_EXTRA`). Its screenshots show the version `SHOT_VERSION` in
`module.mk`: before the tag, set `SHOT_VERSION` to the version to tag, run `make screenshots`, commit the images, then
tag. With `RELEASE_TAG` set `make release` fails unless `SHOT_VERSION` is the version (without it, a warning).
The code: `next/launch.c` (bank 35, with the platform's `nbboot.c`), `next/lscreen.c`
(bank 36, the texts and the install screen), `next/lfiles.c` (bank 25, the songs, with the platform's `nbfiles.c`); memory and the KS3 times: `next-memory.md`, "The release's pages" and
"What the draw times limit".

**At start** the app reads the NEX loader's handle (`__z_fd_nex`):
- **no handle** (pushed by `make run-next`), or a NEX without an `fm1` payload: **dev**, it attaches to the
  running service;
- **a payload:** it compares its payload header with that of `C:/NEXTBOX/NEXTBOX.NEX`. The same header: **a start**.
  No file: **an install**. Another header: an install, but first **the question** when the download is older than
  the installed version, or when either version is not `vX.Y.Z` (with `-N-gHASH` or `-dirty` at most), or when the installed
  file is another firmware's or not a release.

**The install screen** (blocking; no notes play). The header picture of the release (256 x 192, 256 colours) is on
Layer 2, black at first. The border stripes red and cyan while the console waits and the link is checked, blue and
yellow from the transfer on (a copper list, `lpic.c`); it is black on INSTALLED, the question, NOTHING CHANGED and
failures. The tape sound follows the stripes on AY 1: the leader tone (807 Hz) with red and cyan, the data (1023 or
2047 Hz, one at random each frame) with blue and yellow, silence with black. The picture builds up line by line in the
48K screen order as nextboxd is sent. The messages are in a black panel at the bottom: `NEXTBOX` and the version of the
running file while installing, then the step, and the keys on the panel's last row (row 27). NextZXOS keeps the 16 KB
banks 9 to 11 for its Layer 2 screen; the app checks every page it takes from NextZXOS against them (the page guard) and
shows no picture if one is there: the picture window is black, the stripes show in the border and the messages as usual.
Details: `next-memory.md`.

| Step | Text |
|---|---|
| the console (CR every 2 s, up to 120 s) | `WAITING FOR THE PI 12 S` (the seconds waited) |
| the link check, staging, the line, the loader starting | `CHECKING THE PI` |
| the transfer (STATE 2), the unpacking (4) | `SENDING NEXTBOXD 45 %` |
| the write and the persist (STATE 7) | `SAVING ON THE PI CARD`; in RO overlay mode also `ALPINENEXT SAVES ALL ITS PENDING CHANGES TO ITS CARD` |
| the start (STATE 5, 6) | `STARTING NEXTBOXD` |
| the attach (up to 10 s) | `WAITING FOR NEXTBOXD` |
| the copy to the card, then its read back | `COPYING TO C:/NEXTBOX/NEXTBOX.NEX 40 %` |
| done | `INSTALLED`, `FROM NOW ON START C:/NEXTBOX/NEXTBOX.NEX`; `ENTER GO ON` goes to TRACKS |

**The splash.** At every start (a start of the installed file, not right after an install, not in the dev loop) with
the picture in the NEX, the app shows it for 2 s (100 frames) on Layer 2 with the tilemap off, then TRACKS. Any key or
a mouse click ends it at once and does nothing else (no note); a key already down at the start does not end it. The
start of nextboxd goes on meanwhile.

A failure shows its two lines (the first in red; the table in the manual, `docs/manual/10-troubleshooting.md`,
"When a step fails") and `ENTER TRY AGAIN   BREAK GO ON WITHOUT THE PI`: ENTER starts again from the console step; BREAK goes to TRACKS
without the Pi (the status bar says `NO PI: NEXTBOXD NOT RUNNING`; ENTER on TRACKS retries, see **ENTER** below). When the app
cannot read its own file the keys are `BREAK GO ON WITHOUT THE PI` only, and ENTER stays REC. After NB-E10 (`nextpi-admin_persist` failed) INSTALLED also shows
`ALPINENEXT COULD NOT SAVE TO ITS CARD` and `NEXTBOXD RUNS UNTIL THE PI RESTARTS`.

**The question:** `C:/NEXTBOX/NEXTBOX.NEX HAS V0.6.1`, `THIS FILE IS V0.6.0`, `IT IS OLDER` (or `THEIR ORDER IS
UNKNOWN`), and `ENTER INSTALL V0.6.0   BREAK KEEP V0.6.1` (versions in capitals, at most 24 characters). Nothing is
written to either card before the answer. ENTER installs. BREAK shows `NOTHING CHANGED. START C:/NEXTBOX/NEXTBOX.NEX`
and `ANY KEY RESTARTS THE NEXT`: the next key soft-resets to NextZXOS (the older app must not start the newer
nextboxd). While the install screen shows, NR 0x7F is 0xFF, so a nextboxd already running on the Pi cannot attach
before the loader decides.

**A start:** TRACKS at once, and the launch runs in the background, one step a frame. Until the app is connected the
status bar shows `PI: ` and the step: `PI: WAITING FOR ALPINENEXT 12 S`, `PI: CHECKING THE PI`, `PI: SENDING
NEXTBOXD 45 %` (a repair: the Pi's copy was missing or wrong), `PI: SAVING ON THE PI CARD`, `PI: STARTING
NEXTBOXD`, `PI: WAITING FOR NEXTBOXD`. A failure shows its status text and `ENTER RETRY`, for
example `PI: NO ANSWER   ENTER RETRY`. When the release's nextboxd already runs it attaches at once, before the
console step. After NB-E10, `PI: NOT SAVED ON THE PI CARD` shows for 3 s once connected.

**What the installer puts on the Next's card:** the app as `C:/NEXTBOX/NEXTBOX.NEX` (an install), and the demo song
`C:/NEXTBOX/SONGS/HOUSE ONE.nxb` (`module.mk` `NB_RELEASE_FILES`). Once a launch ends connected (an install or a
start, also one that found the release's nextboxd running; not a retry after BREAK on a failure), the app copies the
song when no file of that name is in `C:/NEXTBOX/SONGS`, and makes the folder when it is missing. A song that is there, changed or not, is never touched;
one that cannot be copied (a full card) is left out, with no message, and the app goes on. The copy shows nothing of
its own and takes about 2.5 s, one esxDOS call a frame; meanwhile a file action of the app (SAVE, OPEN, the FILE card)
says `BUSY` and the autosave waits. Running the download again (a start) copies it again after it was deleted. The
installed `NEXTBOX.NEX` carries no song: it ends after the binary. OPEN lists `HOUSE ONE`.

**House One** (`songs/house-one.sloopsong`, `songs/README.md`): "House One" by Teachie Beachie (original), from the
TATER project (https://github.com/davydegravy/tater-sloop2, commit `dcfae13b0b9f`), GPL-3.0-only. The build turns it
into `$(BUILD)/songs/house-one.nxb` (`tools/song2nxb.py`).

**ENTER** is REC when the app is connected, on the dev path, and after BREAK on the install screen when the app could
not read its own file. While a start is not connected it is the retry: after a failure, or after the link was lost, it starts
the launch again from the console step; while the launch is still running it does nothing. After BREAK on a failure of
the install screen, ENTER on TRACKS retries that launch (the install or the start) in the background, with its `PI:`
lines on the status bar; it never runs the files step (running the installer again copies the demo song). Once a
retried install has ended well, a later retry is a start of the installed pair.

**`LAUNCH_DEVFILE=<path>`** (a dev hook, never in a release): `make run-next APP=nextbox
LAUNCH_DEVFILE=C:/NEXTBOX/NEXTBOX.NEX` makes the pushed app take that file as its own, so it tests a start;
`LAUNCH_DEVFILE=C:/DEV/nextbox-installer.nex` (put there with `make sd-put FILE=dist/nextbox-installer.nex
DEST=C:/DEV/nextbox-installer.nex`) tests an install or the question. The file must hold the same app as the push (the
app takes its bank table from it). Without the hook a push is always dev.

**On the Pi** the release lives flat in `/opt/nextbox/release/` (`nextboxd-<version>` and `current`, one release
per Pi) and runs as a plain process with its log in `/tmp/nextboxd.log`. `make run-pi` stops it before it starts the dev
service; the installed files stay.

## Keys

"S+" is Symbol Shift held and "C+" is Caps Shift held. Sources: `firmware/sloop/next/keys.h` and `kbd_map` in
`platform/next/common/kbd.asm`.

| Keys | Does |
|---|---|
| Z S X D C V G B H N J M | piano, lower octave (white keys Z X C V B N M, sharps S D G H J); Z is C3 at octave 0 |
| Q 2 W 3 E R 5 T 6 Y 7 U | piano, an octave up (white keys Q W E R T Y U, sharps 2 3 5 6 7); Q is C4 |
| 1 / 0 | octave down / up (not on the drum track; in PUNCH and MIX 0 does nothing and 1 is a tile) |
| TRUE VIDEO / INV VIDEO (hold) | on the drum track, while hitting a pad: TRUE VIDEO makes a GHOST hit, INV VIDEO a HARD one (the others are NORM), wherever the pads play. In PUNCH: TRUE VIDEO = REV THROW, INV VIDEO = ECHO THROW, both = both. Screens label them `TV` and `IV`. They sit outside the 8 x 5 matrix, 0 of 13 combinations tested ghost |
| S+1 ... S+4 | select track 1 to 4; track 4 is the drums |
| 1 2 3 4 / Q W E R / A S D F / Z X C V | on the drum track: the 16 drum pads |
| 5 6 7 8 / T Y U I / G H J K / B N M | on the drum track: the same pads again, for fast rolls (pad 16 has no double) |
| `,` / `.` | previous / next sound (drum track: kit) |
| `;` / `"` | tempo down / up by 1; with C+ by 10 |
| Space | play / stop |
| Up / Down | select the previous / next dial or value |
| Left / Right | change it by 1; with C+ by 10 |
| C+N or S+N | ENV LFO page screen, the frame on ENV: the ENV card (ATK DEC SUS REL, the envelope curve, and ENV DEST) across the top, LFO (with LFO 2, the waves) and LFO DEST under it |
| C+L or S+L | the same ENV LFO page screen, the frame on LFO |
| C+F | FX page screen: FX sends, FILTER, SLICER (the pattern), INSERT, INSERT 2, DLY, REV/CHO. On the drum track, six cards (no FX sends card) |
| C+K | SEL ARP page screen, the frame on SEL: SEL (with SEL 2, the scale) and ARP side by side |
| C+E | EDIT page screen: the engine's own pages (ANALOG, FM6, ...), FILTER (ANALOG only), VOICE, VOICE 2. On the drum track it opens DRUMS |
| C+A | the same SEL ARP page screen, the frame on ARP |
| C+G | GLO page screen: GLOBAL (with the click), MASTER, DRUMS, TEXTURE, TEXTURE 2 |
| S+BREAK | HOME (its title reads HOME): COLOR, FILTER RESO, VOL, STEP ADVANCE, DRUM PREVIEW, ABOUT, DEV MODE (ON: the Pi's USB port links to a development computer and no USB sound card plays; held 2 s to switch, the Pi reboots). Before the Pi's first image it shows its frame and key hints, and the status text (`NO PI`) in place of the title |
| C+P or S+P | PRESETS card (SAVE's first card): the sound list; Enter, Left or Right loads the framed sound |
| BREAK | goes back: a page screen, PRESETS, NOTES, DRUMS and SONG go to TRACKS; a layer goes back to the screen it was opened from; OPEN and SAVE AS go back to the SAVE layer; the REC screens ignore it; on TRACKS it does nothing |
| on a page screen | Up / Down walk the values across the cards in reading order (a card of two rows: its first row, then its second); Left / Right change the framed value by 1 (C+ by 10, held keys repeat); the same page key again moves the frame to the first value of the next card of its own family (on ENV LFO: C+N stays on ENV, C+L steps LFO and LFO DEST; on SEL ARP: C+K SEL, C+A ARP; on FX, EDIT and GLO every card); the other key of a merged screen (C+L on ENV LFO opened with C+N) moves the frame to its family without a redraw; the status bar names the key's family, the footer the screen and its pages (`ENV LFO  5 PAGES`); row 29 shows the key hints; the note keys play; S+1 ... S+4 select a track (on the drum track ENV LFO and SEL ARP do not open and close with `DRUM TRACK`, EDIT opens DRUMS); BREAK closes |
| on HOME | `;` / `"` the tab (SCREEN, AUDIO, SEQ, SYSTEM); Up / Down the row; Left / Right set the value; 0 steps the row, or opens ABOUT on the ABOUT row; 1 or BREAK closes. HOME plays no notes. On ABOUT, 1 or BREAK goes back to HOME; the other keys of HOME do nothing there |
| Enter | While a release start is not connected: try the launch again (above). Otherwise REC: record, always an overdub. Stopped, it opens REC READY (Space or the first note starts it); playing, it records at once; again it stops. S+1 ... S+4 moves the arm. In a free take Enter closes the loop and Space drops it |
| S+S | STEPS (the SEQ layer): all 64 steps as four 4 x 4 blocks. Tap a step key (1 2 3 4 / Q W E R / A S D F / Z X C V) to set or clear a step; hold one and use Left / Right for its values (note, velocity, ratchet, nudge, lock, fill); 5 6 7 8 pick the page of 16 steps. S+S again or BREAK closes it |
| C+S | NOTES (SEQ's piano roll), on a synth track: Up / Down pick NOTE, PITCH, LEN, FORCE and the sheet; Left / Right change the value (on NOTE they move to the next note); the piano keys write the note under edit; `,` `.` zoom the roll. On COPY and DELETE, press Right twice (AGAIN) to do it. C+S again moves to PATTERN |
| S+4, then C+S | DRUMS (the drum track): the grid, KIT and SOUND on one screen; 5 6 7 8 pick the page of 16 steps; C+S (or C+E) moves the white frame to the next group (GRID, KIT, SOUND); in KIT and SOUND the pads play the sounds |
| S+E | ERASE: hold the key of a note (synth tracks: the 24 piano keys) or a pad (drum track) to erase it, while playing or stopped. On the drum track, any key of the double block (5 6 7 8 / T Y U I / G H J K / B N M, for example T) switches MUTE mode, where a pad mutes or unmutes its sound. S+E again or BREAK closes it |
| S+F | PUNCH (FX): hold a key to punch an effect in, let go for out; one effect at a time, a new key takes over. The 16 white effects on 1 2 3 4 / Q W E R / A S D F / Z X C V (LOOP 4 ... WOBBLE), the 11 black ones on 5 6 7 / T Y U / G H J / B N (K LOW ... FADE); 8, I, K, M nothing. `;` `"` set FADE (0-15). Up / Down pick a dial, Left / Right change it: FILTER, DUST, DUCK, TRK FLT. S+F again or BREAK closes it |
| S+A | ROLL (ARP): hold pads (drum track) or piano keys (synth tracks) and they repeat at RATE (1/8 ... 1/64) while the music plays, several at once, and record while REC runs. Left / Right change RATE; 1 and 0 move the octave on a synth track; on the drum track TRUE VIDEO / INV VIDEO give ghost / hard rolls. S+A again or BREAK closes it |
| S+K | KEY (SEL): press a piano key to set the song key (the root); on every track, the drum track too. The dials CHORD (OFF, TRIAD, 7TH, 9TH, SUS4, POWER), SCALE, KEYS (OFF, SNAP, WHITE) and TRANSP. The keys show the scale (the root green, notes in the scale white) and, in chord mode, the chord each key plays (`M` minor, `5` power). No key plays notes inside this layer. On the drum track only SCALE is shown. S+K again or BREAK closes it |
| S+G | MIX (GLO): 1 2 3 4 mute tracks 1-4, Q W E R solo them, A plays a FILL while held, S arms the next BAR as a fill (again cancels), V taps the tempo (and shows it, flashing on the beat). Up / Down pick a track level, Left / Right change it. S+G again or BREAK closes it |
| EDIT / C+EDIT | undo / redo (one level, as SLOOP) |
| DELETE | tapped: clears a held step's nudge, locks and fill in STEPS, deletes the note under edit in NOTES. Held for 2 s: clears the selected track, with a ring that fills while you hold |

Held Up, Down, Left, Right, `;` and `"` repeat: the first repeat after 400 ms, then every 80 ms, with C+ kept. Left
and Right do not repeat on PRESETS. No other key repeats.

The Kempston mouse also works: click or hover a dial, a value or a track row, drag or use the wheel to change a
value. It is built but not yet checked on the hardware (the KS3 has no mouse). The mouse acts on TRACKS and the page
cards; the REC and layer screens take keys only.

**The note keys** play like the FM-1 keybed: each is a key press that SLOOP's own key code turns into notes, so the song key, SCALE, KEYS, CHORD and TRANSP change what they play (with KEYS OFF, CHORD OFF and TRANSP 0, Z is C3 and Q is C4 at octave 0). Layers toggle: a layer key opened over another layer replaces it. A held punch and rolls survive STOP.

**The page screens** show what the Pi sends as finished text: each card has a title, its values with their units and, for ENV, LFO, SLICER and SEL, a graph (SEL's scale is a small piano keyboard: the root white, the notes of the scale in the track colour). ENV and LFO share one screen, SEL and ARP another; FX, EDIT and GLO have one each. A page and its second page are one card of up to two rows of values, every card is 11 rows high, and every value has one tall size and a fixed place. A value changes without flicker: only its own cells are rewritten. On the KS3 a page screen draws in full in 93 ms at worst, a value step in 4-5 ms; HOME in 47-50 ms, ABOUT in 43-44 ms. The song's values are the same as on the FM-1 (the pages do what SLOOP's pages do). COLOR in HOME recolours the page screens, SAVE's pages, HOME and ABOUT; MONO is the plain greys. STEP ADVANCE OFF keeps the NOTES cursor on the same step after a note is written (ON moves it on); DRUM PREVIEW ON sounds the drum picked with the SOUND dial (in DRUMS, and in STEPS on the drum track) and, on DRUMS' GRID, the hits of the step that STEP moves to; FILTER RESO sets the track filter's resonance; VOL (0 to 100 in steps of 5) the level of the whole mix (SLOOP's master level, the FM-1's MASTER knob). The settings are kept in `C:/NEXTBOX/SETTINGS.CFG` and come back after a power cycle; the songs are in `C:/NEXTBOX/SONGS/`.

**NOT YET:** GRAPH (the visualiser) and SONG (C+S again on PATTERN) show the message `NOT YET`; they are planned. MIDI (MIDI LEARN, GLO's MIDI pages) is planned too.
