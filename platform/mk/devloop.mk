# SPDX-License-Identifier: MIT
# The dev loop: deploy nextboxd and the dev tools to the Pi, load Next apps, debug, smoke. Included by the
# top-level makefiles (root, platform/Makefile) after pi.mk and next.mk; paths are relative to the top dir.
NB_TOOLS := $(NB_PLATFORM)/tools
FOLLOW ?= 1

.PHONY: nxdev-test run-pi pi-gdbserver-install pi-deploy-debug debug-pi debug-pi-batch \
        nxdev-deploy run-next install-launcher sd-put dzrp dzrp-bench smoke tune kbdcheck ghostcheck filecheck welcome latency

# The Python tests of the dev tools (nxdev, smoke, the spike scripts).
nxdev-test:
	python3 -m unittest discover -s $(NB_TOOLS)/nxdev/tests -t $(NB_TOOLS)/nxdev

# The Pi daemon must have a real engine: from platform/ alone the variant is testeng, refused unless TESTENG=1.
# $(error) in the recipe, so `make -n` refuses too.
TESTENG ?= 0
.PHONY: nb-deploy-check
nb-deploy-check:
	@$(if $(and $(filter testeng,$(NB_VARIANT)),$(filter-out 1,$(TESTENG))),$(error refusing to deploy nextboxd-testeng as the Pi daemon; use the root Makefile, or TESTENG=1))true

# One nextboxd per Pi: a release's nextboxd (installed in /opt/nextbox/release/<fwid>/, or an older one started
# from /tmp) holds /run/nextboxd.lock, so the dev loop stops it first: SIGTERM, up to 3 s, then SIGKILL. The exe link
# names the process, so the dev daemon (/opt/nextbox/nextboxd) and the release folder itself are left alone.
define NB_STOP_RELEASE
pids=; for p in /proc/[0-9]*; do e=$$(readlink $$p/exe 2>/dev/null); \
case "$$e" in /opt/nextbox/release/*/nextboxd-*|/tmp/nextboxd-*) pids="$$pids $$(basename $$p)";; esac; done; \
if [ -n "$$pids" ]; then echo "stop-release: stopping nextboxd$$pids"; kill $$pids 2>/dev/null; n=0; \
while [ $$n -lt 3 ]; do alive=; for q in $$pids; do kill -0 $$q 2>/dev/null && alive=1; done; \
[ -z "$$alive" ] && break; sleep 1; n=$$((n+1)); done; \
for q in $$pids; do kill -0 $$q 2>/dev/null && kill -KILL $$q; done; else echo "stop-release: no release nextboxd running"; fi; true
endef

run-pi: nb-deploy-check pi
	ssh nextpi '$(NB_STOP_RELEASE)'
	ssh nextpi 'date -s @$(shell date +%s) >/dev/null && mkdir -p /opt/nextbox'
	rsync -a --no-owner --no-group $(NB_PI_DAEMON).stripped nextpi:/opt/nextbox/nextboxd
	rsync -a --no-owner --no-group --delete --exclude __pycache__ $(NB_TOOLS)/nxdev/ nextpi:/opt/nextbox/nxdev/
	rsync -a --no-owner --no-group $(NB_PLATFORM)/pi/init.d/nextboxd nextpi:/etc/init.d/nextboxd
	ssh nextpi chmod 755 /etc/init.d/nextboxd /opt/nextbox/nextboxd
	ssh nextpi 'test -e /etc/conf.d/nextboxd || printf "# NEXTBOXD_ARGS=\"--demo\"\n" > /etc/conf.d/nextboxd; touch /var/log/nextboxd.log'
	-ssh nextpi rc-service nextboxd restart
	@if [ "$(FOLLOW)" != 0 ]; then ssh nextpi tail -n 20 -f /var/log/nextboxd.log; fi

# gdb. pi-gdbserver-install: one-time install of gdbserver on the Pi (no internet there) and the sysroot in
# $(BUILD)/pi-sysroot. debug-pi: deploy, then gdb on the Mac runs gdbserver on the Pi through ssh
# (`target remote | ssh ...`). ARGS are the daemon's arguments. No TCP port is used (the Homebrew gdb gets
# "No route to host" to 10.55.0.2 directly, likely macOS local-network privacy), so no gdbserver is left running
# when gdb exits. debug-pi-batch: the same, non-interactive: BREAK=nextboxd.c:12 prints the stop, a backtrace
# and source. The build ran at /src in the container, with the top dir mounted there.
ARGS ?= --version
BREAK ?= main
GDB ?= gdb
GDBFLAGS = -x $(NB_TOOLS)/pi/gdbinit -ex 'set sysroot $(BUILD)/pi-sysroot' -ex 'set substitute-path /src $(CURDIR)' \
  -ex 'file $(NB_PI_DAEMON)' -ex 'target remote | ssh nextpi gdbserver - /opt/nextbox/nextboxd $(ARGS)'

pi-gdbserver-install:
	BUILD=$(BUILD) IMAGE=$(NB_IMAGE) $(NB_TOOLS)/pi/fetch-apks.sh

pi-deploy-debug: nb-deploy-check pi
	ssh nextpi '$(NB_STOP_RELEASE)'
	ssh nextpi 'mkdir -p /opt/nextbox; rc-service nextboxd stop >/dev/null 2>&1; true'
	rsync -a --no-owner --no-group $(NB_PI_DAEMON).stripped nextpi:/opt/nextbox/nextboxd

debug-pi: pi-deploy-debug
	$(GDB) $(GDBFLAGS)

debug-pi-batch: pi-deploy-debug
	$(GDB) -batch $(GDBFLAGS) -ex 'break $(BREAK)' -ex continue -ex bt -ex list -ex kill

# Next dev loop (task 8). nxdev-deploy: copy tools/nxdev to the Pi.
# run-next APP=hello: build the app, copy it to the Pi and load it through the resident launcher
# (nbdev.nex, which must be running on the Next) with `nxdev push`; prints the elapsed time. A platform app is
# built by platform/next/Makefile (NB_NEXT_MAKE); a module sets NB_NEXT_APP_<app> to its own command that builds
# <app> into $(BUILD)/next/<app>.nex.
# install-launcher: put nbdev.nex and hello.nex on the Next's card in $(DEVDIR) through AlpineNext's
# spiserve, each read back and compared, then stop spiserve (QUIT=0 to leave it running). spiserve must
# already run on the Next: `ssh nextpi $(NEXTSPI) fs push`, then the owner runs .spiserve on the Next.
APP     ?= hello
DEVDIR  ?= C:/DEV
QUIT    ?= 1
NEXTSPI := /opt/nextpi/bin/nextspi

# Keep $(MAKE) on lines of its own: `make -n` runs any line containing $(MAKE), and must never push.
NXDEV_RSYNC := rsync -a --no-owner --no-group --delete --exclude __pycache__ $(NB_TOOLS)/nxdev/ nextpi:/opt/nextbox/nxdev/
RUN_T0      := $(BUILD)/run-next.t0
ELAPSED      = python3 -c 'import sys, time; print("run-next $(APP): %.1f s, %s" % (time.time() - float(open(sys.argv[1]).read()), sys.argv[2]))' $(RUN_T0)

nxdev-deploy:
	ssh nextpi 'mkdir -p /opt/nextbox'
	$(NXDEV_RSYNC)

run-next:
	@mkdir -p $(BUILD) && python3 -c 'import time; print(time.time())' > $(RUN_T0)
	$(or $(NB_NEXT_APP_$(APP)),$(NB_NEXT_MAKE) $(APP))
	$(NXDEV_RSYNC)
	scp -q $(BUILD)/next/$(APP).nex nextpi:/tmp/$(APP).nex
	@ssh nextpi python3 /opt/nextbox/nxdev/nxdev.py push /tmp/$(APP).nex || { $(ELAPSED) FAILED; exit 1; }
	@$(ELAPSED) ok

install-launcher:
	$(NB_NEXT_MAKE) nbdev hello
	scp -q $(BUILD)/next/nbdev.nex $(BUILD)/next/hello.nex nextpi:/tmp/
	@ssh nextpi '$(NEXTSPI) fs ping' || { echo "spiserve not running: ssh nextpi $(NEXTSPI) fs push, then run .spiserve on the Next"; exit 1; }
	-ssh nextpi '$(NEXTSPI) fs mkdir $(DEVDIR)'
	ssh nextpi 'set -e; for f in nbdev hello; do \
	  $(NEXTSPI) fs put /tmp/$$f.nex $(DEVDIR)/$$f.nex; rm -f /tmp/$$f.chk; \
	  $(NEXTSPI) fs get $(DEVDIR)/$$f.nex /tmp/$$f.chk; cmp /tmp/$$f.nex /tmp/$$f.chk; rm -f /tmp/$$f.chk; \
	  echo "$$f.nex installed and verified in $(DEVDIR)"; done'
	@if [ "$(QUIT)" != 0 ]; then ssh nextpi '$(NEXTSPI) fs quit'; fi
	@echo "start $(DEVDIR)/nbdev.nex on the Next (Browser), then: make run-next APP=hello"

# sd-put FILE=build/next/x.nex DEST=C:/NEXTBOX/x.nex: put one file on the Next's card through spiserve, as
# install-launcher does: DEST's folder made (an error, e.g. that it is there already, is ignored), the file put, read
# back and compared, then spiserve stopped (QUIT=0 leaves it running). spiserve must already run on the Next.
sd-put:
	@test -n "$(FILE)" && test -n "$(DEST)" || { echo 'usage: make sd-put FILE=<path> DEST=C:/NEXTBOX/<name> [QUIT=0]'; exit 2; }
	@test -f "$(FILE)" || { echo "sd-put: no file $(FILE)"; exit 1; }
	@ssh nextpi '$(NEXTSPI) fs ping' || { echo "spiserve not running: ssh nextpi $(NEXTSPI) fs push, then run .spiserve on the Next"; exit 1; }
	scp -q "$(FILE)" nextpi:/tmp/sd-put.bin
	-ssh nextpi '$(NEXTSPI) fs mkdir "$(patsubst %/,%,$(dir $(DEST)))"'
	ssh nextpi 'set -e; $(NEXTSPI) fs put /tmp/sd-put.bin "$(DEST)"; rm -f /tmp/sd-put.chk; \
	  $(NEXTSPI) fs get "$(DEST)" /tmp/sd-put.chk; cmp /tmp/sd-put.bin /tmp/sd-put.chk; \
	  rm -f /tmp/sd-put.bin /tmp/sd-put.chk; echo "$(DEST) put and verified"'
	@if [ "$(QUIT)" != 0 ]; then ssh nextpi '$(NEXTSPI) fs quit'; fi

# DeZog on the Next (task 9). dzrp: copy nxdev to the Pi and run `nxdev dzrp` there on 127.0.0.1:$(DZRP_PORT),
# with an ssh tunnel from the same port on the Mac, so DeZog connects to 127.0.0.1:$(DZRP_PORT) (VS Code
# launch config "KS3 (DZRP)"). The app must be running (make run-next). Ctrl-C, closing the terminal or
# killing ssh stops the server, which first restores breakpoint bytes and resumes the CPU: -tt always
# gives the remote side a pty (SIGHUP when ssh goes), and the bridge also stops at EOF on its stdin.
# Without a terminal, keep stdin open: `tail -f /dev/null | make dzrp` (kill the pipeline to stop).
# dzrp-bench: measure breakpoint method A on the running app without DeZog: `make dzrp-bench APP=spike` breaks on
# that app's frames++, found in $(BUILD)/next/$(APP).c.lis and .map by tools/nxdev/benchaddr.py (hello: 0x96F6,
# IX-4; spike: IX-5). Without a build of APP it falls back to hello's values. BENCH_ADDR/BENCH_ARGS override.
DZRP_PORT ?= 11000
DZRP_ARGS ?= -v
BENCH_SPEC  = $(shell python3 $(NB_TOOLS)/nxdev/benchaddr.py $(BUILD)/next/$(APP) 2>/dev/null)
BENCH_ADDR ?= $(or $(word 1,$(BENCH_SPEC)),0x96F6)
BENCH_HITS ?= 1000
BENCH_ARGS ?= --counter-ix $(or $(word 2,$(BENCH_SPEC)),-4)

dzrp:
	$(NXDEV_RSYNC)
	ssh -tt -o ExitOnForwardFailure=yes -L $(DZRP_PORT):127.0.0.1:$(DZRP_PORT) nextpi \
	  python3 /opt/nextbox/nxdev/nxdev.py dzrp --host 127.0.0.1 --port $(DZRP_PORT) $(DZRP_ARGS)

dzrp-bench:
	$(NXDEV_RSYNC)
	ssh -tt nextpi python3 /opt/nextbox/nxdev/bpbench.py --addr $(BENCH_ADDR) --hits $(BENCH_HITS) $(BENCH_ARGS)

# smoke (task 14): end-to-end check of the Next -> Pi event path. Needs the spike app running (make run-next
# APP=spike) and the daemon attached in attach mode (NEXTBOXD_ARGS empty). tools/smoke.py, run on the Pi, checks
# attached=1 in the daemon's stats, plays a 4-bar four-track loop (about 7 s, 216 note-on/off events) into the NBNX
# event ring as the Z80 would, waits 3 s and checks events +216, xruns=0, ev_dropped=0. Prints "smoke OK" or the
# failing counter (exit 1).
# Nobody may play keys on the Next while it runs: only the Z80 writes the ring head normally.
# SMOKE_ARGS passes options to smoke.py, e.g. SMOKE_ARGS="--d2 0x60" (the data2 of every event: smoke.py --help); a
# module may give it a default for its engine.
# welcome: after a soft reset the Next stops at the NextZXOS Welcome screen; this presses SPACE from the Pi and waits
# for the dev launcher. RESET=1 soft-resets first.
RESET ?= 0

smoke:
	$(NXDEV_RSYNC)
	scp -q $(NB_TOOLS)/smoke.py nextpi:/opt/nextbox/smoke.py
	ssh nextpi python3 /opt/nextbox/smoke.py $(SMOKE_ARGS)

# tune: plays a Standard MIDI File on the app's four tracks through the event ring (tools/tune.py, run on the Pi,
# with smoke.py next to it). FILE is the .mid on this machine; TUNE_ARGS passes options, e.g.
# TUNE_ARGS="--map 1:0,2:1,10:3 --transpose -12 --length 60" (tune.py --help). Ctrl-C stops and lets the notes go.
# Channel list only, no Pi needed: python3 platform/tools/tune.py --list song.mid. Nobody plays keys while it runs.
TUNE_ARGS ?=
tune:
	@test -n "$(FILE)" || { echo 'usage: make tune FILE=song.mid [TUNE_ARGS="--map 1:0,10:3 ..."]'; exit 2; }
	$(NXDEV_RSYNC)
	scp -q $(NB_TOOLS)/smoke.py $(NB_TOOLS)/tune.py nextpi:/opt/nextbox/
	scp -q "$(FILE)" nextpi:/tmp/tune.mid
	ssh -tt nextpi python3 /opt/nextbox/tune.py /tmp/tune.mid $(TUNE_ARGS)

# kbdcheck (Plan 2 task 6): the result of the kbdtest app (make run-next APP=kbdtest), read from the Pi by
# tools/kbdcheck.py. Prints "kbdtest OK n/n" or the first failing case (exit 1).
kbdcheck:
	$(NXDEV_RSYNC)
	scp -q $(NB_TOOLS)/kbdcheck.py nextpi:/opt/nextbox/kbdcheck.py
	ssh nextpi python3 /opt/nextbox/kbdcheck.py

# ghostcheck (Plan 5a task 1): which keys the keyboard reports ghost for a list of key combinations. APP is running on
# the Next (make run-next APP=...); the Mac shows the keys to hold and prints a table (tools/ghostcheck.py, run on the
# Pi with the build's map). GHOST_ARGS passes options, e.g. GHOST_ARGS="--combos 9+1+2,0+Q" or "--dump".
ghostcheck:
	@test -f $(BUILD)/next/$(APP).map || { echo "ghostcheck: no $(BUILD)/next/$(APP).map: make run-next APP=$(APP) first"; exit 1; }
	$(NXDEV_RSYNC)
	scp -q $(NB_TOOLS)/ghostcheck.py $(BUILD)/next/$(APP).map nextpi:/opt/nextbox/
	ssh -tt nextpi python3 /opt/nextbox/ghostcheck.py --map /opt/nextbox/$(APP).map $(GHOST_ARGS)

# filecheck (Plan 4 task 1): the result of the filespike app (make run-next APP=filespike), read from the Pi by
# tools/filecheck.py, with nextboxd's stats and log. Prints each step, the longest calls, the screen check and the
# link, then "filecheck OK" or what failed (exit 1).
filecheck:
	$(NXDEV_RSYNC)
	scp -q $(NB_TOOLS)/filecheck.py nextpi:/opt/nextbox/filecheck.py
	ssh nextpi python3 /opt/nextbox/filecheck.py

welcome:
	$(NXDEV_RSYNC)
	ssh nextpi python3 /opt/nextbox/nxdev/nxdev.py welcome $(if $(filter 1,$(RESET)),--reset)

# latency (Plan 3 task 4): the key-to-sound figures nextboxd keeps (k2s_us_max, k2s_us_avg), read over ssh for
# SECONDS (default 120) while someone plays notes on the Next. Prints the figures and the budget; always exit 0.
SECONDS ?= 120

latency:
	python3 $(NB_TOOLS)/latency.py --seconds $(SECONDS)
