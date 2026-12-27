# Contributing to Nextbox

Thank you for looking. Nextbox is a groovebox for the ZX Spectrum Next: the screens run on the Next's Z80, the sound
engine (SLOOP) runs on the Pi Zero accelerator inside the Next. This page is for people who want to change it: what
to install, the routine tasks, the rules the code keeps, and how a change gets in.

Most of the work needs no Next at all: the host tests run the app's portable C and the engine on your computer, and
`make screenshots` draws every screen of the app the way the Next shows it. A KS3 with the Pi is needed only to hear
the sound and to try a change on the real machine.

## Setting up

Install Docker (or OrbStack), git, make, a C compiler and Python 3. On a Mac the Xcode Command Line Tools bring git,
make, `cc` and `python3`. The Next and Pi builds, the lint and the manual run in Docker images, which the first build
fetches. Then:

```sh
git clone --recursive https://github.com/okulik/nextbox
cd nextbox
make help         # every command, grouped
make test lint    # the host tests and the checks: both should pass before you change anything
```

`--recursive` brings SLOOP's source, a git submodule in `firmware/sloop/third_party/`. In a clone without it,
`git submodule update --init` fetches it. The site needs Hugo 0.173.1 (`make site`, `make site-test`).

## Where things are

| Folder | What it holds |
| --- | --- |
| `platform/` | the reusable part (MIT): nextboxd, the Next's libraries, the protocol, the build, the dev tools |
| `firmware/sloop/` | the SLOOP module (GPL-3.0-only): the engine on the Pi (`pi/`), the app's screens (`next/`) |
| `firmware/sloop/third_party/sloop-fm1/` | SLOOP itself, a git submodule: never edited here |
| `docs/manual/` | the player's manual, its screenshots and its diagrams (`make diagrams`) |
| `site/` | the website, built from a release |

[platform/README.md](platform/README.md) and [firmware/sloop/docs/README.md](firmware/sloop/docs/README.md) describe
the two halves in full.

## Routine tasks

**Changing the app's screens or keys** (`firmware/sloop/next/`):

1. Write or change the host test first: `firmware/sloop/next/tests/test_<name>.c` (the table `SN_TESTS` in
   `firmware/sloop/next/app.mk` lists them).
2. `make fm1-next-test` runs them; `make nextbox` builds `build/next/nextbox.nex` with z88dk and checks the memory
   budget (`mapcheck`: each bank and the resident area have a limit, and the build fails past it).
3. `make screenshots` redraws the manual's images from the app's own code. Look at the ones that changed: they are
   what the Next will show. Commit them with the change; CI fails when an image is stale (`make screenshots-check`).
4. If the player sees the change, update the manual (`docs/manual/`) in the same commit. The diagrams of its synthesis
   basics (`images/syn-*.svg`) are drawn by `firmware/sloop/tools/diagrams.py`: change it, run `make diagrams` and
   commit both; `make py-test` fails when a diagram is stale.

**Changing the sound engine side** (`firmware/sloop/pi/`, `platform/pi/`): `make fm1-test` and `make test` run the
engine and nextboxd on the host; `make pi` cross-builds nextboxd for the Pi. The golden check
(`make fm1-golden-song`, not part of `make test`) renders SLOOP's reference sounds with the engine as built here and
compares them with SLOOP's own, so a change that alters the sound shows there.

**Changing the platform** (`platform/`): `make check-standalone` tests and lints the platform on its own, without
the module. The platform never names the module: `make lint` checks it.

**Changing the manual:** edit `docs/manual/*.md`; `make manual` writes the PDF and HTML into `dist/`, and
`make site-serve` shows it as the website does at `http://127.0.0.1:1313/`.

**Changing the website:** `site/` (Hugo); `make site-test` builds it with a stand-in release and runs its checks.

**Before you open a pull request**, run what CI runs:

```sh
make test lint screenshots-check site-test
```

## Trying it on a Next

You need a KS3 (or another Next with the Pi accelerator) running AlpineNext, and a USB cable from your computer to
the Next's port labelled **USB**. That cable carries the network link to the Pi, and **its 5 V pin must be taped**:
see [platform/docs/pi-access.md](platform/docs/pi-access.md#the-link), which sets up the link, before you plug it in.
Then [platform/docs/devloop.md](platform/docs/devloop.md) has the loop: build, copy and start nextboxd on the Pi
(`make run-pi`), start the app through the dev launcher (`make run-next APP=nextbox`), and the checks that run on the
hardware (`make smoke`, `make latency`).

To try a whole release as a player would, `make release` writes `dist/nextbox-installer.nex`: copy it to the Next's
card and start it from the Browser.

## Running without a Next

CSpect runs the app on a Mac, and nextboxd runs next to it on the Mac; the sound plays through the Mac's default
output. Use it for a quick look at the screens and the keys. It is not the Next: the timing, the Next's own AY
sound, the installer and the release path are checked on a Next.

You need, once:

1. Mono: `brew install mono`.
2. CSpect 4.5.1 from <https://mdf200.itch.io/cspect> ("name your own price"). Download it by hand and unpack it
   into a folder, for example `.tmp/CSpect/`. CSpect may not be redistributed, so nothing here downloads it.
3. `make emu-setup CSPECT=.tmp/CSpect`. It downloads the System/Next emulator card (about 70 MB, kept in
   `~/.cache/nextbox-emu`, `EMU_CACHE=` changes the folder), puts its two ROMs next to CSpect.exe and prepares the
   card in `build/emu`: the Welcome program steps aside and an autoexec loads the app. A second run says there is
   nothing to do. Without `CSPECT=`, the first `.tmp/CSpect*/` that holds `CSpect.exe` is used.

Then `make emu APP=nextbox` builds the app and the macOS nextboxd (`make emu-daemon` alone builds the daemon), puts
the app on the card, starts CSpect and, once CSpect's DeZog port answers, nextboxd. `EMU_ARGS="..."` adds options
for nextboxd. Ctrl+C stops both; if `make emu` itself is killed, a watchdog stops both.

What works: the app starts, the link to nextboxd attaches and the sound plays from the Mac. What does not, or is
not known:

- The installer and the release path. A release build never has the emulator mode (below); try those on a Next.
- Timing. CSpect's speed and interrupts are not the Next's.
- Song files: whether they load and play in CSpect is not known.
- The Next's own AY sound is off.
- DeZog and nextboxd do not share CSpect's DeZog port: it takes one client. To use DeZog, run CSpect without
  nextboxd (the command line is in [platform/docs/devloop.md](platform/docs/devloop.md#in-cspect)). When nextboxd
  connects, it turns interrupts on again, which loses the app's interrupt state at that moment.

The emulator mode exists only in dev builds: `NB_EMU` is on unless `NB_EMU=0`, a release is built with it off, and
the mode acts only when NextReg 0x00 reads 0x08 (CSpect), never on a Next.

## The rules the code keeps

`make lint` checks most of these; the others come up in review.

- **The boundary.** `platform/` never names `firmware/`, SLOOP or songs. Module code may use the platform.
- **SLOOP is upstream.** The submodule is never edited here; a fix to SLOOP goes to
  [isod89/sloop-fm1](https://github.com/isod89/sloop-fm1).
- **Lines** are at most 120 characters, in code and docs.
- **The Next's C** (z88dk, `firmware/sloop/next/`, `platform/next/`): no apostrophes anywhere in a source, comments
  included (z88dk's pragma pre-pass chokes on them); no division or modulo by a non-power of two in banked code (the
  library routine would land in the resident area); new code goes into a bank, as the resident area has only a few
  hundred bytes free. [firmware/sloop/docs/next-memory.md](firmware/sloop/docs/next-memory.md) maps the memory.
- **Tests first.** A change in behaviour comes with the test that shows it, and the test fails without the change.
- **Docs** say what is, in the present tense, not what changed or when: the history is git's.
- **Names.** Nothing a player sees is named after SLOOP (the app, its files, its screens); SLOOP is credited in the
  manual, the licences and ABOUT.
- **Licences.** Each new source file (C, assembly, Python, shell, makefiles, workflows) starts with its SPDX line:
  `MIT` under `platform/`, `GPL-3.0-only` elsewhere.
  [LICENSING.md](LICENSING.md) has the reasons.

## Commits and pull requests

- One commit for one change, with its tests, its docs and its screenshots.
- A change a player notices adds a line under `## Unreleased` in [CHANGELOG.md](CHANGELOG.md): what is new or
  different, in the manual's words. The site's What's new page and each release's notes come from it.
- A commit message is one line: the area, a colon, and what is true after it, for example
  `install: the tape sound on the AY, the leader tone and the data with their stripes`.
- Open the pull request against `main`. CI runs the host tests and the screenshot check, the lint, the platform on
  its own, the Next build, the site and the release package; all of them must pass.
- Say in the pull request what you tried on the hardware, if anything. A change that cannot be checked without a Next
  is welcome; the maintainer tries it on a KS3 before it is released.

By contributing you agree that your change is licensed like the folder it is in: MIT under `platform/`,
GPL-3.0-only elsewhere.

## Releases

Releases are made by the maintainer: the steps are in [README.md](README.md#developing) and in full in
[platform/docs/devloop.md](platform/docs/devloop.md#making-a-release).
