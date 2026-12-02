SLOOP ?= ../third_party/sloop-fm1
GEN   ?= ../build/gen

# Warnings are on for our own C. Only SLOOP's sources (pulled in by src/sloop_core.c, which includes SLOOP's
# firmware/host/preview.c) are built with -w, as a separate object: they are upstream code we don't change.
WARN      := -Wall -Wextra -Werror
HOSTCC    ?= cc
HOSTBASE  := -O2 -ffp-contract=off -I$(GEN) -I$(SLOOP)/firmware/src
HOSTFLAGS := $(HOSTBASE) $(WARN) -Isrc
HOSTDIR   := ../build/host
HOSTCORE  := $(HOSTDIR)/sloop_core.o

# The engine table, $(GEN)/nb_engines_<variant>.c, defines nb_engines[] (engine.h) from NB_ENGINES_<variant>:
# the engines that variant links, the first one the default. It is rewritten only when its text changes, so
# nothing rebuilds needlessly and a table from an older list cannot survive.
NB_ENGINES_sloopd  := sloop
NB_ENGINES_testeng := testeng

.PHONY: FORCE
$(GEN)/nb_engines_%.c: FORCE
	$(if $(NB_ENGINES_$*),,$(error no NB_ENGINES_$* list for $@))
	@mkdir -p $(@D)
	@{ echo '#include "engine.h"'; \
	   for n in $(NB_ENGINES_$*); do echo "extern const engine_t $${n}_engine;"; done; \
	   printf 'const engine_t *const nb_engines[] = {'; \
	   for n in $(NB_ENGINES_$*); do printf ' &%s_engine,' $$n; done; \
	   echo ' NULL };'; } > $@.tmp
	@if cmp -s $@.tmp $@; then rm -f $@.tmp; else mv $@.tmp $@; fi

$(HOSTCORE): src/sloop_core.c src/sloop_core.h
	@mkdir -p $(HOSTDIR)
	$(HOSTCC) $(HOSTBASE) -w -c -o $@ src/sloop_core.c

.PHONY: test test-core
test: test-core

$(HOSTDIR)/test_core: tests/test_core.c tests/t.h tests/fresh.h $(HOSTCORE) src/sloop_core.h
	@mkdir -p $(HOSTDIR)
	$(HOSTCC) $(HOSTFLAGS) -o $@ tests/test_core.c $(HOSTCORE) -lm

$(HOSTDIR)/test_stats: tests/test_stats.c tests/t.h src/stats.c src/stats.h
	@mkdir -p $(HOSTDIR)
	$(HOSTCC) $(HOSTFLAGS) -o $@ tests/test_stats.c src/stats.c -lpthread

$(HOSTDIR)/test_demo: tests/test_demo.c tests/t.h tests/fresh.h src/demo.c src/demo.h $(HOSTCORE) src/sloop_core.h src/stats.h
	@mkdir -p $(HOSTDIR)
	$(HOSTCC) $(HOSTFLAGS) -o $@ tests/test_demo.c src/demo.c $(HOSTCORE) -lm

$(HOSTDIR)/test_pidbg: tests/test_pidbg.c tests/t.h src/pidbg.c src/pidbg.h
	@mkdir -p $(HOSTDIR)
	$(HOSTCC) $(HOSTFLAGS) -o $@ tests/test_pidbg.c src/pidbg.c

MAILBOX_SRC := src/mailbox.c src/link_loopback.c src/spilock.c
$(HOSTDIR)/test_mailbox: tests/test_mailbox.c tests/t.h $(MAILBOX_SRC) src/mailbox.h src/link.h src/spilock.h src/pidbg.h ../proto/slnx.h
	@mkdir -p $(HOSTDIR)
	$(HOSTCC) $(HOSTFLAGS) -o $@ tests/test_mailbox.c $(MAILBOX_SRC)

$(HOSTDIR)/test_evq: tests/test_evq.c tests/t.h src/evq.h src/mailbox.h ../proto/slnx.h
	@mkdir -p $(HOSTDIR)
	$(HOSTCC) $(HOSTFLAGS) -o $@ tests/test_evq.c -lpthread

$(HOSTDIR)/test_gov: tests/test_gov.c tests/t.h src/gov.h
	@mkdir -p $(HOSTDIR)
	$(HOSTCC) $(HOSTFLAGS) -o $@ tests/test_gov.c

OPTS_SRC := src/nbopts.c src/nbopts.h src/engine.h src/stats.h
$(HOSTDIR)/test_opts: tests/test_opts.c tests/t.h tests/capture.h tests/parse.h tests/testeng.c $(OPTS_SRC)
	@mkdir -p $(HOSTDIR)
	$(HOSTCC) $(HOSTFLAGS) -o $@ tests/test_opts.c src/nbopts.c tests/testeng.c

SLOOP_ENGINE_SRC := src/engine_sloop.c src/demo.c
$(HOSTDIR)/test_sloop_opts: tests/test_sloop_opts.c tests/t.h tests/fresh.h tests/capture.h tests/parse.h $(OPTS_SRC) $(SLOOP_ENGINE_SRC) src/demo.h src/stats.c $(HOSTCORE) src/sloop_core.h
	@mkdir -p $(HOSTDIR)
	$(HOSTCC) $(HOSTFLAGS) -o $@ tests/test_sloop_opts.c src/nbopts.c $(SLOOP_ENGINE_SRC) src/stats.c $(HOSTCORE) -lm -lpthread

HOST_TESTS := test_core test_stats test_demo test_pidbg test_mailbox test_evq test_gov test_opts test_sloop_opts

# Then a short host run of each daemon variant; stderr goes to $(HOSTDIR)/*.log and is shown if the run fails.
# --sock: the default, /run/sloopd.sock, cannot be created on the Mac.
test-core: $(addprefix $(HOSTDIR)/,$(HOST_TESTS)) $(HOSTDIR)/sloopd $(HOSTDIR)/sloopd-testeng
	@for t in $(HOST_TESTS); do echo $(HOSTDIR)/$$t; $(HOSTDIR)/$$t || exit 1; done
	$(HOSTDIR)/sloopd-testeng --link loopback --device null --seconds 1 --sock $(HOSTDIR)/sloopd-testeng.sock \
	  2> $(HOSTDIR)/sloopd-testeng.log || { cat $(HOSTDIR)/sloopd-testeng.log; exit 1; }
	$(HOSTDIR)/sloopd --demo --device null --seconds 1 --sock $(HOSTDIR)/sloopd-demo.sock \
	  2> $(HOSTDIR)/sloopd-demo.log || { cat $(HOSTDIR)/sloopd-demo.log; exit 1; }

# sloopd on the Mac (null audio back-end), for the demo and Task 11's host run. DAEMON_SRC is the daemon with
# no engine; each variant adds its engines and its table.
SLOOPD_LINK_SRC := src/mailbox.c src/link_spi.c src/link_loopback.c src/spilock.c src/spidev.c src/pidbg.c
DAEMON_SRC := src/sloopd.c src/nbopts.c src/stats.c $(SLOOPD_LINK_SRC)
$(HOSTDIR)/sloopd: $(DAEMON_SRC) src/audio_null.c $(SLOOP_ENGINE_SRC) $(HOSTCORE) $(GEN)/nb_engines_sloopd.c src/*.h ../proto/slnx.h
	@mkdir -p $(HOSTDIR)
	$(HOSTCC) $(HOSTFLAGS) -o $@ $(DAEMON_SRC) src/audio_null.c $(SLOOP_ENGINE_SRC) $(HOSTCORE) $(GEN)/nb_engines_sloopd.c -lm -lpthread

# sloopd with only testeng, no SLOOP code: what the platform alone can build and run.
$(HOSTDIR)/sloopd-testeng: $(DAEMON_SRC) src/audio_null.c tests/testeng.c $(GEN)/nb_engines_testeng.c src/*.h ../proto/slnx.h
	@mkdir -p $(HOSTDIR)
	$(HOSTCC) $(HOSTFLAGS) -o $@ $(DAEMON_SRC) src/audio_null.c tests/testeng.c $(GEN)/nb_engines_testeng.c -lpthread

.PHONY: host-sloopd
host-sloopd: $(HOSTDIR)/sloopd

# Cross build, run inside the pi-build container (see top-level `make pi`).
SLOOPD_VERSION ?= unknown
PIDIR    := ../build/pi
CROSSBASE  := -g -mcpu=arm1176jzf-s -mfpu=vfp -mfloat-abi=hard -O2 -ffp-contract=off \
  -I$(GEN) -I$(SLOOP)/firmware/src
CROSSFLAGS := $(CROSSBASE) $(WARN) -Isrc -DSLOOPD_VERSION='"$(SLOOPD_VERSION)"'

.PHONY: cross
cross: $(GEN)/nb_engines_sloopd.c
	@mkdir -p $(PIDIR)
	$(CC) $(CROSSBASE) -w -c -o $(PIDIR)/sloop_core.o src/sloop_core.c
	$(CC) $(CROSSFLAGS) -o $(PIDIR)/sloopd $(DAEMON_SRC) src/audio_alsa.c $(SLOOP_ENGINE_SRC) $(PIDIR)/sloop_core.o $(GEN)/nb_engines_sloopd.c -lm -lasound -lpthread
	strip -o $(PIDIR)/sloopd.stripped $(PIDIR)/sloopd

# Spike 1a: SLOOP's regress (with a per-scenario `cpuns` line added to a COPY in build/bench, since
# stock VERBOSE prints ns for only a few CPU scenarios) and test_core, for the Pi. Run in the container.
BENCHDIR := ../build/bench
BENCHFLAGS := -mcpu=arm1176jzf-s -mfpu=vfp -mfloat-abi=hard -O2 -ffp-contract=off -w \
  -I$(GEN) -I$(SLOOP)/firmware/src -I$(SLOOP)/tests

.PHONY: bench-cross
bench-cross:
	@mkdir -p $(BENCHDIR)
	sed 's|j->r\.rel = rel;|j->r.rel = rel; if (getenv("CPU_NS")) printf("regress: cpuns %s %.1f\\n", j->name, j->r.ns);|' \
	  $(SLOOP)/tests/regress.c > $(BENCHDIR)/regress_ns.c
	@grep -q 'regress: cpuns' $(BENCHDIR)/regress_ns.c || \
	  { echo "bench-cross: the cpuns sed matched nothing in $(SLOOP)/tests/regress.c (did regress.c change?)"; exit 1; }
	$(CC) $(BENCHFLAGS) $(BENCHEXTRA) -o $(BENCHDIR)/regress $(BENCHDIR)/regress_ns.c -lm -lpthread
	$(CC) $(BENCHFLAGS) $(BENCHEXTRA) -c -o $(BENCHDIR)/sloop_core.o src/sloop_core.c
	$(CC) $(filter-out -w,$(BENCHFLAGS)) $(WARN) $(BENCHEXTRA) -o $(BENCHDIR)/test_core tests/test_core.c $(BENCHDIR)/sloop_core.o -lm
