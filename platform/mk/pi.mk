# SPDX-License-Identifier: MIT
# nextboxd and the platform's C tests (rules.mk). The host daemons and tests are built with NB_HOSTCC, the Pi daemon
# with PI_CC (defs.mk). The modules' engines come from the module interface (platform/README.md): NB_ENGINES,
# NB_ENGINE_SRC (absolute paths), NB_ENGINE_OBJ (objects the module builds: $(HOSTDIR)/x.o and $(PIDIR)/x.o),
# NB_ENGINE_CFLAGS, NB_ENGINE_DEPS (made before any of it is compiled).
PSRC  := $(NB_PLATFORM)/pi/src
PTEST := $(NB_PLATFORM)/pi/tests
PROTO := $(NB_PLATFORM)/proto
PI_HOSTFLAGS := $(NB_HOSTBASE) $(NB_WARN) -I$(PSRC)

.PHONY: pi-test pi-image pi-image-tag pi

# $(call nb_engine_table,<variant>,<engines>): the rule of $(GEN)/nb_engines_<variant>.c, which defines nb_engines[]
# (engine.h): the engines that variant links, the first one the default. It is rewritten only when its text changes,
# so nothing rebuilds needlessly and a table from an older list cannot survive.
define nb_engine_table
$(GEN)/nb_engines_$(1).c: FORCE
	@mkdir -p $$(@D)
	@printf '%s\n' '#include "engine.h"' $(foreach n,$(2),'extern const engine_t $(n)_engine;') \
	  'const engine_t *const nb_engines[] = {$(foreach n,$(2), &$(n)_engine,) NULL };' > $$@.tmp
	@if cmp -s $$@.tmp $$@; then rm -f $$@.tmp; else mv -f $$@.tmp $$@; fi
endef
$(eval $(call nb_engine_table,testeng,testeng))
ifneq ($(NB_VARIANT),testeng)
$(eval $(call nb_engine_table,$(NB_VARIANT),$(NB_ENGINES)))
endif

$(HOSTDIR)/test_stats: $(PTEST)/test_stats.c $(PTEST)/t.h $(PSRC)/stats.c $(PSRC)/stats.h
	@mkdir -p $(@D)
	$(NB_HOSTCC) $(PI_HOSTFLAGS) -o $@ $(PTEST)/test_stats.c $(PSRC)/stats.c -lpthread

$(HOSTDIR)/test_pidbg: $(PTEST)/test_pidbg.c $(PTEST)/t.h $(PSRC)/pidbg.c $(PSRC)/pidbg.h
	@mkdir -p $(@D)
	$(NB_HOSTCC) $(PI_HOSTFLAGS) -o $@ $(PTEST)/test_pidbg.c $(PSRC)/pidbg.c

MAILBOX_SRC := $(PSRC)/mailbox.c $(PSRC)/link_loopback.c $(PSRC)/spilock.c $(PROTO)/crc32.c
$(HOSTDIR)/test_mailbox: $(PTEST)/test_mailbox.c $(PTEST)/t.h $(MAILBOX_SRC) $(PSRC)/mailbox.h $(PSRC)/link.h \
  $(PSRC)/spilock.h $(PSRC)/pidbg.h $(PROTO)/nbnx.h $(PROTO)/crc32.h
	@mkdir -p $(@D)
	$(NB_HOSTCC) $(PI_HOSTFLAGS) -DLINK_LOOPBACK_HOOK -o $@ $(PTEST)/test_mailbox.c $(MAILBOX_SRC)

$(HOSTDIR)/test_evq: $(PTEST)/test_evq.c $(PTEST)/t.h $(PSRC)/evq.h $(PSRC)/mailbox.h $(PROTO)/nbnx.h
	@mkdir -p $(@D)
	$(NB_HOSTCC) $(PI_HOSTFLAGS) -o $@ $(PTEST)/test_evq.c -lpthread

$(HOSTDIR)/test_cmdq: $(PTEST)/test_cmdq.c $(PTEST)/t.h $(PSRC)/cmdq.h $(PSRC)/stlock.h $(PSRC)/mailbox.h \
  $(PROTO)/nbnx.h
	@mkdir -p $(@D)
	$(NB_HOSTCC) $(PI_HOSTFLAGS) -o $@ $(PTEST)/test_cmdq.c -lpthread

$(HOSTDIR)/test_gov: $(PTEST)/test_gov.c $(PTEST)/t.h $(PSRC)/gov.h
	@mkdir -p $(@D)
	$(NB_HOSTCC) $(PI_HOSTFLAGS) -o $@ $(PTEST)/test_gov.c

$(HOSTDIR)/test_opts: $(PTEST)/test_opts.c $(PTEST)/t.h $(PTEST)/capture.h $(PTEST)/parse.h $(PTEST)/testeng.c \
  $(PSRC)/nbopts.c $(PSRC)/nbopts.h $(PSRC)/engine.h $(PSRC)/stats.h
	@mkdir -p $(@D)
	$(NB_HOSTCC) $(PI_HOSTFLAGS) -o $@ $(PTEST)/test_opts.c $(PSRC)/nbopts.c $(PTEST)/testeng.c

$(HOSTDIR)/test_onelock: $(PTEST)/test_onelock.c $(PTEST)/t.h $(PSRC)/onelock.c $(PSRC)/onelock.h
	@mkdir -p $(@D)
	$(NB_HOSTCC) $(PI_HOSTFLAGS) -o $@ $(PTEST)/test_onelock.c $(PSRC)/onelock.c

# DAEMON_SRC is the daemon with no engine; each variant adds its engines and its table.
DAEMON_SRC := $(addprefix $(PSRC)/,nextboxd.c nbopts.c onelock.c stats.c mailbox.c link_spi.c link_loopback.c \
  spilock.c spidev.c pidbg.c) $(PROTO)/crc32.c
DAEMON_DEP := $(DAEMON_SRC) $(wildcard $(PSRC)/*.h) $(PROTO)/nbnx.h $(PROTO)/crc32.h

# test_attach: the daemon's attach mode with no main (NB_NO_MAIN), on a loopback link, testeng and null audio.
$(HOSTDIR)/test_attach: $(PTEST)/test_attach.c $(PTEST)/t.h $(PTEST)/capture.h $(PTEST)/parse.h $(PTEST)/testeng.c \
  $(DAEMON_DEP) $(PSRC)/audio_null.c
	@mkdir -p $(@D)
	$(NB_HOSTCC) $(PI_HOSTFLAGS) -DNB_NO_MAIN -o $@ $(PTEST)/test_attach.c $(DAEMON_SRC) $(PSRC)/audio_null.c \
	  $(PTEST)/testeng.c -lpthread

PI_TESTS := test_stats test_pidbg test_mailbox test_evq test_cmdq test_gov test_opts test_onelock test_attach

# nextboxd-testeng: only the test engine, no module code. What the platform alone can build and run.
$(HOSTDIR)/nextboxd-testeng: $(DAEMON_DEP) $(PSRC)/audio_null.c $(PTEST)/testeng.c $(GEN)/nb_engines_testeng.c
	@mkdir -p $(@D)
	$(NB_HOSTCC) $(PI_HOSTFLAGS) -o $@ $(DAEMON_SRC) $(PSRC)/audio_null.c $(PTEST)/testeng.c \
	  $(GEN)/nb_engines_testeng.c -lpthread

# nextboxd-<variant>: the modules' engines (their headers are taken from their sources' dirs).
ifneq ($(NB_VARIANT),testeng)
HOST_ENGINE_OBJ := $(addprefix $(HOSTDIR)/,$(NB_ENGINE_OBJ))
$(NB_HOST_DAEMON): $(DAEMON_DEP) $(PSRC)/audio_null.c $(NB_ENGINE_SRC) $(HOST_ENGINE_OBJ) \
  $(wildcard $(addsuffix *.h,$(sort $(dir $(NB_ENGINE_SRC))))) $(GEN)/nb_engines_$(NB_VARIANT).c | $(NB_ENGINE_DEPS)
	@mkdir -p $(@D)
	$(NB_HOSTCC) $(PI_HOSTFLAGS) $(NB_ENGINE_CFLAGS) -o $@ $(DAEMON_SRC) $(PSRC)/audio_null.c $(NB_ENGINE_SRC) \
	  $(HOST_ENGINE_OBJ) $(GEN)/nb_engines_$(NB_VARIANT).c -lm -lpthread
endif

# The platform's tests, then a short host run of nextboxd-testeng; stderr goes to $(HOSTDIR)/*.log and is shown
# if the run fails. --sock: the default, /run/nextboxd.sock, cannot be created on the Mac; the run is in $(HOSTDIR)
# so the socket's path stays short wherever the repo is (a socket path holds 104 bytes on macOS). The modules run
# their own variant in their tests.
pi-test: $(addprefix $(HOSTDIR)/,$(PI_TESTS)) $(HOSTDIR)/nextboxd-testeng $(NB_HOST_DAEMON)
	@for t in $(PI_TESTS); do echo $(HOSTDIR)/$$t; $(HOSTDIR)/$$t || exit 1; done
	cd $(HOSTDIR) && ./nextboxd-testeng --link loopback --device null --seconds 1 --sock nextboxd-testeng.sock \
	  2> nextboxd-testeng.log || { cat nextboxd-testeng.log; exit 1; }

# PI_IMAGE, built for the build machine's own platform when no image has its tag (CI builds it through its cache).
pi-image:
	@grep -q '^FROM .*$(PI_ALPINE)$$' $(PI_DOCKERFILE) || \
	  { echo "pi-image: $(PI_DOCKERFILE) is not FROM $(PI_ALPINE) (PI_RUN's image)"; exit 1; }
	@docker image inspect $(PI_IMAGE) >/dev/null 2>&1 || \
	  docker build -t $(PI_IMAGE) -f $(PI_DOCKERFILE) $(dir $(PI_DOCKERFILE))

pi-image-tag:
	@echo $(PI_IMAGE)

# The Pi daemon (`make pi`): one object per source in $(PIOBJDIR), compiled by PI_CC (the Pi's build container at the
# top dir: every path relative to it), one link in this order (the daemon, ALSA audio, the engines, the modules'
# objects, the table) and a stripped copy; nothing runs when nothing changed. An object depends on its source and the
# headers it includes (the compiler's .d file, its top-relative paths made absolute here).
PIOBJDIR := $(PIDIR)/obj
PI_ENGINE_SRC := $(if $(filter testeng,$(NB_VARIANT)),$(PTEST)/testeng.c,$(NB_ENGINE_SRC))
PI_SRC := $(DAEMON_SRC) $(PSRC)/audio_alsa.c $(PI_ENGINE_SRC) $(GEN)/nb_engines_$(NB_VARIANT).c
PI_OBJ := $(foreach s,$(PI_SRC),$(PIOBJDIR)/$(basename $(notdir $(s))).o)
ifneq ($(words $(PI_OBJ)),$(words $(sort $(PI_OBJ))))
$(error two sources of the Pi daemon have the same name: $(PI_SRC))
endif
PI_LINK     := $(filter-out %/nb_engines_$(NB_VARIANT).o,$(PI_OBJ)) $(addprefix $(PIDIR)/,$(NB_ENGINE_OBJ)) \
  $(PIOBJDIR)/nb_engines_$(NB_VARIANT).o
PI_CFLAGS   := $(NB_CROSSBASE) $(NB_WARN) -I$(call pi_path,$(PSRC)) $(call pi_inc,$(NB_ENGINE_CFLAGS))
PI_DEPFLAGS := -MMD -MP
PI_VERSION_DEF := NEXTBOXD_VERSION
PI_LDFLAGS  := $(NB_CROSSBASE)
PI_LDLIBS   := -lm -lasound -lpthread

# What the files are built with (pi_flags_check, defs.mk): another compile line (compiler, image tag, any flag,
# NB_ENGINE_CFLAGS included) removes every object; another version removes nextboxd.o and nbopts.o, which print it;
# another link line, list of objects or strip line removes the daemon and its stripped copy.
$(call pi_flags_check,$(PIOBJDIR)/cc.flags,$(PI_CC) $(PI_CFLAGS) $(PI_DEPFLAGS) -D$(PI_VERSION_DEF),$(PIOBJDIR)/*.o)
$(call pi_flags_check,$(PIOBJDIR)/version,$(VERSION),$(PIOBJDIR)/nextboxd.o $(PIOBJDIR)/nbopts.o)
$(call pi_flags_check,$(PIDIR)/link.flags,$(PI_CC) $(PI_LDFLAGS) $(notdir $(PI_LINK)) $(PI_LDLIBS) $(PI_STRIP),\
  $(NB_PI_DAEMON) $(NB_PI_DAEMON).stripped)

# pi_obj(source): its object. The container writes the .d file as .dt, with paths relative to the top dir.
define pi_obj
$(PIOBJDIR)/$(basename $(notdir $(1))).o: $(1) | pi-image $(NB_ENGINE_DEPS)
	@mkdir -p $$(@D)
	$$(PI_CC) $$(PI_CFLAGS) $$(PI_VERSION) $$(PI_DEPFLAGS) -MT $$@ -MF $$(call pi_path,$$(@:.o=.dt)) -c \
	  -o $$(call pi_path,$$@) $$(call pi_path,$(1))
	@sed -E 's#(^| )([^ /\\])#\1$$(NB_MOUNT)/\2#g' $$(@:.o=.dt) > $$(@:.o=.d) && rm -f $$(@:.o=.dt)
endef
$(foreach s,$(PI_SRC),$(eval $(call pi_obj,$(s))))
-include $(PI_OBJ:.o=.d)

$(PIOBJDIR)/nextboxd.o $(PIOBJDIR)/nbopts.o: PI_VERSION = -D$(PI_VERSION_DEF)='"$(VERSION)"'

$(NB_PI_DAEMON): $(PI_LINK)
	$(PI_CC) $(PI_LDFLAGS) -o $(call pi_path,$@) $(call pi_path,$(PI_LINK)) $(PI_LDLIBS)

$(NB_PI_DAEMON).stripped: $(NB_PI_DAEMON)
	$(PI_STRIP) -o $(call pi_path,$@) $(call pi_path,$<)

pi: $(NB_PI_DAEMON) $(NB_PI_DAEMON).stripped
