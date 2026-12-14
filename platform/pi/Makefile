# SPDX-License-Identifier: MIT
# nextboxd and the platform's C tests. Run by the root Makefile and platform/Makefile (see platform/mk/pi.mk),
# which pass BUILD, NB_MOUNT (the top dir), NEXTBOXD_VERSION and the engines the firmware modules register
# (NB_ENGINES, NB_ENGINE_SRC, NB_ENGINE_OBJ, NB_ENGINE_CFLAGS). With no engines it builds only the platform:
# nextboxd-testeng.
BUILD       ?= $(abspath ../build)
NB_MOUNT    ?= $(abspath ..)
NB_PLATFORM := ..
include ../mk/defs.mk ../mk/pi.mk

NB_ENGINES       ?=
NB_ENGINE_SRC    ?=
NB_ENGINE_OBJ    ?=
NB_ENGINE_CFLAGS ?=

GEN       := $(BUILD)/gen
HOSTDIR   := $(BUILD)/host
PIDIR     := $(BUILD)/pi
HOSTCC    := $(NB_HOSTCC)
HOSTFLAGS := $(NB_HOSTBASE) $(NB_WARN) -Isrc

.PHONY: test host pi

# The engine table, $(GEN)/nb_engines_<variant>.c, defines nb_engines[] (engine.h) from NB_ENGINES_<variant>:
# the engines that variant links, the first one the default. It is rewritten only when its text changes, so
# nothing rebuilds needlessly and a table from an older list cannot survive. The temp file is the process's own:
# the host daemon's make and the Pi daemon's may write the table at once (make test pi).
NB_ENGINES_testeng := testeng
ifneq ($(NB_VARIANT),testeng)
NB_ENGINES_$(NB_VARIANT) := $(NB_ENGINES)
endif

.PHONY: FORCE
$(GEN)/nb_engines_%.c: FORCE
	$(if $(NB_ENGINES_$*),,$(error no NB_ENGINES_$* list for $@))
	@mkdir -p $(@D)
	@{ echo '#include "engine.h"'; \
	   for n in $(NB_ENGINES_$*); do echo "extern const engine_t $${n}_engine;"; done; \
	   printf 'const engine_t *const nb_engines[] = {'; \
	   for n in $(NB_ENGINES_$*); do printf ' &%s_engine,' $$n; done; \
	   echo ' NULL };'; } > $@.$$$$.tmp; \
	 if cmp -s $@.$$$$.tmp $@; then rm -f $@.$$$$.tmp; else mv -f $@.$$$$.tmp $@; fi

$(HOSTDIR)/test_stats: tests/test_stats.c tests/t.h src/stats.c src/stats.h
	@mkdir -p $(HOSTDIR)
	$(HOSTCC) $(HOSTFLAGS) -o $@ tests/test_stats.c src/stats.c -lpthread

$(HOSTDIR)/test_pidbg: tests/test_pidbg.c tests/t.h src/pidbg.c src/pidbg.h
	@mkdir -p $(HOSTDIR)
	$(HOSTCC) $(HOSTFLAGS) -o $@ tests/test_pidbg.c src/pidbg.c

MAILBOX_SRC := src/mailbox.c src/link_loopback.c src/spilock.c ../proto/crc32.c
$(HOSTDIR)/test_mailbox: tests/test_mailbox.c tests/t.h $(MAILBOX_SRC) src/mailbox.h src/link.h src/spilock.h src/pidbg.h ../proto/nbnx.h ../proto/crc32.h
	@mkdir -p $(HOSTDIR)
	$(HOSTCC) $(HOSTFLAGS) -DLINK_LOOPBACK_HOOK -o $@ tests/test_mailbox.c $(MAILBOX_SRC)

$(HOSTDIR)/test_evq: tests/test_evq.c tests/t.h src/evq.h src/mailbox.h ../proto/nbnx.h
	@mkdir -p $(HOSTDIR)
	$(HOSTCC) $(HOSTFLAGS) -o $@ tests/test_evq.c -lpthread

$(HOSTDIR)/test_cmdq: tests/test_cmdq.c tests/t.h src/cmdq.h src/stlock.h src/mailbox.h ../proto/nbnx.h
	@mkdir -p $(HOSTDIR)
	$(HOSTCC) $(HOSTFLAGS) -o $@ tests/test_cmdq.c -lpthread

$(HOSTDIR)/test_gov: tests/test_gov.c tests/t.h src/gov.h
	@mkdir -p $(HOSTDIR)
	$(HOSTCC) $(HOSTFLAGS) -o $@ tests/test_gov.c

OPTS_SRC := src/nbopts.c src/nbopts.h src/engine.h src/stats.h
$(HOSTDIR)/test_opts: tests/test_opts.c tests/t.h tests/capture.h tests/parse.h tests/testeng.c $(OPTS_SRC)
	@mkdir -p $(HOSTDIR)
	$(HOSTCC) $(HOSTFLAGS) -o $@ tests/test_opts.c src/nbopts.c tests/testeng.c

$(HOSTDIR)/test_onelock: tests/test_onelock.c tests/t.h src/onelock.c src/onelock.h
	@mkdir -p $(HOSTDIR)
	$(HOSTCC) $(HOSTFLAGS) -o $@ tests/test_onelock.c src/onelock.c

# DAEMON_SRC is the daemon with no engine; each variant adds its engines and its table.
LINK_SRC   := src/mailbox.c src/link_spi.c src/link_loopback.c src/spilock.c src/spidev.c src/pidbg.c ../proto/crc32.c
DAEMON_SRC := src/nextboxd.c src/nbopts.c src/onelock.c src/stats.c $(LINK_SRC)
DAEMON_DEP := $(DAEMON_SRC) $(wildcard src/*.h) ../proto/nbnx.h ../proto/crc32.h

# test_attach: the daemon's attach mode with no main (NB_NO_MAIN), on a loopback link, testeng and null audio.
$(HOSTDIR)/test_attach: tests/test_attach.c tests/t.h tests/capture.h tests/parse.h tests/testeng.c $(DAEMON_DEP) src/audio_null.c
	@mkdir -p $(HOSTDIR)
	$(HOSTCC) $(HOSTFLAGS) -DNB_NO_MAIN -o $@ tests/test_attach.c $(DAEMON_SRC) src/audio_null.c tests/testeng.c -lpthread

HOST_TESTS := test_stats test_pidbg test_mailbox test_evq test_cmdq test_gov test_opts test_onelock test_attach

# nextboxd-testeng: only the test engine, no module code. What the platform alone can build and run.
$(HOSTDIR)/nextboxd-testeng: $(DAEMON_DEP) src/audio_null.c tests/testeng.c $(GEN)/nb_engines_testeng.c
	@mkdir -p $(HOSTDIR)
	$(HOSTCC) $(HOSTFLAGS) -o $@ $(DAEMON_SRC) src/audio_null.c tests/testeng.c $(GEN)/nb_engines_testeng.c -lpthread

# nextboxd-<variant>: the modules' engines (their headers are taken from their sources' dirs).
ifneq ($(NB_VARIANT),testeng)
HOST_ENGINE_OBJ := $(addprefix $(HOSTDIR)/,$(NB_ENGINE_OBJ))
ENGINE_DEP := $(NB_ENGINE_SRC) $(HOST_ENGINE_OBJ) $(wildcard $(addsuffix *.h,$(sort $(dir $(NB_ENGINE_SRC)))))
$(NB_HOST_DAEMON): $(DAEMON_DEP) src/audio_null.c $(ENGINE_DEP) $(GEN)/nb_engines_$(NB_VARIANT).c
	@mkdir -p $(HOSTDIR)
	$(HOSTCC) $(HOSTFLAGS) $(NB_ENGINE_CFLAGS) -o $@ $(DAEMON_SRC) src/audio_null.c $(NB_ENGINE_SRC) $(HOST_ENGINE_OBJ) \
	  $(GEN)/nb_engines_$(NB_VARIANT).c -lm -lpthread
endif

host: $(HOSTDIR)/nextboxd-testeng $(NB_HOST_DAEMON)

# The platform's tests, then a short host run of nextboxd-testeng; stderr goes to $(HOSTDIR)/*.log and is shown
# if the run fails. --sock: the default, /run/nextboxd.sock, cannot be created on the Mac; the run is in $(HOSTDIR)
# so the socket's path stays short wherever the repo is (a socket path holds 104 bytes on macOS). The modules run
# their own variant in their tests.
test: $(addprefix $(HOSTDIR)/,$(HOST_TESTS)) host
	@for t in $(HOST_TESTS); do echo $(HOSTDIR)/$$t; $(HOSTDIR)/$$t || exit 1; done
	cd $(HOSTDIR) && ./nextboxd-testeng --link loopback --device null --seconds 1 --sock nextboxd-testeng.sock \
	  2> nextboxd-testeng.log || { cat nextboxd-testeng.log; exit 1; }

# The Pi daemon (`make pi`, platform/mk/pi.mk): one object per source in $(PIDIR)/obj, compiled by PI_CC (the
# Pi's build container at the top dir: every path relative to it), one link in this order (the daemon, ALSA audio,
# the engines, the modules' objects, the table) and a stripped copy. An object depends on its source and the headers
# it includes (the compiler's .d file, its top-relative paths made absolute here). The top-level makefile makes the
# generated headers and the modules' objects first.
NEXTBOXD_VERSION ?= unknown
PIOBJDIR := $(PIDIR)/obj
ifeq ($(NB_VARIANT),testeng)
PI_ENGINE_SRC := tests/testeng.c
else
PI_ENGINE_SRC := $(NB_ENGINE_SRC)
endif
PI_SRC := $(DAEMON_SRC) src/audio_alsa.c $(PI_ENGINE_SRC) $(GEN)/nb_engines_$(NB_VARIANT).c
PI_OBJ := $(foreach s,$(PI_SRC),$(PIOBJDIR)/$(basename $(notdir $(s))).o)
ifneq ($(words $(PI_OBJ)),$(words $(sort $(PI_OBJ))))
$(error two sources of the Pi daemon have the same name: $(PI_SRC))
endif
PI_LINK     := $(filter-out %/nb_engines_$(NB_VARIANT).o,$(PI_OBJ)) $(addprefix $(PIDIR)/,$(NB_ENGINE_OBJ)) \
  $(PIOBJDIR)/nb_engines_$(NB_VARIANT).o
PI_CFLAGS   := $(NB_CROSSBASE) $(NB_WARN) -I$(call pi_path,src) $(call pi_inc,$(NB_ENGINE_CFLAGS))
PI_DEPFLAGS := -MMD -MP
PI_VERSION_DEF := NEXTBOXD_VERSION
PI_LDFLAGS  := $(NB_CROSSBASE)
PI_LDLIBS   := -lm -lasound -lpthread

# What the files are built with, checked when this makefile is read for `pi` (pi_flags_check, platform/mk/pi.mk):
# another compile line (compiler, image tag, any flag, NB_ENGINE_CFLAGS included) removes every object; another
# version removes nextboxd.o and nbopts.o, which print it; another link line, list of objects or strip line removes
# the daemon and its stripped copy.
ifneq ($(filter pi,$(MAKECMDGOALS)),)
$(call pi_flags_check,$(PIOBJDIR)/cc.flags,$(PI_CC) $(PI_CFLAGS) $(PI_DEPFLAGS) -D$(PI_VERSION_DEF),$(PIOBJDIR)/*.o)
$(call pi_flags_check,$(PIOBJDIR)/version,$(NEXTBOXD_VERSION),$(PIOBJDIR)/nextboxd.o $(PIOBJDIR)/nbopts.o)
$(call pi_flags_check,$(PIDIR)/link.flags,$(PI_CC) $(PI_LDFLAGS) $(notdir $(PI_LINK)) $(PI_LDLIBS) $(PI_STRIP),\
  $(NB_PI_DAEMON) $(NB_PI_DAEMON).stripped)
endif

# pi_obj(source): its object. The container writes the .d file as .dt, with paths relative to the top dir.
define pi_obj
$(PIOBJDIR)/$(basename $(notdir $(1))).o: $(1)
	@mkdir -p $$(@D)
	$$(PI_CC) $$(PI_CFLAGS) $$(PI_VERSION) $$(PI_DEPFLAGS) -MT $$@ -MF $$(call pi_path,$$(@:.o=.dt)) -c \
	  -o $$(call pi_path,$$@) $$(call pi_path,$(1))
	@sed -E 's#(^| )([^ /\\])#\1$$(NB_MOUNT)/\2#g' $$(@:.o=.dt) > $$(@:.o=.d) && rm -f $$(@:.o=.dt)
endef
$(foreach s,$(PI_SRC),$(eval $(call pi_obj,$(s))))
-include $(PI_OBJ:.o=.d)

$(PIOBJDIR)/nextboxd.o $(PIOBJDIR)/nbopts.o: PI_VERSION = -D$(PI_VERSION_DEF)='"$(NEXTBOXD_VERSION)"'

$(NB_PI_DAEMON): $(PI_LINK)
	$(PI_CC) $(PI_LDFLAGS) -o $(call pi_path,$@) $(call pi_path,$(PI_LINK)) $(PI_LDLIBS)

$(NB_PI_DAEMON).stripped: $(NB_PI_DAEMON)
	$(PI_STRIP) -o $(call pi_path,$@) $(call pi_path,$<)

pi: $(NB_PI_DAEMON) $(NB_PI_DAEMON).stripped
