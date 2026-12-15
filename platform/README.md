# nextbox platform

The platform lets a ZX Spectrum Next drive a sound engine that runs on a Raspberry Pi Zero. The Next supplies keys
and UI; the Pi does the synthesis and the audio. Licence: MIT (see `LICENSE`, and LICENSING.md at the repository
root).

## What it provides

- **nextboxd** (`pi/`): the Pi daemon. It owns the SPI link to the Next (and a loopback link for tests), the
  real-time audio thread (ALSA, or null audio on a host), the event queue, the CPU governor, the mailbox, the stats
  line and the debug server. The sound comes from an engine it links in.
- **Next apps and libraries** (`next/`): the dev launcher, spike, hello, and the shared pieces (keyboard
  scan, event ring, mailbox, frame helpers). Built with z88dk.
- **The wire protocol** (`proto/nbnx.h`): the frames and MIDI-shaped events both sides share.
- **Dev tools** (`tools/`, `mk/devloop.mk`): `nxdev` (push, run, debug the Next over DZRP), `smoke.py`, the Pi
  helpers, the lint tools. See `docs/devloop.md` and `docs/pi-access.md`.

`make -C platform test lint` builds and tests the platform alone, with no firmware module present; nextboxd then
links only **testeng**, a tiny test engine (`pi/tests/testeng.c`).

## The engine interface

A sound engine is an `engine_t` (`pi/src/engine.h`): a name, a sample rate, a block size, `init`, `render` (one block of
interleaved L,R frames), `note` and `panic`, and optional hooks for engine-specific command-line options
(`option`, `usage`, `check_options`), attach-mode setup (`attach_setup`, `describe`) and a fixed demo load for soaks
(`demo_init`, `demo_tick`). Each engine defines `const engine_t <name>_engine;`. nextboxd resolves `--engine NAME`
first (default: the first engine), hands every option it does not know to that engine's `option()`, and runs the
event-to-note mapping itself (`evq_apply`), so engines see plain note on/off per part.

## Adding a module

A firmware module is a directory with a `module.mk`. The root Makefile reads `mk/defs.mk` (the paths, flags, images
and the version, variables only), then every `module.mk`, then `mk/rules.mk` (every rule: `mk/pi.mk`, `mk/next.mk`,
`mk/devloop.mk`, `mk/lint.mk`, `mk/release.mk`), so a module may use any variable of `defs.mk` and the rules see its
final lists; one make sees the whole graph. Paths are relative to the root, where make runs. A module registers its
engine by appending to these variables:

| Variable | Meaning |
|----------|---------|
| `NB_ENGINES` | engine names; the build generates the engine table from them, the first is the default |
| `NB_ENGINE_SRC` | C sources built with the daemon (our C: `-Wall -Wextra -Werror`), absolute paths |
| `NB_ENGINE_OBJ` | names of objects the module builds itself (`x.o`, for upstream code that needs `-w`): its rules make `$(BUILD)/host/x.o` with `NB_HOSTCC` and `$(BUILD)/pi/x.o` with `PI_CC` |
| `NB_ENGINE_CFLAGS` | include paths (absolute) and flags for its sources |
| `NB_ENGINE_DEPS` | targets made before anything of it is compiled or linted (e.g. generated headers) |
| `NB_NEXT_APPS` | its Next apps, each described by `<app>_DIR`, `<app>_SRC`, `<app>_DEP`, `<app>_PRAGMA` and the optional `<app>_DEP_<source>`, `<app>_STARTUP`, `<app>_FLAGS`, `<app>_LINK`, `<app>_CHECK` (`mk/next.mk`); `make <app>` and `make run-next APP=<app>` build `$(BUILD)/next/<app>.nex` |
| `MODULE_TESTS` | the module's test targets, run by the root `make test` |
| `MODULE_PY_TESTS` | directories of Python unit tests, run by the root `make test` |
| `SPDX_AREAS` | `DIR=LICENCE-ID` words for `make lint-spdx`: the licence of the module's folder |

The module also adds its C sources to `LINT_C_SRC` and `LINT_C_INC` for cppcheck, and its guides to
`DOCMETA_FILES` for `make lint-docs` (and `LINKCHECK_FILES` for `make lint-links`) (its removed names go in `DOCMETA_FORBID`), and its lines of `make help` in
`NB_HELP`. Its host C tests can be tables, one per test dir, as the platform's are (`nb_host_tests` in `mk/defs.mk`),
run by one of its `MODULE_TESTS` targets. A table's `<T>_DEP` lists every directory its tests read: a new test source
dir goes into it, or an edit there does not rebuild the tests. A module's `module.mk` in the repo this platform lives
in is a worked example. The module's licence is its own; the platform never refers to a module (the boundary rule in
LICENSING.md).

What a module uses from the platform (`mk/defs.mk` unless named):

| Hook | Use |
|------|-----|
| `PI_CC`, `PI_RUN`, `PI_READELF` | the Pi's cross compiler (clang in the Pi image, no QEMU), an armv6 binary run in the Pi's Alpine, and `readelf`, all in Docker |
| `pi_path`, `pi_inc` | a path or the `-I` flags of a list, relative to the top dir, as `PI_CC` needs them (`/src/...` in the debug info) |
| `nb_flags_check` | removes a set of files when what they are built with changes (the compiler line, the image, the version, a flag), when the makefiles are read |
| `NB_PI_DAEMON`, `NB_HOST_DAEMON` | `build/pi/nextboxd-<variant>` and `build/host/nextboxd-<variant>`, the variant being the engine names |
| `pi-image`, `pi-test` | the Pi's build image (`make -s pi-image-tag` prints its tag) and the platform's Pi-side tests, with the module's engines in the daemon |
| `NXDEV_RSYNC` | the rsync of `tools/nxdev` to the Pi (`mk/devloop.mk`), for a dev-loop target of the module |
| `NB_PARALLEL_GOALS` | goals that may run together under the default `-j`; any other set of goals runs in order |
| `NB_RELEASE_*`, `NB_FWID`, `NB_INSTALL_NEX` | the release (below) |
| `nb_host_tests`, `<T>`, `<T>_DIR`, `<T>_CC`, `<T>_LINK`, `<T>_DEP`, `<T>_BINS` | the host test tables (above) |

`make` prints the commands (`make help`). It runs `NB_JOBS` jobs at once, the CPU count by default;
`NB_JOBS=1 make test` gives serial output.

## The mailbox and engine hooks

The Next app publishes an NBNX v5 mailbox page (`proto/nbnx.h`); nextboxd attaches when its magic, version and
firmware id fit (FWID all zero for a generic app, or equal to the engine's `fwid`) and APP_HB moves. The
transports, all in that page:

- **Event ring** (Z80 to Pi): MIDI-shaped events (status, d1, d2, tick), played through the engine's `note`, or passed raw to its `event` hook when it has one.
- **Command ring** (Z80 to Pi): 8-byte entries (seq, op, five argument bytes, sum). The Pi answers each in
  REPLY_ST and REPLY_SEQ (status first); only the latest answer is kept. Commands still in the ring at an attach
  are answered `NBNX_RS_DROPPED`, a bad sum `NBNX_RS_BADSUM`.
- **State block** (Pi to Z80): up to `NBNX_STATE_MAX` bytes with a length and a layout version, written under
  STATE_SEQ (odd while the Pi writes), at most every 20 ms and only the bytes that changed.

The hook contract (`pi/src/engine.h`, each hook optional):

- `fwid`: the firmware id the engine's app writes. NULL: nextboxd serves generic apps only.
- `event(ev)`: one raw 4-byte event (status, d1, d2, tick), on the audio thread before each block, in ring order.
  When set, nextboxd calls `note` for none of them; NULL: it decodes `NBNX_EV_ON` and `NBNX_EV_OFF` into `note` and
  ignores the rest. The Next's key scan puts the app's flags byte in d2 and sends
  `NBNX_EV_CTL` when a hold key changes.
- `command(cmd)`: one sum-checked entry, called on the audio thread between blocks, in ring order, with only the
  current attach's commands. Returns an `NBNX_RS_*` code. NULL: every op but PING is answered `NBNX_RS_BADOP`.
- `state(buf, max, ver)`: called on the audio thread once per period, after that period's commands; fills the
  state block and its version, returns the length (0: no state).
- `file_poll(buf, max, len, kind)` and `file_taken(buf, len, kind, ok)`: the file area (`proto/nbnx.h`, mailbox v5),
  one image at a time either way. `file_poll` is called on the audio thread once per period, after `bulk_dirty`,
  and never while a send or a take it asked for is in flight. It returns `NB_FILE_NONE`; `NB_FILE_SEND` with an
  image in `buf` (`*len` bytes, at most `max` = `NBNX_FILE_MAX`) and its kind in `*kind`, which nextboxd writes
  into the file area (WHO PI); or `NB_FILE_TAKE`, to read the image the Next wrote there (WHO NEXT). The engine
  learns that a send has ended from the next `file_poll` call: the image has landed, the mailbox dropped it (a file
  page the image needs is none), or a detach dropped it (the `detached` hook comes first). `file_taken` is called on the audio thread once per take: `ok` 1 with the image
  (`buf` is valid during the call only), or `ok` 0 with `len` 0 when the take failed (bad CRC, no image from the
  Next, the area changed while read) or a detach cut it (then just before the `detached` hook of that attach, or
  just after it when nextboxd drops the attach itself, e.g. on an audio failure). nextboxd copies each image
  between the audio thread and the mailbox thread through one 24 KB buffer each way.

**PING (`NBNX_OP_PING`, op 0x00) is the platform's**: nextboxd answers it `NBNX_RS_OK` itself and never passes it
to the engine. Modules use ops 0x10 and up.

## Rule for the command channel

The platform defines **transports**: the event ring, the command ring, the state block, bulk pages. A module defines
**what its commands mean**. A module-defined command set rides the command ring and reaches the engine through its
`command` hook (above). The platform never learns a module's parameter ids.

## Releases: one installer per module

A module's release is one Next file, an **installer**: the module's Next app with a payload after its last bank
(`proto/nbpl.h`, the source of truth for every layout, state, code and time below):

- a 128-byte header `NBPL`: the firmware id, the version, the lengths, the CRC-32 of the app part and the SHA-256 of
  nextboxd;
- the **Pi loader** (`tools/nxdev/nbboot.py`, stdlib Python), minified and zlib-compressed to at most 4,000 bytes;
- **nextboxd** built with the module's engines only, stripped, as xz;
- optionally the **files** a module adds for one folder on the Next's card (`NB_RELEASE_FILES`): at most 8, each at
  most 32 KB with its CRC-32. The install copies each one into that folder if it is missing. The installed copy of
  the app ends after nextboxd, so it carries none.

Run from the Next's card, the app (`next/common/nbboot.c`, `nbboot_next.c`, `uart.c`; one step a frame, so the UI
runs meanwhile) types one line on the Pi's console. The line's stage 1 reads the loader from a boot page over SPI and
runs it. The loader pulls nextboxd through a ring of pages, checks its SHA-256, installs it flat in
`/opt/nextbox/release/` (`nextboxd-<version>` and `current`, which names it; any other `nextboxd-*` there is
removed, so a Pi holds one release), saves it to the Pi's card (`sync`, or AlpineNext's `nextpi-admin_persist` in its
RO overlay mode) and starts it as a plain process with its log in `/tmp/nextboxd.log`. Then the app copies its
own file to the module's installed name. A later start of that file runs the loader again, which finds the binary
installed (its hash is checked every time) and only starts it. Nothing of the platform starts at the Pi's boot.

Before any write, the app compares its payload header with the installed file's: the same header is a start, a
missing file an install, and a download older than the installed version (or of an unknown order) asks first.
`proto/nbver.c` and `nbpack.vercmp` order the versions (`vX.Y.Z`, optionally `-N-gHASH` and `-dirty`).

**One nextboxd per Pi:** nextboxd holds `/run/nextboxd.lock` while it runs (`--lock`), the loader stops another
release's daemon, and `make run-pi` stops any release daemon before it starts the dev service.

A module names its release in its `module.mk` (`mk/release.mk`):

| Variable | Meaning |
|----------|---------|
| `NB_RELEASE_APP` | the app target; its NEX is `$(BUILD)/next/<app>.nex` |
| `NB_RELEASE_NAME` | the release file, `dist/<name>.nex` |
| `NB_FWID` | the firmware id in the payload header (`[A-Za-z0-9_]{1,8}`), as in the mailbox |
| `NB_RELEASE_MAKEFLAGS` | variables the app is built with for a release (its dev hooks off) |
| `NB_INSTALL_NEX` | the installed file on the Next's card; each module picks its own |
| `NB_RELEASE_EXTRA` | goals whose outputs `make release` puts in `dist/`, made after the installer (empty by default); `platform/mk/docs.mk` gives `nb_pandoc` for a goal that makes a PDF or HTML with Pandoc in Docker |
| `NB_RELEASE_CHECKS` | extra commands `make release` and `make release-broken` run last (empty by default) |
| `NB_RELEASE_FILES` | the files the payload carries (paths without spaces), prerequisites of `make release` and `make release-broken`; empty by default: none |
| `NB_RELEASE_FILE_ARGS` | one `--file 'NAME=PATH'` for each, quoted by the module (a name may hold a space); names are 1 to 31 characters of `[A-Za-z0-9 ._-]`, not starting with a dot or ending with a space or a dot; set with `NB_RELEASE_FILES` or not at all |
| `NB_RELEASE_FILES_DIR` | the folder on the Next's card they are for, such as `C:/NEXTBOX/STUFF` (1 to 31 characters of `[A-Za-z0-9:/ ._-]`; no part between the colons and slashes starts with a dot or ends with a space or a dot) |

`make release` packs and verifies it (`tools/nxdev/nbpack.py`) with the source archive (`tools/srcarchive.py`, the
tree with its submodules), then verifies the written file and its `.sha256` again; `make release-broken` makes a copy
whose nextboxd arrives damaged, for testing the failure screen. The version is
`git describe --tags --always --dirty` (a lightweight or an annotated tag), the same string in the app
(`$(BUILD)/gen/nb_release.h`), nextboxd and the payload; set `VERSION=` to override it. Release versions are tags `vX.Y.Z`. How to make one: `docs/devloop.md`.
