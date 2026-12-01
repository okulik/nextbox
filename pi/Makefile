SLOOP ?= ../third_party/sloop-fm1
GEN   ?= ../build/gen

HOSTCC    ?= cc
HOSTFLAGS := -O2 -w -ffp-contract=off -I$(GEN) -I$(SLOOP)/firmware/src
HOSTDIR   := ../build/host

.PHONY: test test-core
test: test-core

$(HOSTDIR)/test_core: tests/test_core.c tests/t.h tests/fresh.h src/sloop_core.c src/sloop_core.h
	@mkdir -p $(HOSTDIR)
	$(HOSTCC) $(HOSTFLAGS) -o $@ tests/test_core.c src/sloop_core.c -lm

$(HOSTDIR)/test_stats: tests/test_stats.c tests/t.h src/stats.c src/stats.h
	@mkdir -p $(HOSTDIR)
	$(HOSTCC) $(HOSTFLAGS) -o $@ tests/test_stats.c src/stats.c -lpthread

$(HOSTDIR)/test_demo: tests/test_demo.c tests/t.h tests/fresh.h src/demo.c src/demo.h src/sloop_core.c src/sloop_core.h src/stats.h
	@mkdir -p $(HOSTDIR)
	$(HOSTCC) $(HOSTFLAGS) -o $@ tests/test_demo.c src/demo.c src/sloop_core.c -lm

test-core: $(HOSTDIR)/test_core $(HOSTDIR)/test_stats $(HOSTDIR)/test_demo
	$(HOSTDIR)/test_core
	$(HOSTDIR)/test_stats
	$(HOSTDIR)/test_demo

# sloopd on the Mac (null audio back-end), for the demo and Task 11's host run.
$(HOSTDIR)/sloopd: src/sloopd.c src/demo.c src/stats.c src/audio_null.c src/sloop_core.c src/*.h
	@mkdir -p $(HOSTDIR)
	$(HOSTCC) $(HOSTFLAGS) -o $@ src/sloopd.c src/demo.c src/stats.c src/audio_null.c src/sloop_core.c -lm -lpthread

.PHONY: host-sloopd
host-sloopd: $(HOSTDIR)/sloopd

# Cross build, run inside the pi-build container (see top-level `make pi`).
SLOOPD_VERSION ?= unknown
PIDIR    := ../build/pi
CROSSFLAGS := -g -mcpu=arm1176jzf-s -mfpu=vfp -mfloat-abi=hard -O2 -ffp-contract=off -w \
  -I$(GEN) -I$(SLOOP)/firmware/src -DSLOOPD_VERSION='"$(SLOOPD_VERSION)"'

.PHONY: cross
cross:
	@mkdir -p $(PIDIR)
	$(CC) $(CROSSFLAGS) -o $(PIDIR)/sloopd src/sloopd.c src/demo.c src/stats.c src/audio_alsa.c src/sloop_core.c -lm -lasound -lpthread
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
	$(CC) $(BENCHFLAGS) $(BENCHEXTRA) -o $(BENCHDIR)/regress $(BENCHDIR)/regress_ns.c -lm -lpthread
	$(CC) $(BENCHFLAGS) $(BENCHEXTRA) -o $(BENCHDIR)/test_core tests/test_core.c src/sloop_core.c -lm
