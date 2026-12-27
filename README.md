# nextbox

<img src="docs/images/nextbox-hero.jpg" alt="Nextbox: the logo and title, a ZX Spectrum Next, and the TRACKS screen playing House One" width="800">

Nextbox turns a ZX Spectrum Next into a groovebox: three synth tracks and a drum track, a step sequencer, and
effects you play live, on the Next's keyboard and screen. A Raspberry Pi Zero inside the Next makes all of the sound;
the Next supplies the keyboard and the screens, and the two talk over SPI. The sound is SLOOP 2.8.5, the open
firmware of the M-VAVE FM-1 synth, ported to the Next: its engines, effects and sequencer run on the Pi.

## What you need

**Nextbox does not work on a Next without the Raspberry Pi Zero accelerator.** The Pi is an optional extra of the
Next, so not every Next has one. The Z80 cannot synthesise the sound, so on a Next without the Pi the app waits for
the Pi for two minutes, says `THE PI DOES NOT ANSWER`, and makes no sound.

What it is built and tested on:

| Part | Tested with |
|---|---|
| The Next | KS3 (board issue 5), System/Next 26.11a: NextZXOS 2.10a, core 3.03.03. The core must have the Pi SPI link ("Pi debug control"); Next boards without it are not supported. |
| The Pi | Raspberry Pi Zero Rev 1.3 (the plain Zero; a Zero W has the same processor), running AlpineNext 0.5.9 or newer |
| Pi clock | 1 GHz (`arm_freq=1000` in `/boot/usercfg.txt`): SLOOP's heaviest mix needs it |

[SUPPORTED.md](SUPPORTED.md) lists the exact setup, and the manual's
[What Nextbox is](docs/manual/01-what-is-nextbox.md) says how to check AlpineNext's version and set the Pi's clock.

## Install

1. **Download** `nextbox-installer.nex` and `nextbox-installer.nex.sha256` from the
   [releases page](https://github.com/okulik/nextbox/releases), and check the download: on a Mac
   `shasum -a 256 -c nextbox-installer.nex.sha256`, on Linux `sha256sum -c nextbox-installer.nex.sha256`. Both print
   `nextbox-installer.nex: OK`.
2. **Copy** `nextbox-installer.nex` to the Next's SD card, into any folder (for example `C:/DOWNLOAD/`).
3. **Start it once** from the Next's Browser. It puts the app on the Next's card and nextboxd, the program that makes
   the sound, on the Pi's own card, in about 20 seconds, and ends with `INSTALLED`. From then on, start
   `C:/NEXTBOX/NEXTBOX.NEX`.

An upgrade is the same three steps with the newer release. The manual's [Installing](docs/manual/02-installing.md)
has the whole of it: the checksum on Windows, each step of the install screen, upgrades, the messages when a step
fails, and what is written where.

Nextbox is free. If you enjoy it <a href="https://ko-fi.com/orestk"><img src="https://ko-fi.com/img/githubbutton_sm.svg"
alt="Support me on Ko-fi" align="absmiddle"></a>

## Using it

- **Four tracks:** three synth tracks, each playing one of SLOOP's twelve engines (virtual analogue, FM, phase
  distortion, organ, formant voice, granular, physical modelling and more), and a drum track with sampled and
  synthesised kits.
- **Playing live:** the keyboard is a piano of two octaves, or 16 drum pads on the drum track. The performance layers
  PUNCH, ROLL, KEY and MIX add punch-in effects, rolls, a song key and scale, and a mixer. A key sounds about 11 ms
  after you press it.
- **Recording:** a pattern of up to 64 steps on each track, recorded as you play or set step by step, with STEPS,
  NOTES and DRUMS to edit each note, and undo.
- **Shaping sounds:** every value of SLOOP's sound pages (ENV, LFO, FX, SEL, EDIT, ARP and GLO) on the Next's screen,
  while the keys still play.
- **Songs:** four sections, A to D, and a song order, saved as files on the Next's card. The install brings a demo
  song, House One.

The manual explains every screen and key from the start: [read it here](docs/manual/00-index.md), or download
`nextbox-manual.pdf` from the [releases page](https://github.com/okulik/nextbox/releases), where each release carries
it, or on the web at <https://nextbox.nisdom.com/manual/>.

## Developing

[CONTRIBUTING.md](CONTRIBUTING.md) has the routine tasks, the rules the code keeps and how a change gets in.

**What to install.** Docker (or OrbStack), git and make, and a C compiler and Python 3 for the host tests; on a Mac
the Xcode Command Line Tools bring git, make, `cc` and `python3`. The Pi and Next builds, the lint and the manual run
in Docker images. To run on the hardware: a KS3 with the Pi, joined to the Mac by a USB cable, so that `ssh nextpi`
reaches the Pi ([pi-access.md](platform/docs/pi-access.md) sets up the link).

**The first build:**

```sh
git clone --recursive https://github.com/okulik/nextbox
cd nextbox
make help         # the commands
make test lint    # the host tests and the checks
```

`--recursive` brings SLOOP's source, a git submodule in `firmware/sloop/third_party/`; in a clone without it,
`git submodule update --init` fetches it.

**The main commands:**

| Command | What it does |
|---|---|
| `make next` | builds the platform's Next apps (the dev launcher, `hello` and the test apps) in `build/next/` |
| `make nextbox` | builds the app, `build/next/nextbox.nex` |
| `make pi` | cross-builds nextboxd for the Pi, `build/pi/nextboxd-fm1` |
| `make screenshots` | draws the manual's screenshots in `docs/manual/images/`; `make screenshots-check` fails when one is stale |
| `make diagrams` | draws the diagrams of the manual's synthesis basics, `docs/manual/images/syn-*.svg`, from `firmware/sloop/tools/diagrams.py`; `make py-test` fails when one is stale |
| `make manual` | writes the manual, `dist/nextbox-manual.pdf` and `dist/nextbox-manual.html` |
| `make site` | builds the website into `site/public/` from this tree's manual and `dist/` (needs Hugo 0.172.3) |
| `make site-serve` | the same, then serves it at `http://127.0.0.1:1313/` |

**Running on the KS3.** Plug the USB cable in before you switch the Next on. The Next's SPI link to the Pi is off
after a power-on until a program turns it on: the dev launcher and the apps do, AlpineNext's `.spiserve` does not.
When nothing has turned it on, type `REG 160,2` in NextBASIC first. Then:

```sh
make run-pi FOLLOW=0        # build nextboxd, copy it to the Pi, restart it
make welcome RESET=1        # reset the Next and get past the Welcome screen to the dev launcher
make run-next APP=nextbox   # build the app and start it through the launcher
make smoke                  # with the app running: a short loop through the event ring, its counters checked
```

**Making a release:**

1. Set `SHOT_VERSION` in `firmware/sloop/module.mk` to the version you tag, run `make screenshots`, head the
   entries under `## Unreleased` in `CHANGELOG.md` `## vX.Y.Z (YYYY-MM-DD)` (and start a new empty
   `## Unreleased` above it, or none), and commit.
2. `make test lint`, then `make release`: it refuses a dirty tree, writes `dist/` and verifies what it writes. Then
   try `dist/nextbox-installer.nex` on the Next ([devloop.md](platform/docs/devloop.md#making-a-release), step 4).
3. Bring the branch onto `main`, push it and wait for CI's `package` job to pass on that commit.
4. Tag it and push the tag.
5. The Release workflow (`.github/workflows/release.yml`) runs `make test`, builds the release with the tag as its
   version (refusing a changelog whose newest section is not the tag), and makes a draft GitHub release: the
   installer, its `.sha256`, the source archive, `SUPPORTED.md` and the manual's PDF and HTML, with the tag's
   section of `CHANGELOG.md` and then `SUPPORTED.md` as its notes. Read the draft, then publish it with
   `make release-publish TAG=vX.Y.Z`: it publishes only when the tag is pushed on a commit of `origin/main`, the
   Release workflow has finished well on it and the draft holds every file, and otherwise says what is not ready.
6. Publishing the draft runs the Pages workflow (`.github/workflows/pages.yml`), which builds nextbox.nisdom.com from
   the tag's manual and changelog (the What's new page, without its Unreleased section) and the release's files and
   deploys it; `make release-publish` follows that run to its end. To build it again: Actions, Pages, Run workflow
   with the tag, or `gh workflow run pages.yml -f tag=vX.Y.Z`.

Steps 3 to 6 as commands, from the main checkout (`BRANCH` the release branch, `vX.Y.Z` the version):

```sh
git status --short                    # prints nothing
git merge --ff-only BRANCH            # onto main
git push origin main
gh run watch --exit-status "$(gh run list -b main -w ci.yml -L 1 --json databaseId -q '.[0].databaseId')"
git tag -a vX.Y.Z -m vX.Y.Z
git push origin vX.Y.Z
gh run watch --exit-status "$(gh run list -w release.yml -L 1 --json databaseId -q '.[0].databaseId')"
gh release view vX.Y.Z                # read the draft: its notes start with "What's new in vX.Y.Z"
make release-publish TAG=vX.Y.Z       # publish it, and follow the site's deploy
```

If the Release workflow refuses the tag (a changelog without `## vX.Y.Z (YYYY-MM-DD)` on top, say), fix it on `main`,
then move the tag: `git tag -d vX.Y.Z && git push origin :refs/tags/vX.Y.Z`, and tag and push again.

**Publishing a docs fix without a release:** commit the manual change on `main`, push it and run
`make site-publish-docs` (or `gh workflow run pages.yml -f tag=vX.Y.Z -f manual=main`, with the latest release's
tag). The site then shows `main`'s manual and `main`'s changelog, from the release's own section down (Unreleased
left out), with that release's files. The release's PDF keeps its own manual until the next release, and `main`'s
manual must not yet describe anything unreleased.

**Search engines:** the site has a sitemap (`/sitemap.xml`, named in `/robots.txt`), which Google Search Console
reads. Each deploy also tells IndexNow (Bing, Yandex and the others it serves) which pages it added or changed:
the Pages workflow compares the built pages with the live ones before the deploy and submits the difference after it,
with the key in `site/static/indexnow.txt`. `make site-indexnow` submits every page of the live site, for a first
submission or after a change of key.

**More:** [platform/docs/devloop.md](platform/docs/devloop.md) has every command, a session on the hardware,
recovery, making a release in full, and the sound's path from the Pi to the jack;
[platform/docs/pi-access.md](platform/docs/pi-access.md) has the Pi link, logging in and debugging on the Pi;
[firmware/sloop/docs/README.md](firmware/sloop/docs/README.md) has the module's build, run and keys.

## The repository

- `platform/` (MIT): the **nextbox platform**, reusable for any synth engine: the Pi daemon nextboxd, the Next-side
  apps, the wire protocol, the build and the dev tools. See [platform/README.md](platform/README.md).
- `firmware/sloop/` (GPL-3.0-only): the **SLOOP module**, SLOOP's engine on the Pi and its screens on the Next, with
  SLOOP itself as a git submodule in `third_party/`.
- `docs/manual/`: the player's manual, with its screenshots.
- `docs/logo/`: the Nextbox logo.
- `site/`: the website nextbox.nisdom.com (Hugo): the product page, the manual and the downloads, built from a release.
- `SUPPORTED.md`: the setup a release is tested on, in each release's notes.
- `CHANGELOG.md`: what changes in each release, newest first: the site's What's new page and the release notes.

**Licences.** `platform/` is MIT; the release, `nextbox-installer.nex` with nextboxd and the SLOOP engine inside, is
GPL-3.0-only. [LICENSING.md](LICENSING.md) says which folder carries which licence and why. Each release carries
`nextbox-<version>-source.tar.gz`, the whole source of that release with SLOOP's source included (GitHub's own
"Source code" archives leave it out); the same source is here under the tag `v<version>`.

Nextbox builds on [SLOOP](https://github.com/isod89/sloop-fm1) by isod89 and on Felucca by Leo Kuroshita (Hügelton
Instruments).
