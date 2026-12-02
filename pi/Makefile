SLOOP ?= ../third_party/sloop-fm1
GEN   ?= ../build/gen

# Warnings are on for our own C. Only SLOOP's sources (pulled in by src/sloop_core.c, which includes SLOOP's
# firmware/host/preview.c) are built with -w, as a separate object: they are upstream code we don't change.
WARN      := -Wall -Wextra -Werror
HOSTCC    ?= cc
HOSTBASE  := -O2 -ffp-contract=off -I$(GEN) -I$(SLOOP)/firmware/src
HOSTFLAGS := $(HOSTBASE) $(WARN)
HOSTDIR   := ../build/host
HOSTCORE  := $(HOSTDIR)/sloop_core.o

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

test-core: $(HOSTDIR)/test_core $(HOSTDIR)/test_stats $(HOSTDIR)/test_demo $(HOSTDIR)/test_pidbg $(HOSTDIR)/test_mailbox $(HOSTDIR)/test_evq $(HOSTDIR)/test_gov
	$(HOSTDIR)/test_core
	$(HOSTDIR)/test_stats
	$(HOSTDIR)/test_demo
	$(HOSTDIR)/test_pidbg
	$(HOSTDIR)/test_mailbox
	$(HOSTDIR)/test_evq
	$(HOSTDIR)/test_gov

# sloopd on the Mac (null audio back-end), for the demo and Task 11's host run.
SLOOPD_LINK_SRC := src/mailbox.c src/link_spi.c src/link_loopback.c src/spilock.c src/spidev.c src/pidbg.c
$(HOSTDIR)/sloopd: src/sloopd.c src/demo.c src/stats.c src/audio_null.c $(HOSTCORE) $(SLOOPD_LINK_SRC) src/*.h ../proto/slnx.h
	@mkdir -p $(HOSTDIR)
	$(HOSTCC) $(HOSTFLAGS) -o $@ src/sloopd.c src/demo.c src/stats.c src/audio_null.c $(HOSTCORE) $(SLOOPD_LINK_SRC) -lm -lpthread

.PHONY: host-sloopd
host-sloopd: $(HOSTDIR)/sloopd

# Cross build, run inside the pi-build container (see top-level `make pi`).
SLOOPD_VERSION ?= unknown
PIDIR    := ../build/pi
CROSSBASE  := -g -mcpu=arm1176jzf-s -mfpu=vfp -mfloat-abi=hard -O2 -ffp-contract=off \
  -I$(GEN) -I$(SLOOP)/firmware/src
CROSSFLAGS := $(CROSSBASE) $(WARN) -DSLOOPD_VERSION='"$(SLOOPD_VERSION)"'

.PHONY: cross
cross:
	@mkdir -p $(PIDIR)
	$(CC) $(CROSSBASE) -w -c -o $(PIDIR)/sloop_core.o src/sloop_core.c
	$(CC) $(CROSSFLAGS) -o $(PIDIR)/sloopd src/sloopd.c src/demo.c src/stats.c src/audio_alsa.c $(PIDIR)/sloop_core.o $(SLOOPD_LINK_SRC) -lm -lasound -lpthread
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
