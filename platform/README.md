# nextbox platform

The platform lets a ZX Spectrum Next drive a sound engine that runs on a Raspberry Pi Zero. The Next supplies keys
and UI; the Pi does the synthesis and the audio. Licence: MIT (see `LICENSE`, and LICENSING.md at the repository
root).

## What it provides

- **nextboxd** (`pi/`): the Pi daemon. It owns the SPI link to the Next (and a loopback link for tests), the
  real-time audio thread (ALSA, or null audio on a host), the event queue, the CPU governor, the mailbox, the stats
  line and the debug server. The sound comes from an engine it links in.
- **Next apps and libraries** (`next/`): the dev launcher, spike, hello, mbtest, and the shared pieces (keyboard
  scan, event ring, mailbox, frame helpers). Built with z88dk.
- **The wire protocol** (`proto/slnx.h`): the frames and MIDI-shaped events both sides share.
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

A firmware module is a directory with a `module.mk` that the root Makefile includes after the platform's fragments.
It registers its engine by appending to these variables (paths absolute, so the daemon's own Makefile can use them):

| Variable | Meaning |
|----------|---------|
| `NB_ENGINES` | engine names; the build generates the engine table from them, the first is the default |
| `NB_ENGINE_SRC` | C sources built with the daemon (our C: `-Wall -Wextra -Werror`) |
| `NB_ENGINE_OBJ` | objects the module builds itself under `$(BUILD)/$(NB_ARCH)` (for upstream code that needs `-w`) |
| `NB_ENGINE_CFLAGS` | include paths and flags for its sources |
| `NB_ENGINE_DEPS` | targets made before anything of it is compiled or linted (e.g. generated headers) |
| `MODULE_TESTS` | the module's test targets, run by the root `make test` |
| `MODULE_PY_TESTS` | directories of Python unit tests, run by the root `make test` |
| `SPDX_AREAS` | `DIR=LICENCE-ID` words for `make lint-spdx`: the licence of the module's folder |

The module also adds its C sources to `LINT_C_SRC` and `LINT_C_INC` for cppcheck. A module's `module.mk` in the repo this platform lives
in is a worked example. The module's licence is its own; the platform never refers to a module (the boundary rule in
LICENSING.md).

## Mailbox v2 and engine hooks

The Next app publishes an SLNX v2 mailbox page (`proto/slnx.h`); nextboxd attaches when its magic, version and
firmware id fit (FWID all zero for a generic app, or equal to the engine's `fwid`) and APP_HB moves. The
transports, all in that page:

- **Event ring** (Z80 to Pi): MIDI-shaped events (status, d1, d2, tick), played through the engine's `note`, or passed raw to its `event` hook when it has one.
- **Command ring** (Z80 to Pi): 8-byte entries (seq, op, five argument bytes, sum). The Pi answers each in
  REPLY_ST and REPLY_SEQ (status first); only the latest answer is kept. Commands still in the ring at an attach
  are answered `SLNX_RS_DROPPED`, a bad sum `SLNX_RS_BADSUM`.
- **State block** (Pi to Z80): up to `SLNX_STATE_MAX` bytes with a length and a layout version, written under
  STATE_SEQ (odd while the Pi writes), at most every 20 ms and only the bytes that changed.

The hook contract (`pi/src/engine.h`, each hook optional):

- `fwid`: the firmware id the engine's app writes. NULL: nextboxd serves generic apps only.
- `event(ev)`: one raw 4-byte event (status, d1, d2, tick), on the audio thread before each block, in ring order.
  When set, nextboxd calls `note` for none of them; NULL: it decodes `SLNX_EV_ON` and `SLNX_EV_OFF` into `note` and
  ignores the rest. The Next's key scan puts the app's flags byte in d2 and sends
  `SLNX_EV_CTL` when a hold key changes.
- `command(cmd)`: one sum-checked entry, called on the audio thread between blocks, in ring order, with only the
  current attach's commands. Returns an `SLNX_RS_*` code. NULL: every op but PING is answered `SLNX_RS_BADOP`.
- `state(buf, max, ver)`: called on the audio thread once per period, after that period's commands; fills the
  state block and its version, returns the length (0: no state).
- `file_poll(buf, max, len, kind)` and `file_taken(buf, len, kind, ok)`: the file area (`proto/slnx.h`, mailbox v4),
  one image at a time either way. `file_poll` is called on the audio thread once per period, after `bulk_dirty`,
  and never while a send or a take it asked for is in flight. It returns `NB_FILE_NONE`; `NB_FILE_SEND` with an
  image in `buf` (`*len` bytes, at most `max` = `SLNX_FILE_MAX`) and its kind in `*kind`, which nextboxd writes
  into the file area (WHO PI); or `NB_FILE_TAKE`, to read the image the Next wrote there (WHO NEXT). The engine
  learns that a send has ended from the next `file_poll` call: the image has landed, the mailbox dropped it (a file
  page the image needs is none), or a detach dropped it (the `detached` hook comes first). `file_taken` is called on the audio thread once per take: `ok` 1 with the image
  (`buf` is valid during the call only), or `ok` 0 with `len` 0 when the take failed (bad CRC, no image from the
  Next, the area changed while read) or a detach cut it (then just before the `detached` hook of that attach, or
  just after it when nextboxd drops the attach itself, e.g. on an audio failure). nextboxd copies each image
  between the audio thread and the mailbox thread through one 24 KB buffer each way.

**PING (`SLNX_OP_PING`, op 0x00) is the platform's**: nextboxd answers it `SLNX_RS_OK` itself and never passes it
to the engine. Modules use ops 0x10 and up.

## Rule for the command channel (Plan 2)

The platform defines **transports**: the event ring, the command ring, the state block, bulk pages. A module defines
**what its commands mean**. A module-defined command set rides the command ring and reaches the engine through its
`command` hook (above). The platform never learns a module's parameter ids.
