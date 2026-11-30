SLOOP ?= ../third_party/sloop-fm1
GEN   ?= ../build/gen

HOSTCC    ?= cc
HOSTFLAGS := -O2 -w -ffp-contract=off -I$(GEN) -I$(SLOOP)/firmware/src
HOSTDIR   := ../build/host

.PHONY: test test-core
test: test-core

$(HOSTDIR)/test_core: tests/test_core.c tests/t.h src/sloop_core.c src/sloop_core.h
	@mkdir -p $(HOSTDIR)
	$(HOSTCC) $(HOSTFLAGS) -o $@ tests/test_core.c src/sloop_core.c -lm

test-core: $(HOSTDIR)/test_core
	$(HOSTDIR)/test_core
