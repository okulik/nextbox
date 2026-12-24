---
title: When something goes wrong
weight: 10
---

# When something goes wrong

This chapter lists every message Nextbox and its installer show, what each means and what to do about it. It starts
with the install and the link to the Pi, then the sound, then the messages you meet while you play, and ends with a
few things that surprise new players.

## Where messages show

- **On the install screen**, the installer writes its step, its failure or its question in the middle of the screen,
  and the keys you can press at the bottom.
- **On TRACKS, the layers, STEPS, ERASE, DRUMS, SONG, OPEN, SAVE AS and the REC screens**, a message takes the place
  of the key hints on the bottom line.
- **On the page screens, SAVE's cards, NOTES and HOME**, a message shows over the top line.

A message stays for about 1.5 seconds, a question for as long as it waits for its answer. A text about the link to the
Pi, such as `PI: WAITING FOR NEXTBOXD`, stays until the link changes.

## Installing and starting

The install screen ([chapter 2](02-installing.md)) shows its steps one after another. None of them needs anything from
you:

| Step | What happens |
|:-----------------------------|:------------------------------------------|
| `WAITING FOR THE PI 12 S` | the Pi is still starting up; it waits up to two minutes |
| `CHECKING THE PI` | it checks the Pi's system |
| `SENDING NEXTBOXD 45 %` | nextboxd goes to the Pi |
| `SAVING ON THE PI CARD` | the Pi writes nextboxd onto its card |
| `ALPINENEXT SAVES ALL ITS PENDING CHANGES TO ITS CARD` | only in AlpineNext's read-only mode: AlpineNext saves every change on the Pi not saved yet, nextboxd among them |
| `STARTING NEXTBOXD`, `WAITING FOR NEXTBOXD` | nextboxd starts and connects |
| `COPYING TO C:/NEXTBOX/NEXTBOX.NEX 40 %` | the app goes onto the Next's card |
| `INSTALLED`, `FROM NOW ON START C:/NEXTBOX/NEXTBOX.NEX`, `ENTER GO ON` | done: `ENTER` opens TRACKS |

When the installed version is newer, or when the installer cannot tell, it asks first: the lines
`C:/NEXTBOX/NEXTBOX.NEX HAS V0.6.1` (or `C:/NEXTBOX/NEXTBOX.NEX HAS NO VERSION`), `THIS FILE IS V0.6.0`, and
`IT IS OLDER` or `THEIR ORDER IS UNKNOWN`, and the keys `ENTER INSTALL V0.6.0   BREAK KEEP V0.6.1`, or
`ENTER INSTALL V0.6.0   BREAK KEEP IT` when the installed file has no version. `ENTER` installs the download; `BREAK`
changes nothing. Then the screen says `NOTHING CHANGED. START C:/NEXTBOX/NEXTBOX.NEX` and
`ANY KEY RESTARTS THE NEXT`: press a key, and start the installed app.

When you start `C:/NEXTBOX/NEXTBOX.NEX`, TRACKS comes up at once and the same steps show on the bottom line, with
`PI:` in front: `PI: WAITING FOR ALPINENEXT 12 S`, `PI: CHECKING THE PI`, `PI: SENDING NEXTBOXD 45 %`,
`PI: SAVING ON THE PI CARD`, `PI: STARTING NEXTBOXD` and `PI: WAITING FOR NEXTBOXD`. The line goes once Nextbox is
connected. `SENDING` shows only when the Pi's copy of nextboxd is missing or is not the one the app carries.

## When a step fails

The install screen says what failed in red, with a hint under it, and offers
`ENTER TRY AGAIN   BREAK GO ON WITHOUT THE PI`. `ENTER` starts again from the first step; `BREAK` goes on to TRACKS
without the Pi, and so without sound. When the installer cannot read its own file, it offers only
`BREAK GO ON WITHOUT THE PI`.

![The install screen, a failure: the Pi does not answer](images/install-failed.png)

A start of the installed app says the same in a short form on the bottom line, after `PI:` and before
`ENTER RETRY`, such as `PI: NO ANSWER   ENTER RETRY`. Press `ENTER` to try again.

| On the install screen | On a start | What it means, and what to do |
|:------------------------------|:--------------------|:---------------------------------------|
| `THE PI DOES NOT ANSWER`, `IS THE PI FITTED, WITH ALPINENEXT ON ITS CARD?` | `PI: NO ANSWER` | The Pi's console gave no answer for two minutes. Check that the Pi is fitted and that AlpineNext is on its card. If you have just switched the Next on, press `ENTER`. |
| `THE PI SPI LINK IS OFF`, `THIS CORE MAY HAVE NO PI SPI LINK: SEE SUPPORTED.MD` | `PI: SPI LINK OFF` | The Next's core has no SPI link to the Pi. Use a core with the link: [SUPPORTED.md](https://nextbox.nisdom.com/supported/) names the tested one. |
| `ALPINENEXT IS TOO OLD`, `NEXTBOX NEEDS ALPINENEXT 0.5.9 OR NEWER` | `PI: ALPINENEXT TOO OLD` | Update AlpineNext to 0.5.9 or newer. |
| `THE PI HAS NO PYTHON WITH SPIDEV AND LZMA` | `PI: NO PYTHON` | AlpineNext's Python is incomplete. Update or reinstall AlpineNext. |
| `NEXTBOXD ARRIVED DAMAGED`, `IF IT HAPPENS AGAIN, COPY THE DOWNLOAD AGAIN` | `PI: NEXTBOXD DAMAGED` | nextboxd did not reach the Pi whole. Press `ENTER`. If it happens again, download the file again, check its checksum ([chapter 2](02-installing.md)) and copy it again. If a start of `C:/NEXTBOX/NEXTBOX.NEX` says it every time it sends nextboxd, that copy is damaged: delete it and start the download again. |
| `CANNOT READ OR WRITE THE .NEX FILE`, `COPY THE DOWNLOAD TO THE CARD AGAIN` | `PI: FILE ERROR` | The Next cannot read its own file, or cannot write the app to its card. Copy the download to the card again, and check that the card has room. |
| `THE PI CANNOT WRITE ITS CARD` | `PI: CANNOT WRITE ITS CARD` | The Pi's card is full or read-only. |
| `NEXTBOXD DID NOT START`, `ITS LOG: /TMP/NEXTBOXD.LOG ON THE PI` | `PI: NEXTBOXD DID NOT START` | nextboxd stopped right after it started. Press `ENTER`. Its log, `/tmp/nextboxd.log` on the Pi, says why, until the Pi is switched off ("Checking the Pi" below). |
| `NEXTBOXD DOES NOT ANSWER`, `ITS LOG: /TMP/NEXTBOXD.LOG ON THE PI` | `PI: NEXTBOXD DOES NOT ANSWER` | nextboxd started, but did not connect to the Next within 10 seconds. Press `ENTER`, and read its log as above. |
| `THE PI STOPPED ANSWERING` | `PI: STOPPED ANSWERING` | The Pi answered, then fell silent. Press `ENTER`. |
| `THE TRANSFER STOPPED` | `PI: TRANSFER STOPPED` | Sending nextboxd stalled on one side for 10 seconds or more. Press `ENTER`. |
| `THE PI CANNOT READ THE NEXT OVER SPI` | `PI: CANNOT READ THE NEXT` | The Pi could not read the Next over the link. Press `ENTER`. |
| `THE PI LOADER FAILED (E1)`, or another number | `PI: LOADER FAILED E1` | The Pi's loader stopped with an error of its own. Press `ENTER`. |
| `THE PI LOADER DOES NOT KNOW THIS FILE` | `PI: UNKNOWN FILE` | The file is not a Nextbox release that this loader knows. Download it again; if it still happens, use a matching release. |
| `NOT ENOUGH MEMORY`, `NEXTZXOS HAS NO 8K PAGE FREE` | `PI: NO MEMORY` | NextZXOS has no memory to spare for the link. Switch the Next off and on, and start Nextbox before anything else. |

For the failures where the table says only "press `ENTER`": if it keeps failing, switch the Next off and on, and start
again. If you use AlpineNext's `tzxkeys`, stop it first: it shares the Pi's link to the Next.

**Not a failure:** `ALPINENEXT COULD NOT SAVE TO ITS CARD` and `NEXTBOXD RUNS UNTIL THE PI RESTARTS`, under
`INSTALLED`, or `PI: NOT SAVED ON THE PI CARD` for 3 seconds once a start has connected. This happens only in
AlpineNext's read-only mode. Nextbox works; when the Pi restarts, the next start of the app sends nextboxd again.

## NO PI: NEXTBOXD NOT RUNNING

`NO PI: NEXTBOXD NOT RUNNING` shows on every screen when Nextbox has no link to nextboxd: after `BREAK` on a failure,
or when nextboxd stops answering for 3 seconds while you play. The keys still work and the screens still show the
song, but nothing sounds, and files cannot be saved or opened.

- If nextboxd answers again, the line goes by itself, and the song is as you left it: it lives on the Pi.
- On TRACKS, `ENTER` starts the connection again, as a start does, with the same `PI:` lines.
- After a DEV MODE switch ([chapter 9](09-settings.md#dev-mode)) the Pi reboots, so the bottom line shows
  `PI REBOOTING` with the same ring of cells filling as the wait goes on — about two minutes — and Nextbox starts
  the connection again by itself once the Pi is back, with the `PI:` lines; `ENTER` does it by hand at once.
- After `BREAK` on the install screen, `ENTER` on TRACKS tries the install or the start that failed again, in the
  background, with its `PI:` lines on the bottom line. Once the install has ended well, the next retry is a start.
  Such a retry never copies the demo song: start `nextbox-installer.nex` again for that
  ([chapter 2](02-installing.md)). When the installer could not read its own file, `ENTER` stays REC: reset the
  Next and start the installer again.

## Checking the Pi

The dot command `.term` on the Next opens the Pi's console ([chapter 1](01-what-is-nextbox.md)). These commands
show what Nextbox needs:

- `/opt/nextpi/bin/nextpi-admin_version` prints AlpineNext's version: 0.5.9 or newer.
- `cat /boot/usercfg.txt` shows the line `arm_freq=1000` under `[pi0]` when the Pi runs at 1 GHz.
- `cat /opt/nextbox/release/current` names the nextboxd installed on the Pi.
- `cat /tmp/nextboxd.log` shows nextboxd's log, which lasts until the Pi is switched off.

## The sound

The Pi makes all of Nextbox's sound and sends it to the Next as a digital stream, or to a USB sound card, which
plays it from its own output. The Next mixes the stream in where it mixes its own sound, and plays it from the
3.5 mm jack, the speaker, and the TV over HDMI. The Next's own sound chips stay silent.

**No sound at all.** Check, in this order:

1. The bottom line: a `PI:` text or `NO PI` means Nextbox is not connected (above).
2. The song plays: the triangle in the header of TRACKS is white. Press `SPACE`.
3. The track plays: its row on TRACKS does not show MUTE, no other track shows SOLO (MIX, `S+G`, unmutes and
   unsolos), and its LVL is not 0.
4. The amplifier, headphones or TV are on and turned up.

**The sound breaks up or crackles** in heavy songs: the Pi runs out of time. Check that it runs at 1 GHz
([chapter 1](01-what-is-nextbox.md)).

**The sound is grainy in quiet passages, or has a faint hiss.** The Next takes only the top 10 bits of each of the
Pi's samples, so the sound reaches the jack and HDMI at about 10 bits, not the 16 that SLOOP makes. This is a limit
of the Next's input for the Pi, not of Nextbox. A loud mix keeps the most of those 10 bits: set the levels in
Nextbox high, short of distorting, and turn the amplifier down rather than the mix. A USB sound card on the Pi
avoids the limit altogether: Nextbox then plays the full 16 bits through the card's own output
([chapter 1](01-what-is-nextbox.md#where-the-sound-comes-out)).

**The USB sound card stays silent, and the sound comes from the Next.** Nextbox looks for the card when it starts,
and plays through the Next when it finds none. Check, in this order:

1. The card was plugged in while the Next was off. Power it off and on again with the card in.
2. In `.term`, `cat /proc/asound/cards` lists a card with `USB-Audio`. If it does not, the Pi does not see the card:
   try another card, or one without a hub between it and the Next.
3. DEV MODE on HOME (SYSTEM tab) is OFF: with it ON, no USB sound card plays ([chapter 9](09-settings.md#dev-mode)).
4. The card's output is turned up, and the headphones or the amplifier are on its jack, not the Next's.

**Quieter over HDMI.** The Next sends the mix to the TV well below the loudest a TV can take, so turn the TV up
further than for other sources.

## Messages while you play

Nextbox and the Pi say what they did, or why they did nothing. Most messages need nothing from you.

### Playing and recording

| Message | What it means, and what to do |
|:--------------------|:------------------------------------------|
| `RECORDING` | a take has started: play |
| `REC OFF` | `ENTER` stopped recording; the song plays on |
| `STOP THE SONG FIRST` | in song mode, while the song plays, these wait: REC, the step keys of STEPS, and the grid keys of DRUMS and its HIT and LEVEL dials. Stop the song with `SPACE` first |
| `LOOP 2 BARS 92 BPM` | a free take closed and made a loop of 1, 2 or 4 bars (`LOOP 1 BAR ...`) at that tempo |
| `TAKE DROPPED` | `SPACE` dropped the free take, or the take is too short or too uneven to make a loop: play again |
| `UNDO`, `REDO` | `EDIT` or `C+EDIT` took back, or brought back, the last change of a track |
| `NOTHING TO UNDO`, `NOTHING TO REDO` | there is nothing to take back or bring back: there is one level of undo |
| `TRACK 2 CLEARED` | `DELETE` held for 2 seconds emptied the track's pattern; `EDIT` brings it back |
| `ERASED` | ERASE took notes out; `EDIT` brings them back |
| `STEPS 32` | ERASE's LENGTH doubled or halved the pattern to that many steps |

While you hold `DELETE`, the line shows a bar that fills, `CLEAR  TRACK 2  KEEP HOLDING  [-------------]`: let go
before it is full and nothing happens ([chapter 6](06-recording.md)).

### Steps, notes and drums

| Message | What it means, and what to do |
|:--------------------|:------------------------------------------|
| `NUDGE, LOCKS, FILL CLEARED` | a tap of `DELETE` in STEPS cleared the held steps' nudge, locks and fill |
| `NO NUDGE, LOCK OR FILL` | the held steps had none to clear |
| `FILL: NORMAL`, `FILL ONLY`, `NO FILL` | the held steps' FILL is set to that: play always, only in a fill, or always but in a fill |
| `NO LOCK LEFT` | the track holds its 24 locks already: clear some first |
| `NOT LOCKABLE` | that value cannot be locked on a step |
| `NOTE DELETED`, `HIT DELETED` | NOTES deleted the note under edit, or DRUMS the hit |
| `COPIED` | COPY put a copy of the note just after it, or of the hit on the next step |
| `NO NOTE`, `NO HIT` | there is no note or hit under edit to move, copy or delete |
| `NO ROOM` | there is no room for the note or hit where the move or copy would put it |
| `END OF PATTERN` | LEN cannot make the note longer: it reaches the end of the pattern |
| `NOTE AHEAD` | LEN cannot make the note longer: another note is in the way |
| `STEP FULL: 4 NOTES` | LEN cannot make the note longer: a step on the way holds four notes already |
| `MONO: SET VOICE POLY` | on a MONO, LEG or UNI track, a key recorded over a held one replaces it (said the first time since nextboxd started), or LEN cannot make the note longer over another note: set VCE to POLY on EDIT's VOICE card |

### The layers

| Message | What it means, and what to do |
|:--------------------|:------------------------------------------|
| `KEY D` | KEY made that note the key of the song |
| `FILL: NEXT BAR` | MIX's BAR: a fill plays through the next bar |
| `FILL BAR OFF` | BAR again before the bar: the fill is cancelled |

### Sections and the song

| Message | What it means, and what to do |
|:--------------------|:------------------------------------------|
| `SAVED A` | the SAVE layer kept the loop in section A |
| `AGAIN: A` | section A holds a loop: press the key again within 3 seconds to replace it |
| `NEXT: B` | section B starts at the next bar |
| `LOADED B` | section B became the loop |
| `EMPTY B` | section B holds no loop: keep one in it first |
| `SONG PLAYS` | the song order is playing, so the section keys wait: stop it first |
| `SAVED SECTION A`, `LOADED SECTION A`, `ERASED SECTION A` | the SECTION card kept the loop in A, made A the loop, or emptied A |
| `EMPTY SECTION A` | the SECTION card's LOAD or ERASE found section A empty |
| `STOP BEFORE LOAD`, `STOP BEFORE SAVE`, `STOP BEFORE ERASE` | the SECTION card's LOAD, SAVE or ERASE: the song plays, so stop it with `SPACE` first |
| `SONG MODE`, `LOOP MODE` | `Z` on the SAVE layer, or `1` on SONG, switched song mode on or off |
| `EMPTY SECTION: REC` | in song mode, the song order names an empty section, so `SPACE` does not start: keep a loop in that section, or change the order on SONG |
| `REC IS ON` | SONG REC runs, so song mode stays off until it ends |
| `PICK A PART` | SONG REC waits for a section: play one with `1` to `4` |
| `REC: NEXT BAR` | SONG REC writes the song order from the next bar |
| `SONG PARTS 5` | SONG REC ended and wrote that many entries |
| `NO SONG` | SONG REC ended before a section played a whole bar: the song order is unchanged |
| `ENTER AGAIN: REPLACE` | on SONG, the entry's section holds a loop: `ENTER` again within 3 seconds replaces it |
| `0 AGAIN: LOAD` | on SONG, `0` again within 3 seconds loads the entry's section into the loop |
| `STOP FIRST` | the song plays, so SONG's keys and its SECTION, BARS and LENGTH dials, and SONG REC while the song order plays, wait: stop it with `SPACE` first |

### Sounds and tools

| Message | What it means, and what to do |
|:--------------------|:------------------------------------------|
| `SAVED U01`, `LOADED U01`, `ERASED U01` | USER kept the sound in slot 1, loaded it, or emptied the slot |
| `EMPTY SLOT` | the USER slot holds no sound |
| `DRUM TRACK: NO SOUND` | the drum track has no sound for USER to keep or load: select a synth track |
| `PATTERN CLEARED` | TOOLS CLRSQ emptied the pattern; `EDIT` brings it back |
| `SOUND INIT` | TOOLS INIT set the sound back to its engine's first sound |
| `NEW LOOP, A-D KEPT` | TOOLS NEW started a new loop; the sections stay |
| `NEW SONG` | NEW SONG started a new, empty song |

### Questions

A value or key that changes much asks first. Press the same key again within the time to do it. Any other key, or
the wait, cancels it.

| Message | Where | Press again |
|:---------------------------|:---------------------|:-----------------------------|
| `AGAIN: SAVE`, `AGAIN: LOAD`, `AGAIN: ERASE` | USER and SECTION cards | `RIGHT`, within 1.5 seconds |
| `AGAIN: CLRSQ`, `AGAIN: INIT`, `AGAIN: NEW` | TOOLS card | `RIGHT`, within 1.5 seconds |
| `AGAIN: COPY`, `AGAIN: DELETE` | NOTES' sheet | `RIGHT` |
| `AGAIN: NEW SONG` | the SAVE layer, `F` with unsaved changes | `F`, within 3 seconds |
| `ENTER AGAIN: LOSE CHANGES` | OPEN, `ENTER` with unsaved changes | `ENTER`, within 3 seconds |
| `DELETE AGAIN: GONE` | OPEN, `DELETE` | `DELETE`, within 3 seconds |
| `ENTER AGAIN: REPLACE` | SAVE AS, a name already used; SONG, a section that holds a loop | `ENTER`, within 3 seconds |

### Files

| Message | What it means, and what to do |
|:--------------------|:------------------------------------------|
| `SAVING`, `SAVED` | in the top right corner of TRACKS and the SAVE layer: a save runs, then is done |
| `STOP FIRST` | a file action works only while the song is stopped and REC is neither armed nor recording: stop the song with `SPACE`, and leave REC READY with `ENTER` |
| `BUSY` | another file action is running, or the demo song is being copied after a start: try again a moment later |
| `NO PI` | Nextbox is not connected to the Pi, which holds the song: see "NO PI: NEXTBOXD NOT RUNNING" above |
| `NO CARD` | the folder `C:/NEXTBOX/SONGS/` cannot be made or read, or the file cannot be written: check the card |
| `CARD FULL` | the card has no room for the song: make room, or save over an old song |
| `SAVE ERROR` | the save failed; the song stays unsaved and the old file unchanged. Try again |
| `BAD FILE` | the song file is damaged or is not a song; your song stays. OPEN marks such a file BAD FILE |
| `LOAD ERROR` | the file could not be read; your song stays. Try again |
| `NEWER FILE` | the song comes from a newer Nextbox: install the newer release to open it |
| `OPEN SONG` | the song you have open cannot be deleted: open another first |
| `NAME?` | the name typed in SAVE AS is empty, or has only spaces and dots: type a name |
| `NO MEMORY` | the Next has no memory for the action, or OPEN for its list: save, switch the Next off and on, and start Nextbox first |

OPEN and SAVE AS also say `READING` while they read the folder, and `NO SONGS` when it holds none.

### The settings file at a start

At every start, Nextbox reads `C:/NEXTBOX/SETTINGS.CFG` and gives it to the Pi. A missing file is no error: Nextbox
starts with the settings of a fresh install. When the file is there but the start says `LOAD ERROR`, `BAD FILE` or
`NEWER FILE`, Nextbox writes no settings in that run, so the file and your own sounds in it stay as they are, and
the next start reads it again:

- `LOAD ERROR`: the card could not be read. Check the card, and start the app again;
- `BAD FILE`: the file is damaged. If it says so at every start, remove or rename `C:/NEXTBOX/SETTINGS.CFG`: the next
  start begins with the settings of a fresh install, without your own sounds;
- `NEWER FILE`: the file comes from a newer Nextbox: run the newer app.

### Screens and keys

| Message | What it means, and what to do |
|:--------------------|:------------------------------------------|
| `NOT YET` | the key has no work in Nextbox: `GRAPH`, and `C+S` on NOTES' PATTERN card |
| `DRUM TRACK` | ENV LFO and SEL ARP have no pages for the drum track: select a synth track first |

## Other surprises

- **A song plays only one loop after you open it.** A song opens in loop mode when its song order is the one a new
  song starts with, or names an empty section. Switch song mode on with `S+O`, then `Z`
  ([chapter 8](08-songs-and-files.md)).
- **A key does nothing.** Some screens take keys for themselves: REC READY waits for a note, `SPACE` or `ENTER`;
  PUNCH and MIX take `1` as a tile. On the drum track the octave keys do nothing. The bottom line of each screen lists
  its keys.
- **HOME or a page screen shows no values.** They come from the Pi: until Nextbox is connected they show their frame,
  and the top line shows the link's text, such as `NO PI: NEXTBOXD NOT RUNNING`.
- **A start opens a new SONG-nnn in place of your song.** When a change reaches a freshly started nextboxd in the
  first moments after Nextbox connects, before Nextbox has sent it your song back from the card, Nextbox keeps the
  Pi's song under a new name (LAST on the FILE card reads NOT SAVED) and never writes over your song's file. Open your song with OPEN: it is as you saved it.
- **A HOME change is gone after a restart.** A start gives the Pi the settings on the card; a change not
  written yet when the app restarts is lost ([chapter 9](09-settings.md)).
- **A chord loses a note.** The Next's keyboard reads up to four keys at once cleanly; a fifth may not play.
- **The changes to a song are gone.** Nextbox saves by itself only once the song is stopped and no key has been
  pressed for the AUTOSAVE time on the FILE card; OFF never saves by itself. Save with `S+O`, then `S`.
- **The keys play the wrong notes.** KEY's KEYS, CHORD and TRANSP change what the keys play
  ([chapter 5](05-playing-live.md)). Set KEYS and CHORD to OFF and TRANSP to 0 for the plain piano.
