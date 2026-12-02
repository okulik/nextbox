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

## Rule for the command channel (Plan 2)

The platform defines **transports**: the event ring, the coming command ring, bulk pages. A module defines **what
its commands mean**. A module-defined command set rides a platform ring and reaches the engine through a hook added
to `engine.h` when that work lands. The platform never learns a module's parameter ids.
