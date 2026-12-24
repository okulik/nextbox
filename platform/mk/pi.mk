# SPDX-License-Identifier: MIT
# nextboxd and the platform's C tests (rules.mk). The host daemons and tests are built with NB_HOSTCC, the Pi daemon
# with PI_CC (defs.mk). The modules' engines come from the module interface (platform/README.md): NB_ENGINES,
# NB_ENGINE_SRC (absolute paths), NB_ENGINE_OBJ (objects the module builds: $(HOSTDIR)/x.o and $(PIDIR)/x.o),
# NB_ENGINE_CFLAGS, NB_ENGINE_DEPS (made before any of it is compiled).
PSRC  := $(NB_PLATFORM)/pi/src
PTEST := $(NB_PLATFORM)/pi/tests
PROTO := $(NB_PLATFORM)/proto
PI_HOSTFLAGS := $(NB_HOSTBASE) $(NB_WARN) -I$(PSRC)

.PHONY: pi-test pi-image pi-image-tag pi emu-daemon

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

# DAEMON_SRC is the daemon with no engine; each variant adds its engines and its table.
DAEMON_SRC := $(addprefix $(PSRC)/,nextboxd.c nbopts.c onelock.c stats.c mailbox.c link_spi.c link_loopback.c \
  link_dzrp.c spilock.c spidev.c pidbg.c piusb.c) $(PROTO)/crc32.c
DAEMON_DEP := $(DAEMON_SRC) $(wildcard $(PSRC)/*.h) $(PROTO)/nbnx.h $(PROTO)/crc32.h

# The platform's Pi tests (nb_host_tests, defs.mk), in their run order. test_attach: the daemon's attach mode with no
# main (NB_NO_MAIN), on a loopback link, testeng and null audio.
PI_TESTS := stats:src/stats.c pidbg:src/pidbg.c \
  mailbox:src/mailbox.c,src/link_loopback.c,src/spilock.c,../proto/crc32.c \
  link_dzrp:src/link_dzrp.c evq cmdq gov audio_pick:src/audio_pick.c piusb:src/piusb.c \
  opts:src/nbopts.c,tests/testeng.c onelock:src/onelock.c \
  attach:$(subst $(nb_space),$(nb_comma),$(abspath $(DAEMON_SRC))),src/audio_null.c,tests/testeng.c
PI_TESTS_DIR := $(NB_PLATFORM)/pi
PI_TESTS_CC  := $(NB_HOSTCC) $(PI_HOSTFLAGS)
PI_TESTS_DEP := $(wildcard $(addsuffix /*.[ch],$(PSRC) $(PTEST) $(PROTO)))
# The Core Audio test is for the Mac; elsewhere it is not built.
ifeq ($(shell uname -s),Darwin)
PI_TESTS += audio_coreaudio:src/audio_coreaudio.c
T_FLAGS_audio_coreaudio := -framework AudioToolbox -framework CoreFoundation
endif
T_FLAGS_stats   := -lpthread
T_FLAGS_mailbox := -DLINK_LOOPBACK_HOOK
T_FLAGS_link_dzrp := -lpthread
T_FLAGS_evq     := -lpthread
T_FLAGS_cmdq    := -lpthread
T_FLAGS_attach  := -DNB_NO_MAIN -lpthread
$(call nb_host_tests,PI_TESTS)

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

# `make emu-daemon`: nextboxd for the Mac with the Core Audio output (--device default plays through the default
# output; --device null stays silent), the one that attaches to an app in the emulator (--link dzrp).
NB_EMU_DAEMON := $(HOSTDIR)/nextboxd-$(NB_VARIANT)-emu
ifeq ($(shell uname -s),Darwin)
EMU_ENGINE_SRC := $(if $(filter testeng,$(NB_VARIANT)),$(PTEST)/testeng.c,$(NB_ENGINE_SRC))
EMU_ENGINE_OBJ := $(if $(filter testeng,$(NB_VARIANT)),,$(HOST_ENGINE_OBJ))
$(NB_EMU_DAEMON): $(DAEMON_DEP) $(PSRC)/audio_coreaudio.c $(EMU_ENGINE_SRC) $(EMU_ENGINE_OBJ) \
  $(wildcard $(addsuffix *.h,$(sort $(dir $(EMU_ENGINE_SRC))))) $(GEN)/nb_engines_$(NB_VARIANT).c | $(NB_ENGINE_DEPS)
	@mkdir -p $(@D)
	$(NB_HOSTCC) $(PI_HOSTFLAGS) $(NB_ENGINE_CFLAGS) -o $@ $(DAEMON_SRC) $(PSRC)/audio_coreaudio.c \
	  $(EMU_ENGINE_SRC) $(EMU_ENGINE_OBJ) $(GEN)/nb_engines_$(NB_VARIANT).c -lm -lpthread \
	  -framework AudioToolbox -framework CoreFoundation
emu-daemon: $(NB_EMU_DAEMON)
else
emu-daemon:
	$(error emu-daemon needs macOS: the Core Audio output is the Mac's)
endif

# The platform's tests, then a short host run of nextboxd-testeng; stderr goes to $(HOSTDIR)/*.log and is shown
# if the run fails. --sock: the default, /run/nextboxd.sock, cannot be created on the Mac; the run is in $(HOSTDIR)
# so the socket's path stays short wherever the repo is (a socket path holds 104 bytes on macOS). The modules run
# their own variant in their tests.
pi-test: $(PI_TESTS_BINS) $(HOSTDIR)/nextboxd-testeng $(NB_HOST_DAEMON)
	@for t in $(notdir $(PI_TESTS_BINS)); do echo $(HOSTDIR)/$$t; $(HOSTDIR)/$$t || exit 1; done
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
PI_SRC := $(DAEMON_SRC) $(PSRC)/audio_alsa.c $(PSRC)/audio_pick.c $(PI_ENGINE_SRC) $(GEN)/nb_engines_$(NB_VARIANT).c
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

# What the files are built with (nb_flags_check, defs.mk): another compile line (compiler, image tag, any flag,
# NB_ENGINE_CFLAGS included) removes every object; another version removes nextboxd.o and nbopts.o, which print it;
# another link line, list of objects or strip line removes the daemon and its stripped copy.
$(call nb_flags_check,$(PIOBJDIR)/cc.flags,$(PI_CC) $(PI_CFLAGS) $(PI_DEPFLAGS) -D$(PI_VERSION_DEF),$(PIOBJDIR)/*.o)
$(call nb_flags_check,$(PIOBJDIR)/version,$(VERSION),$(PIOBJDIR)/nextboxd.o $(PIOBJDIR)/nbopts.o)
$(call nb_flags_check,$(PIDIR)/link.flags,$(PI_CC) $(PI_LDFLAGS) $(notdir $(PI_LINK)) $(PI_LDLIBS) $(PI_STRIP),\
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
