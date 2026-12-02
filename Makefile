SLOOP := third_party/sloop-fm1
GEN   := build/gen
export SLOOP GEN

ABS_SLOOP := $(abspath $(SLOOP))
ABS_GEN   := $(abspath $(GEN))
HEADERS   := $(addprefix $(GEN)/,felucca_tables.h felucca_samples.h felucca_drumkits.h felucca_fm6.h)

.PHONY: all gen test clean pi pi-image run-pi bench-pi bench-pi-fetch pi-gdbserver-install debug-pi debug-pi-batch pi-deploy-debug \
        nxdev-deploy run-next install-launcher dzrp dzrp-bench smoke welcome

all: gen

gen: $(HEADERS)

$(GEN)/felucca_tables.h:    $(SLOOP)/tools/gen_tables.py
$(GEN)/felucca_samples.h:   $(SLOOP)/tools/gen_samples.py
$(GEN)/felucca_drumkits.h:  $(SLOOP)/tools/gen_drumkits.py
$(GEN)/felucca_fm6.h:       $(SLOOP)/tools/gen_fm6_patches.py

$(GEN)/felucca_tables.h:   SCRIPT := gen_tables.py
$(GEN)/felucca_samples.h:  SCRIPT := gen_samples.py
$(GEN)/felucca_drumkits.h: SCRIPT := gen_drumkits.py
$(GEN)/felucca_fm6.h:      SCRIPT := gen_fm6_patches.py

$(HEADERS):
	@mkdir -p $(GEN)
	cd $(ABS_SLOOP) && python3 tools/$(SCRIPT) $(ABS_GEN)/$(notdir $@)

# Later tasks append host test steps here (C tests via pi/Makefile, Python via unittest).
# next/tests: the Next app's portable C (evring.c), built with the host cc.
NEXT_TESTS := build/host/test_evring

build/host/test_evring: next/tests/test_evring.c next/common/evring.c next/common/evring.h proto/slnx.h pi/tests/t.h
	@mkdir -p $(@D)
	cc -O2 -Wall -Wextra -Werror -o $@ next/tests/test_evring.c

test: gen $(NEXT_TESTS)
	$(MAKE) -C pi test SLOOP=$(ABS_SLOOP) GEN=$(ABS_GEN)
	@for t in $(NEXT_TESTS); do $$t || exit 1; done
	@if [ -d tools/nxdev/tests ]; then python3 -m unittest discover -s tools/nxdev/tests -t tools/nxdev; fi
	python3 -m unittest discover -s tools/lint/tests -t tools/lint

include mk/lint.mk

IMAGE := sloopnext/pi-build:3.23
VERSION := $(shell git describe --always --dirty 2>/dev/null || echo unknown)
FOLLOW ?= 1

pi-image:
	@docker image inspect $(IMAGE) >/dev/null 2>&1 || \
	  docker build --platform linux/arm/v6 -t $(IMAGE) -f docker/pi-build.Dockerfile docker

pi: gen pi-image
	docker run --rm --platform linux/arm/v6 -v $(CURDIR):/src -w /src $(IMAGE) \
	  make -C pi cross SLOOP=/src/$(SLOOP) GEN=/src/$(GEN) SLOOPD_VERSION='$(VERSION)'

run-pi: pi
	ssh nextpi 'date -s @$(shell date +%s) >/dev/null && mkdir -p /opt/sloopd'
	rsync -a --no-owner --no-group build/pi/sloopd.stripped nextpi:/opt/sloopd/sloopd
	@if [ -d tools/nxdev ]; then rsync -a --no-owner --no-group --delete --exclude __pycache__ tools/nxdev/ nextpi:/opt/sloopd/nxdev/; fi
	rsync -a --no-owner --no-group pi/init.d/sloopd nextpi:/etc/init.d/sloopd
	ssh nextpi chmod 755 /etc/init.d/sloopd /opt/sloopd/sloopd
	ssh nextpi 'test -e /etc/conf.d/sloopd || printf "# SLOOPD_ARGS=\"--demo\"\n" > /etc/conf.d/sloopd; touch /var/log/sloopd.log'
	-ssh nextpi rc-service sloopd restart
	@if [ "$(FOLLOW)" != 0 ]; then ssh nextpi tail -n 20 -f /var/log/sloopd.log; fi

# Spike 1a. bench-pi: cross-build in the container, copy to /tmp/bench on the Pi, run test_core, and start
# regress DETACHED (it takes a long time on a Pi Zero). bench-pi-fetch: pull regress.out back once it has
# printed EXIT=; run it again until it succeeds.
bench-pi: gen pi-image
	docker run --rm --platform linux/arm/v6 -v $(CURDIR):/src -w /src $(IMAGE) \
	  make -C pi bench-cross SLOOP=/src/$(SLOOP) GEN=/src/$(GEN)
	ssh nextpi 'mkdir -p /tmp/bench && rm -f /tmp/bench/regress.out'
	scp build/bench/regress build/bench/test_core $(SLOOP)/tests/golden.txt $(SLOOP)/tests/cpu_baseline.txt nextpi:/tmp/bench/
	ssh nextpi '/tmp/bench/test_core' | tee build/bench/test_core.out
	ssh nextpi 'cd /tmp/bench && nohup sh -c "CPU_NS=1 VERBOSE=1 JOBS=1 ./regress golden.txt cpu_baseline.txt > regress.out 2>&1; echo EXIT=\$$? >> regress.out" >/dev/null 2>&1 &'

bench-pi-fetch:
	ssh nextpi 'grep -q ^EXIT= /tmp/bench/regress.out'
	scp nextpi:/tmp/bench/regress.out build/bench/regress.out
	python3 tools/spikes/cpu_report.py build/bench/regress.out

# gdb. pi-gdbserver-install: one-time install of gdbserver on the Pi (no internet there) and the sysroot.
# debug-pi: deploy, then gdb on the Mac runs gdbserver on the Pi through ssh (`target remote | ssh ...`).
# ARGS are sloopd's arguments. No TCP port is used (the Homebrew gdb gets "No route to host" to 10.55.0.2
# directly, likely macOS local-network privacy), so no gdbserver is left running when gdb exits.
# debug-pi-batch: the same, non-interactive: BREAK=sloopd.c:12 prints the stop, a backtrace and source.
ARGS ?= --version
BREAK ?= main
GDB ?= gdb
GDBFLAGS = -x tools/pi/gdbinit -ex 'set substitute-path /src $(CURDIR)' -ex 'file build/pi/sloopd' \
  -ex 'target remote | ssh nextpi gdbserver - /opt/sloopd/sloopd $(ARGS)'

pi-gdbserver-install:
	tools/pi/fetch-apks.sh

pi-deploy-debug: pi
	ssh nextpi 'mkdir -p /opt/sloopd; rc-service sloopd stop >/dev/null 2>&1; true'
	rsync -a --no-owner --no-group build/pi/sloopd.stripped nextpi:/opt/sloopd/sloopd

debug-pi: pi-deploy-debug
	$(GDB) $(GDBFLAGS)

debug-pi-batch: pi-deploy-debug
	$(GDB) -batch $(GDBFLAGS) -ex 'break $(BREAK)' -ex continue -ex bt -ex list -ex kill

# Next dev loop (task 8). nxdev-deploy: copy tools/nxdev to the Pi.
# run-next APP=hello: build the app, copy it to the Pi and load it through the resident launcher
# (sloopdev.nex, which must be running on the Next) with `nxdev push`; prints the elapsed time.
# install-launcher: put sloopdev.nex and hello.nex on the Next's card in $(DEVDIR) through AlpineNext's
# spiserve, each read back and compared, then stop spiserve (QUIT=0 to leave it running). spiserve must
# already run on the Next: `ssh nextpi $(NEXTSPI) fs push`, then the owner runs .spiserve on the Next.
APP     ?= hello
DEVDIR  ?= C:/DEV
QUIT    ?= 1
NEXTSPI := /opt/nextpi/bin/nextspi

# Keep $(MAKE) on lines of its own: `make -n` runs any line containing $(MAKE), and must never push.
NXDEV_RSYNC := rsync -a --no-owner --no-group --delete --exclude __pycache__ tools/nxdev/ nextpi:/opt/sloopd/nxdev/
RUN_T0      := build/run-next.t0
ELAPSED      = python3 -c 'import sys, time; print("run-next $(APP): %.1f s, %s" % (time.time() - float(open(sys.argv[1]).read()), sys.argv[2]))' $(RUN_T0)

nxdev-deploy:
	ssh nextpi 'mkdir -p /opt/sloopd'
	$(NXDEV_RSYNC)

run-next:
	@mkdir -p build && python3 -c 'import time; print(time.time())' > $(RUN_T0)
	$(MAKE) --no-print-directory -C next $(APP)
	$(NXDEV_RSYNC)
	scp -q build/next/$(APP).nex nextpi:/tmp/$(APP).nex
	@ssh nextpi python3 /opt/sloopd/nxdev/nxdev.py push /tmp/$(APP).nex || { $(ELAPSED) FAILED; exit 1; }
	@$(ELAPSED) ok

install-launcher:
	$(MAKE) --no-print-directory -C next sloopdev hello
	scp -q build/next/sloopdev.nex build/next/hello.nex nextpi:/tmp/
	@ssh nextpi '$(NEXTSPI) fs ping' || { echo "spiserve not running: ssh nextpi $(NEXTSPI) fs push, then run .spiserve on the Next"; exit 1; }
	-ssh nextpi '$(NEXTSPI) fs mkdir $(DEVDIR)'
	ssh nextpi 'set -e; for f in sloopdev hello; do \
	  $(NEXTSPI) fs put /tmp/$$f.nex $(DEVDIR)/$$f.nex; rm -f /tmp/$$f.chk; \
	  $(NEXTSPI) fs get $(DEVDIR)/$$f.nex /tmp/$$f.chk; cmp /tmp/$$f.nex /tmp/$$f.chk; rm -f /tmp/$$f.chk; \
	  echo "$$f.nex installed and verified in $(DEVDIR)"; done'
	@if [ "$(QUIT)" != 0 ]; then ssh nextpi '$(NEXTSPI) fs quit'; fi
	@echo "start $(DEVDIR)/sloopdev.nex on the Next (Browser), then: make run-next APP=hello"

# DeZog on the Next (task 9). dzrp: copy nxdev to the Pi and run `nxdev dzrp` there on 127.0.0.1:$(DZRP_PORT),
# with an ssh tunnel from the same port on the Mac, so DeZog connects to 127.0.0.1:$(DZRP_PORT) (VS Code
# launch config "KS3 (DZRP)"). The app must be running (make run-next). Ctrl-C, closing the terminal or
# killing ssh stops the server, which first restores breakpoint bytes and resumes the CPU: -tt always
# gives the remote side a pty (SIGHUP when ssh goes), and the bridge also stops at EOF on its stdin.
# Without a terminal, keep stdin open: `tail -f /dev/null | make dzrp` (kill the pipeline to stop).
# dzrp-bench: measure breakpoint method A on the running app without DeZog: `make dzrp-bench APP=spike` breaks on
# that app's frames++, found in build/next/$(APP).c.lis and .map by tools/nxdev/benchaddr.py (hello: 0x96F6, IX-4;
# spike: IX-5). Without a build of APP it falls back to hello's values. BENCH_ADDR/BENCH_ARGS override.
DZRP_PORT ?= 11000
DZRP_ARGS ?= -v
BENCH_SPEC  = $(shell python3 tools/nxdev/benchaddr.py build/next/$(APP) 2>/dev/null)
BENCH_ADDR ?= $(or $(word 1,$(BENCH_SPEC)),0x96F6)
BENCH_HITS ?= 1000
BENCH_ARGS ?= --counter-ix $(or $(word 2,$(BENCH_SPEC)),-4)

dzrp:
	$(NXDEV_RSYNC)
	ssh -tt -o ExitOnForwardFailure=yes -L $(DZRP_PORT):127.0.0.1:$(DZRP_PORT) nextpi \
	  python3 /opt/sloopd/nxdev/nxdev.py dzrp --host 127.0.0.1 --port $(DZRP_PORT) $(DZRP_ARGS)

dzrp-bench:
	$(NXDEV_RSYNC)
	ssh -tt nextpi python3 /opt/sloopd/nxdev/bpbench.py --addr $(BENCH_ADDR) --hits $(BENCH_HITS) $(BENCH_ARGS)

# smoke (task 14): end-to-end check of the Next -> Pi event path. Needs the spike app running (make run-next
# APP=spike) and sloopd attached in attach mode (SLOOPD_ARGS empty). tools/smoke.py, run on the Pi, checks
# attached=1 in sloopd's stats, writes 16 note-on/off events into the SLNX event ring as the Z80 would, waits 3 s
# and checks events +16, xruns=0, ev_dropped=0. Prints "smoke OK" or the failing counter (exit 1).
# Nobody may play keys on the Next while it runs: only the Z80 writes the ring head normally.
# welcome: after a soft reset the Next stops at the NextZXOS Welcome screen; this presses SPACE from the Pi and waits
# for the dev launcher. RESET=1 soft-resets first.
RESET ?= 0

smoke:
	$(NXDEV_RSYNC)
	scp -q tools/smoke.py nextpi:/opt/sloopd/smoke.py
	ssh nextpi python3 /opt/sloopd/smoke.py

welcome:
	$(NXDEV_RSYNC)
	ssh nextpi python3 /opt/sloopd/nxdev/nxdev.py welcome $(if $(filter 1,$(RESET)),--reset)

clean:
	rm -rf build
