# SPDX-License-Identifier: MIT
# The rules, read last by the top-level makefiles (after defs.mk and, at the root, the modules): every list a module
# appends to is final here, so the fragments use them as plain prerequisites. One make sees the whole graph.
# The default goal prints the commands (help).
.DEFAULT_GOAL := help
.PHONY: help test clean FORCE
FORCE:

include $(addprefix $(NB_PLATFORM)/mk/,pi.mk next.mk devloop.mk emu.mk lint.mk docs.mk release.mk)

# The platform's tests (with the modules' engines in nextboxd), then each module's.
test: pi-test next-test py-test $(MODULE_TESTS)

clean:
	rm -rf $(BUILD)

# The commands. A module adds its own lines in NB_HELP (one line each, `command  what it does`).
define NB_HELP_PLATFORM
Build
  make pi                      cross-build nextboxd for the Pi (clang, no QEMU)
  make next                    build the platform's Next apps with z88dk in Docker; modules add their own goals
  make clean                   remove build/ (dist/ and dist-test/ are removed by hand)
Test
  make test                    all host tests on the Mac, no hardware
  make lint                    ruff, cppcheck, shellcheck, SPDX, the platform boundary, JSONC, the docs, GitHub Actions
  make check-standalone        test and lint the platform alone, without the modules
Dev loop (the Pi and the Next over ssh nextpi)
  make run-pi                  build nextboxd, copy it to the Pi, restart the service (FOLLOW=0: no log)
  make run-next APP=<app>      build a Next app and start it through the launcher
  make welcome                 get the Next past the Welcome screen to the launcher (RESET=1: reset first)
  make install-launcher        put the launcher and hello on the Next's card
  make sd-put FILE=f DEST=d    put one file on the Next's card
  make dzrp                    the DeZog bridge on the Pi and its ssh tunnel
  make debug-pi ARGS=...       gdb on the Mac, gdbserver on the Pi (BREAK=fn: one batch run)
  make pi-gdbserver-install    one-time gdbserver install on the Pi
Without a Next (CSpect and Mono on the Mac)
  make emu-setup CSPECT=dir    once: the emulator card in build/emu and CSpect's ROMs (dir: your own CSpect folder)
  make emu APP=<app>           run the app in CSpect with nextboxd on the Mac (EMU_ARGS: nextboxd options)
  make emu-daemon              build nextboxd for the Mac (Core Audio output)
Checks on the hardware
  make smoke                   a short loop through the event ring, counters checked
  make latency                 the key-to-sound figures, while you play
  make kbdcheck                the result of the kbdtest app
  make ghostcheck APP=<app>    the keys the keyboard reports as ghosts
  make tune FILE=song.mid      play a MIDI file on the app's tracks
endef
define NB_HELP_RELEASE
Release
  make release                 write dist/: the installer, its .sha256, the source archive, SUPPORTED.md and the
                               module's release extras, verified
  make release-broken          write dist-test/: a copy whose nextboxd arrives damaged
  make release-publish TAG=vX.Y.Z  publish the tag's draft release once the Release workflow made it, and
                               follow the site's deploy; it checks first and says what is not ready
endef
export NB_HELP_PLATFORM NB_HELP_RELEASE NB_HELP

# In colour on a terminal (tools/helpcolor.awk), plain when piped or with NO_COLOR set (or TERM=dumb).
help:
	@if [ -t 1 ] && [ -z "$$NO_COLOR" ] && [ "$$TERM" != dumb ]; then c=1; else c=0; fi; \
	{ printf '%s\n' "$$NB_HELP_PLATFORM"; \
	  $(if $(NB_RELEASE_APP),printf '%s\n' "$$NB_HELP_RELEASE";) \
	  if [ -n "$$NB_HELP" ]; then printf '%s\n' "$$NB_HELP"; fi; \
	  echo 'make runs NB_JOBS jobs at once (the CPU count by default); NB_JOBS=1 gives serial output.'; \
	} | awk -v c=$$c -f $(NB_PLATFORM)/tools/helpcolor.awk

# -j by default (defs.mk), now that the modules have added their goals.
$(eval MAKEFLAGS += $(NB_JOBS_FLAG))
