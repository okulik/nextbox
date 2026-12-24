# The development loop

How to build, run and debug nextbox (and a firmware module on it) on the KS3 from the Mac. The Z80 app runs on the
Next. `nextboxd` runs on the Pi Zero inside it and talks to the Next over the SPI debug link. The Mac reaches the Pi over USB (`ssh nextpi`); see
[pi-access.md](pi-access.md) for the link itself.

## Commands

`make` (or `make help`) prints this list, in colour on a terminal (`NO_COLOR=1` gives plain text). `make` runs
`NB_JOBS` jobs at once, the CPU count by default; `NB_JOBS=1 make test` gives serial output.

| Command | What it does |
|---|---|
| `make pi` | Cross-builds nextboxd for the Pi in Docker: clang for the build machine's own architecture against an armv6 sysroot, no QEMU. `build/pi/nextboxd-<variant>` and its stripped copy. |
| `make next` | Builds every Next app (z88dk in Docker) in `build/next/`. A module's app has its own target (the module's README). |
| `make clean` | Removes `build/`. `dist/` and `dist-test/` are removed by hand. |
| `make lint` | ruff, cppcheck, shellcheck, SPDX, the boundary between platform and modules, JSONC, the docs (`lint-docs`), the relative links and images of the files a module names (`lint-links`) and the GitHub Actions (`lint-gha`). |
| `make check-standalone` | Tests and lints the platform alone (`make test lint`), copied to a temporary directory without the modules. |
| `make test` | All host tests on the Mac: the modules' engines and nextboxd units (C), the Next's event ring (C), the Python tools. No hardware. |
| `make run-pi` | Cross-builds nextboxd in Docker (`build/pi/nextboxd-<variant>`, the variant being the engine names: `nextboxd-testeng` on the platform alone, `nextboxd-fm1` at the repo root), sets the Pi's clock from the Mac (the Pi has no real-time clock), copies nextboxd and `platform/tools/nxdev` to the Pi, restarts the service and follows its log. `FOLLOW=0` skips the log. It first stops a release's nextboxd, if one runs (one nextboxd per Pi); the installed release stays on the Pi's card. |
| `make run-next APP=spike` | Builds the app (z88dk in Docker), copies it to the Pi, and `nxdev push` loads and starts it through the resident launcher. It prints the elapsed time: 3–6 s. `APP=hello` is the minimal app; at the repo root `APP=nextbox` is the module's app (`make ghostcheck APP=nextbox` copies its map to `/opt/nextbox/nextbox.map`). |
| `make pi-gdbserver-install` | One-time: installs gdbserver on the Pi and the sysroot for gdb on the Mac ([pi-access.md](pi-access.md)). |
| `make smoke` | End-to-end check. Needs the spike app running and nextboxd attached. Plays a short four-track loop (lead, bass, chords, drums on tracks 0–3; about 7 s, 216 note events) into the event ring from the Pi, then checks `events +216`, `xruns=0`, `ev_dropped=0`. Prints `smoke OK` or the failing counter. **Don't play keys while it runs**: only the Z80 writes the ring head normally. |
| `make tune FILE=song.mid` | Plays a Standard MIDI File on the app's four tracks through the event ring: the drum channel (10) to track 3, the three busiest other channels to tracks 0–2, or `TUNE_ARGS="--map 1:0,2:1,10:3"`. More options (`--transpose`, `--speed`, `--start`, `--length`): `python3 platform/tools/tune.py --help`; `--list` shows the channels without a Pi. Ctrl-C stops and lets every note go. **Don't play keys while it runs.** |
| `make latency` | The key-to-sound figures nextboxd keeps (`k2s_us_max`, `k2s_us_avg`), read for `SECONDS` (120) while someone plays notes on the Next. |
| `make kbdcheck` | The result of the `kbdtest` app (`make run-next APP=kbdtest`): `kbdtest OK n/n` or the first failing case. |
| `make ghostcheck APP=<app>` | Which keys the keyboard reports as ghosts for a list of key combinations; `<app>` runs on the Next. `GHOST_ARGS="--combos 9+1+2,0+Q"` or `--dump`. |
| `make debug-pi ARGS="--demo"` | gdb on the Mac, gdbserver on the Pi through an ssh pipe. `BREAK=` makes it non-interactive: `make debug-pi BREAK=core_render ARGS="--demo --device null --seconds 3"` prints the stop, a backtrace and the source. It stops the service first. |
| `make dzrp` | Starts the DeZog bridge on the Pi and an ssh tunnel to 127.0.0.1:11000. Then, in VSCodium: Run and Debug → **"KS3 (DZRP)"** → F5. Ctrl-C stops the bridge, which restores breakpoint bytes and resumes the CPU. `make run-next` refuses while the bridge runs. Details are in the DZRP spike notes of the repo this platform lives in. |
| `ssh nextpi python3 /opt/nextbox/nxdev/nxdev.py stats` | nextboxd's counters: `blocks xruns events ev_dropped render_ns_* period_ns_* poll_us_max spi_us_max key_to_dac_us_max link_errors attached page bad cmds state_writes`. They count from nextboxd's start, so restart the service to zero them; `bad` (bad events and commands), `cmds` and `state_writes` count from the latest attach. |
| `nxdev status` / `nxdev reset` | The debug link's version and CPU state / a SYSTEM soft reset of the Next (then see "After a soft reset"). Run them as `ssh nextpi python3 /opt/nextbox/nxdev/nxdev.py <cmd>`. |
| `make welcome` | Gets the Next past the NextZXOS Welcome screen to the launcher (see below). `RESET=1` soft-resets first. |
| `make install-launcher` | Puts `nbdev.nex` and `hello.nex` on the card in `C:/DEV` through AlpineNext's `.spiserve`. Only needed when the launcher changes. |
| `make sd-put FILE=<path> DEST=C:/<folder>/<name>` | Puts one file on the Next's card through `.spiserve` (run it on the Next first), reads it back and compares. `QUIT=0` leaves `.spiserve` running for another file. Example: `make sd-put FILE=dist/nextbox-installer.nex DEST=C:/DEV/nextbox-installer.nex`, which a pushed app built with `LAUNCH_DEVFILE=C:/DEV/nextbox-installer.nex` takes as its own file (a test of the install). |
| `make emu-setup CSPECT=<folder>` | Prepares the emulator once: the System/Next emulator card (downloaded to `EMU_CACHE`, `~/.cache/nextbox-emu` by default) unpacked into `build/emu`, its ROMs copied next to CSpect.exe, the Welcome program stepped aside and an autoexec that loads the app. `<folder>` holds your own copy of CSpect (`CSpect.exe`); without `CSPECT=`, the first `.tmp/CSpect*/` that has one. Needs Mono (`brew install mono`). A run with nothing to do says so. |
| `make emu APP=<app>` | Builds the app (a dev build) and the macOS nextboxd, puts the app on the card, starts CSpect and, once its DeZog port listens, nextboxd with `--link dzrp`. `EMU_ARGS` adds nextboxd options; `EMU_CSPECT_ARGS` changes CSpect's command line. `EMU_PORT` (11000) is the port `make emu` waits for and nextboxd dials; it does not move CSpect's plugin, which must already listen on that port. Ctrl+C stops both; a watchdog stops both if `make emu` is killed. See "In CSpect". |
| `make emu-daemon` | Builds nextboxd for the Mac (`build/host/nextboxd-<variant>-emu`, Core Audio output through `--device default`). macOS only. |
| `make release` | Writes the release in `dist/`: the installer `<name>.nex`, its `.sha256`, `nextbox-<version>-source.tar.gz` and `SUPPORTED.md` (see "Making a release"), then verifies the installer and its `.sha256`; `make release-broken` makes `dist-test/<name>-broken.nex`, whose nextboxd arrives damaged on the Pi (the failure screen). A module may also name goals whose outputs the release puts in `dist/` after the installer (`NB_RELEASE_EXTRA`), and files that the install copies into a folder on the Next's card if they are missing (`NB_RELEASE_FILES`, verified in the installer). It may also run extra checks at the end of both (`NB_RELEASE_CHECKS`), and these name-check every file left in `dist/`: clean `dist/` by hand first. |

**nextboxd's mode** comes from `NEXTBOXD_ARGS` in `/etc/conf.d/nextboxd` on the Pi:
- empty: attach mode, waiting for a Next app's mailbox. This is the normal setting;
- `--demo`: plays the engine's demo load with no Next app;
- `--preset ANALOG:17`: attach mode, with that sound on track 0.

The audio defaults are 4 periods x 64 frames and the device `auto`: a USB sound card when one is present, else
`hw:0`, the I2S. nextboxd is **not** in a runlevel: start and stop it by hand.

```sh
ssh nextpi 'printf "NEXTBOXD_ARGS=\n" > /etc/conf.d/nextboxd; rc-service nextboxd start'
ssh nextpi 'rc-service nextboxd stop; tail /var/log/nextboxd.log'
```

## A session

1. Plug the USB cable into the Mac and the Next's "USB" port, **then** power on the Next. The autoexec counts down
   3 s and starts the launcher ("nextbox dev launcher", dev page 222).
2. `make run-pi FOLLOW=0` (when nextboxd changed), then `make run-next APP=spike`.
3. Start nextboxd (above). The log shows `attached page=221` and `nxdev stats` shows `attached=1`. Then `make smoke`.
4. Edit, `make test`, and repeat steps 2–3. Use DeZog for the Z80 and gdb for nextboxd.
5. At the end: stop nextboxd and leave `NEXTBOXD_ARGS` empty. Leave the app running, or press BREAK (Caps Shift + Space):
   the app soft-resets the Next, and `make welcome` brings the launcher back.

## Rules

- **The cable rule:** plug the USB cable in before powering on the Next. Never unplug or replug it while the Next
  runs: a hot replug panics the Pi's kernel. The crash logs are in `/var/log/pstore`.
- **Keep the Mac awake and on power, with the lid open,** for soaks and hardware sessions. On battery with the lid
  closed the Mac sleeps (`caffeinate` cannot stop that), and the USB link drops.
- **The SPI clock stays at 2 MHz.** At 4 or 8 MHz every read is corrupt on this KS3, and nothing notices: the link
  has no integrity check.
- **Audio from the Pi** goes into the Next's mixer, so it reaches the 3.5 mm jack, the internal speaker and HDMI,
  as the Next's own sound does: see "The sound path" below. A USB sound card on the Pi plays instead, at the full
  16 bits, through the card's own output, with DEV MODE OFF (HOME, SYSTEM tab), as a stock Pi has it. The Mac
  link needs DEV MODE ON, which turns USB audio off: the row switches and reboots the Pi (pi-access.md), so switch
  it ON before `ssh nextpi` or `make run-pi`.
- Don't change `/opt/nextpi`, `/boot`, sshd or the Pi's packages without agreeing it first with whoever looks after the Pi.

## The sound path

None of the sound comes from the Next's own sound chips: the AY/Turbosound chips, the beeper and the 8-bit sample
DACs stay silent, and the Z80 runs only the screens and the keys. The engines render on the Pi.

**Why the Next has this path.** The Pi Zero has no analogue audio output of its own. The Next wires the Pi's digital
audio interface (I2S, which the Pi calls PCM) to the FPGA, and the FPGA core gives it two routes (Next register 0xA2,
"PI I2S Audio Control", in the core's `nextreg.txt`):
- **Into the mixer**, next to the Next's own sound chips. That makes the Pi a sound card for the Next. The Pi's stock
  OS uses this route: AlpineNext ships players for MOD, MP3, SID, SNDH, VGM and MIDI files (`nextpi-play_mod`,
  `_mp3`, `_sid` and so on in `/opt/nextpi/bin`).
- **Into the tape input.** Bit 0 of register 0xA2 sends the Pi's audio to the EAR bit of port 0xFE, the bit the ROM's
  tape loader reads. The Pi can then play a tape file as a real cassette signal, and the Next loads it as it would
  from a tape recorder ([The MagPi on the Next and the
  Pi](https://magazine.raspberrypi.com/articles/zx-spectrum-next-raspberry-pi-project-showcase)). Because the
  program's own loader runs, tapes with turbo or custom loaders, which the Next's quick tape-file loading cannot
  handle, still load.

**nextbox uses the first route:** a software synthesiser on the Pi, with the Next as its keyboard, screen and sound
card. The steps below are read from the Next's FPGA core,
[ZX_Spectrum_Next_FPGA](https://gitlab.com/SpectrumNext/ZX_Spectrum_Next_FPGA), `cores/zxnext/src`:

1. **On the Pi.**
   - nextboxd runs the engines on a real-time audio thread. Every 1.45 ms it renders a period of 64 frames as 16-bit
     stereo at 44.1 kHz.
   - It writes each period to ALSA's device `auto` (the default; `--device` names one explicitly): the first USB
     sound card when one is present, else `hw:0`, the Pi's I2S interface. The device is opened for nextboxd
     alone, so the stock players and nextboxd cannot play at the same time.
   - The buffer is 4 periods (5.8 ms) long. This is the main part of the time from a key to its sound.
2. **The I2S wires.** The Pi sends the samples digitally, and it drives the I2S clocks: the core's register 0xA2
   fixes the FPGA as the clocked side, and the core's own clock setting (register 0xA3) is commented out. So the
   Pi's 44.1 kHz sets the sample rate.
3. **Turning the route on.** The Next app writes **0xD2** to register 0xA2 when it publishes its mailbox
   (`PI_I2S_ROUTE` in `platform/next/common/nextreg.h`):
   - bits 7–6 = 11: stereo;
   - bit 4 = 1: data from the Pi;
   - bit 1 = 1: required by the core;
   - bits 3–2 = 00: neither side muted;
   - bit 0 = 0: not into the tape input, so the sound never reaches the EAR bit.
4. **The FPGA mixer.**
   - The core keeps the **top 10 bits** of each Pi sample (`audio/i2s.vhd`).
   - Its mixer (`audio/audio_mixer.vhd`, at 28 MHz) adds the Pi to the Next's other sources: the AY/Turbosound
     chips, the 8-bit DACs, the beeper and the EAR/MIC sound. The app leaves those silent.
   - The mix is an unsigned 13-bit value, 0–8191. The Pi's share of it is 0–1023.
5. **The 3.5 mm jack and the internal speaker.**
   - A first-order delta-sigma DAC inside the FPGA (`audio/dac.vhd`, after Xilinx XAPP154), clocked at 28 MHz,
     turns the low 12 bits of the mix into a 1-bit stream on one pin per channel.
   - An RC low-pass filter on the board makes it analogue. There is no separate DAC chip in this path.
6. **HDMI.** The HDMI encoder (`video/hdmi/hdmidataencoder.v`, wired up in `zxnext_top_issue5.vhd`) sends the same
   mix to the TV as 16-bit digital PCM at 48 kHz, and the TV does the conversion. The 10-bit limit applies here too,
   and 48 kHz is only the rate of the HDMI stream, not a better copy of the Pi's sound:
   - **No real rate conversion.** At each 48 kHz tick the encoder takes whatever value the mixer holds at that
     moment; its averaging code is commented out. The Pi's samples change 44,100 times a second, so about one HDMI
     sample in twelve repeats the one before. This sample-and-hold step adds a little distortion at high
     frequencies.
   - **Quiet, with an offset.** The 13-bit mix goes into the 16-bit word as `'0' & mix & "00"`, so it is always
     positive: a constant DC offset, which carries no sound. The Pi's 0–1023 then peaks about 24 dB below HDMI's
     full scale.

So the sound reaches the jack and HDMI at about 10 bits of resolution (roughly 60 dB of dynamic range), not the
16 bits nextboxd renders. That is a limit of the Next's Pi audio input, not of the engines.

**A USB sound card bypasses all of it.** When ALSA sees a USB audio card (its driver, `snd-usb-audio` for the
usual cards, is loaded by nextboxd at start when a device sits on the port), `auto` opens that card instead of `hw:0`, and the sound leaves the Pi through the card's own
output at the full 16 bits nextboxd renders: the FPGA, its 10-bit truncation and its DAC are out of the path, and
so are the Next's jack, speaker and HDMI. The card is found by its driver's name, so it can be any card number. A
card that will not open at 44.1 kHz 16-bit stereo is skipped with a warning in nextboxd's log and the I2S is used;
`--device plughw:N` names a card explicitly, with ALSA's conversion. The Pi Zero has one USB port: a stock Pi runs
it as a host, so a card just plugs in, while the dev Pi runs it as the Ethernet gadget to the Mac, so there the card
and the Mac link are never attached at the same time: see [pi-access.md](pi-access.md) for the port's role.

## In CSpect

CSpect runs the app and nextboxd runs on the Mac, with no Next and no Pi (CONTRIBUTING.md has the setup). nextboxd
reaches the app's memory through CSpect's DeZog plugin, which speaks DZRP on 127.0.0.1:11000 (CSpect 4.5.1; Mono
runs it on a Mac). The options of the macOS nextboxd that `make emu` starts:

| Option | Meaning |
|---|---|
| `--link dzrp` | The link is DZRP to CSpect, not the SPI bus. |
| `--dzrp HOST:PORT` | Where the plugin listens, `127.0.0.1:11000` by default. |
| `--spilock PATH` | The lock file that serialises the link; `make emu` puts it in `build/emu`. |
| `--device default` | The output goes to the Mac's default device (Core Audio), the default on a Mac; `null` for none. Whatever `--period`, the queue holds at least 2048 frames (about 43 ms). |

The plugin takes **one client** and pauses the CPU when it connects and again when it disconnects, so every attach
and detach of nextboxd stops the app for a moment. The plugin leaves interrupts off after connecting, so nextboxd
turns them on again at every connect: the app's earlier interrupt state is lost, and a connect that lands inside one
of the app's interrupt-off sections enables them early. DeZog is a client of the same port: to debug with DeZog, run
CSpect alone, for example `card=$PWD/build/emu/cspect-next-1gb.img; cd <CSpect folder> && mono CSpect.exe -w2
-zxnext -nextrom -esc -mmc=$card` (run from the repository root), and stop nextboxd before DeZog connects.

Two CSpect behaviours (4.5.1) are why a dev build has an emulator mode (`NB_EMU`, on unless `NB_EMU=0`, never in a
release). It acts only when NextReg 0x00 reads 0x08, which is CSpect; a Next reads other values (a KS3 reads 0x0A),
so on a Next a dev build behaves as before.

- **The NextZXOS IDE_BANK call does not return.** The app asks NextZXOS for its RAM pages with IDE_BANK (`RST $08`,
  `M_P3DOS`, DE = 0x01BD). In CSpect the call never returns: the CPU fetches ROM 1 while NextReg 0x8E says ROM 0
  (the bytes at 0x034E-0x0356 as the CPU sees them are `36 0d 76 34 0c a1 36 00 29`, ROM 1's) and stops on a HALT at
  0x0350 with interrupts off. In the emulator mode the app takes fixed pages from 120 up and never calls it.
  A small program that only calls IDE_BANK returns pages; what makes the app's call stop is not found.
- **CTC channel 0 interrupts stop** after about 0.6 s (enabling the channel after programming it does not help).
  The count was read through a DZRP connection, which leaves interrupts off, so the stop may be an effect of that
  connection.
  In the emulator mode the 50 Hz frame interrupt drives the app's tick, counting 20 per frame instead of 1 per
  millisecond of the CTC.

To tell CSpect from a Next when the app seems to hang, read NextReg 0x00 over DZRP: 0x08 is CSpect.

## Making a release

The release of a module is one installer, `dist/<name>.nex` (the platform's README, "Releases"). The version comes
from `git describe --tags --always --dirty`, so a tag names it; untagged, it is a commit hash, which the installer
cannot order against another version (it asks before it replaces one). `git describe` takes the nearest tag of
any name: a tag that is not `vX.Y.Z` (say `test1`) becomes the base (`test1-3-gabc1234`), which does not parse as a
version either, so installs over or under that build ask too. Tag releases `vX.Y.Z` only.

1. A module whose release carries documents that show the version (screenshots, say) sets that version before the tag,
   and its README gives the steps. A module may make `make release` fail, with `RELEASE_TAG` set (the release workflow
   sets it), when that version is not the one it builds (a goal the module makes a prerequisite of `release`, so it
   fails before the build).
2. Commit everything. `make release` refuses a dirty tree (`ALLOW_DIRTY=1` makes a test build from one).
3. `make test lint`, then `make release`, which verifies what it writes. A test build with a version that orders:
   `make release VERSION=v0.5.98`, with the broken copy as well: `make release release-broken VERSION=v0.5.98` (the
   same `VERSION=` for both targets); `DIST=<absolute path>` writes it elsewhere than `dist/`.
4. Try it on the Next: `make sd-put FILE=dist/<name>.nex DEST=C:/DOWNLOAD/<name>.nex` (at the repo root
   `FILE=dist/nextbox-installer.nex DEST=C:/DOWNLOAD/nextbox-installer.nex`), then start it from the Browser.
5. Push the branch first (`git push origin <branch>`) and wait for CI: its `package` job must be green before you
   tag that commit.
6. Tag and push the tag: `git tag -a v0.6.0 -m v0.6.0`, then `git push origin v0.6.0`. A lightweight tag gives the
   same version, but an annotated one records who tagged and when.
7. `.github/workflows/release.yml` runs on the tag (one run per tag at a time): `make test` first, then it builds
   with `RELEASE_TAG` set (it refuses a version that is not the tag), checks the file, and makes a **draft** GitHub
   release with the files of `dist/` (the installer, the manual's PDF and HTML, the source archive) and, as its
   notes, the tag's section of `CHANGELOG.md` (`tools/changelog.py notes`) followed by `SUPPORTED.md`. With
   `RELEASE_TAG` set, `make release` refuses a repo whose `CHANGELOG.md` (`NB_CHANGELOG`) does not have the tag as
   its newest section, dated, with nothing left under `## Unreleased` (`tools/changelog.py check`). Read the draft
   (`gh release view vX.Y.Z`), then publish it with `make release-publish TAG=vX.Y.Z` (`tools/release_publish.py`).
   It publishes the draft and makes it the latest release only when the tag is here and on origin on the same
   commit, that commit is on `origin/main`, the release workflow's newest run on it succeeded, and the draft
   carries the installer, its `.sha256`, the source archive, `SUPPORTED.md` and the module's
   `NB_RELEASE_PUBLISH_ASSETS`; otherwise it says which does not hold and stops. A release published already is
   nothing to do. With `NB_RELEASE_PUBLISH_WATCH` (the root's: `pages.yml`) it then follows the run that the
   publish starts. At the repo root, publishing also deploys the site
   (the README's "Making a release").

CI's `package` job builds and checks the release on every push and keeps `dist/` as an artifact.

## The workstation

- **VSCodium** (CLI `codium`) with **DeZog 3.7.0** from the GitHub release `.vsix` (DeZog is not on Open VSX). The
  "KS3 (DZRP)" entry in `.vscode/launch.json` uses `remoteType` `"cspect"`, because DeZog 3.7's `zxnext` remote is
  serial-only. It connects to 127.0.0.1:11000, the `make dzrp` tunnel. It loads `build/next/hello.*`: for another app
  change the three paths.
- **`C:/NEXTZXOS/AUTOEXEC.BAS`** shows a 3 s countdown (any key skips it), then runs `.nexload /dev/nbdev.nex` (line 40). It
  must be saved with `SAVE "c:/nextzxos/autoexec.bas" LINE 10`. The path has no drive letter because `:` splits
  BASIC statements. To change it in NextBASIC: `NEW`, then `MERGE "c:/nextzxos/autoexec.bas"` (LOAD would run it),
  `LIST`, then retype the whole line with its number (the cursor cannot move up into the listing there), `LIST` to
  check, and save as above.
- **The Pi's dev files:** `/opt/nextbox/{nextboxd,nxdev,smoke.py}`, `/etc/init.d/nextboxd`, `/etc/conf.d/nextboxd`
  (`NEXTBOXD_ARGS`), `/var/log/nextboxd.log`, `/run/nextboxd.sock`. On the Next's card, AUTOEXEC.BAS loads
  `C:/DEV/nbdev.nex`. Without `--preset`, track 0 plays the engine's start-up sound, which may be close to silent: use
  a preset to listen.
- **The Pi's build image** (`platform/docker/pi-cross.Dockerfile`, tag `make -s pi-image-tag`, the Dockerfile's
  hash): clang for the build machine's own arch with Alpine 3.23's armhf sysroot (musl, ALSA, fortify-headers), no
  QEMU. Its base is the `alpine:3.23` digest that `PI_RUN` (`platform/mk/defs.mk`) runs the armv6 builds in, and the
  image build fails when the sysroot's musl (from the moving v3.23/main repo) is not that image's. Then
  `docker buildx imagetools inspect alpine:3.23` gives the new digest; it goes in the Dockerfile's `FROM` line and in
  `PI_ALPINE` in `platform/mk/defs.mk`. If `alpine:3.23` still carries the old musl, its rebuild is due: wait for it.
- **ZEsarUX** (`/Applications/zesarux.app`) runs only with its macOS quarantine flag cleared
  (`xattr -dr com.apple.quarantine /Applications/zesarux.app`). The ZRCP spike notes of the repo this platform lives
  in have the details.

## Recovery

**After a soft reset** (`nxdev reset`, BREAK in an app, a crash), the Next stops at the NextZXOS **Welcome** screen
("SPACE = Start"), so the autoexec does not run. Run `make welcome`, or `make welcome RESET=1` to reset first.

What it does from the Pi:
1. pauses the CPU;
2. sets LAST_K (0x5C08) = 0x20 (SPACE) and FLAGS (0x5C3B) |= 0x20, in bank 5, which the CPU sees in BRAM: pidbg
   `mem_write(10, …)`;
3. resumes, then waits for the launcher.

Never press D at the Welcome screen.

The launcher counts as up only when NR 0x7F names a page that starts with `NBDV` **and** has state 0. NR 0x7F and
the old dev page both survive a soft reset, so the magic alone can be stale. `RESET=1` marks the old page stale
before resetting. Without it, a launcher that was idle when the Next reset can look up already.

**`make run-next` says "launcher not running" or "not ready":**
- Check `nxdev status`, then the screen.
- If an app is running, press BREAK, then `make welcome`.
- "CPU left paused" means a push failed half-way: `nxdev reset`, then `make welcome`.

**nextboxd does not attach:**
- A release's nextboxd may be running (started by an installed app): `ssh nextpi 'ps -o pid,args | grep [n]extboxd'`.
  The dev service then refuses to start (`/run/nextboxd.lock`); `make run-pi` stops the release's daemon first.
- Read `/var/log/nextboxd.log`.
- "player lock busy": another program holds `/run/nextpi-player.lock`.
- No `attached` line: the app is not publishing a mailbox. Check that NR 0x7F names a page with `NBNX`.
- `link_errors` above 0: look at the SPI clock.

**The DeZog bridge is still running:** `ssh nextpi "pkill -HUP -f '[n]xdev.py dzrp'"` (quoted exactly like this).

**The USB link wedges** (`ssh nextpi` times out, ping fails):
- Type `reboot` in `.term` on the Next. The Pi is back in about 2 minutes.
- Never replug the cable.
- The Pi's keep-alive, `/etc/local.d/usb0-keepalive.start`, pings the Mac every 2 s so the link doesn't idle.
- The likely cause is macOS suspending the idle USB device, which the Pi's dwc2 driver fails to resume. Not proven.
- More steps: [pi-access.md](pi-access.md).

**The Pi rebooted by itself:** read `/var/log/pstore/` for a kernel panic. It is usually a cable touched while the
Next was on.
