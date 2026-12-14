# SPDX-License-Identifier: GPL-3.0-only
# The SLOOP module, included by the root Makefile after the platform's fragments (platform/mk/*.mk): registers
# the fm1 engine with the nextboxd build, runs SLOOP's table generators (gen), the module's tests (fm1-test,
# and the Python tests in tools/tests), and bench-pi (SLOOP's regress on the Pi). Paths are relative to the root,
# except what goes to platform/pi/Makefile (NB_ENGINE_*), which runs in its own dir.
# NB_FWID: the firmware id (the payload header of the release, the app's mb_open and nbb_probe through nb_release.h)
# and the engine name (--engine fm1, nextboxd-fm1, fm1_engine in nb_engines_fm1.c). The NXB1/NXC1 file headers carry
# the same id, written as a literal in pi/src/sloop_files.c; test_fm1_files checks it is fm1.
NB_FWID   := fm1
SLOOP_MOD := $(patsubst %/,%,$(dir $(lastword $(MAKEFILE_LIST))))
SLOOP     := $(SLOOP_MOD)/third_party/sloop-fm1
SLOOP_SRC := $(SLOOP_MOD)/pi/src
SLOOP_T   := $(SLOOP_MOD)/pi/tests
SLOOP_PROTO := $(SLOOP_MOD)/proto
GEN       := $(BUILD)/gen
SLOOP_INC := -I$(GEN) -I$(abspath $(SLOOP))/firmware/src -I$(abspath $(SLOOP_PROTO)) -I$(abspath $(NB_PLATFORM)/proto)

.PHONY: gen fm1-test bench-pi bench-pi-fetch fm1-bench-cross fm1-next fm1-font-force

# make smoke (platform/mk/devloop.mk): the fm1 engine reads data2 of a key event as the flags byte (proto/sloop_cmd.h
# SLK_*, plan 5a), so smoke sends 0x60 with every event: the layer PLAY, octave 0 (+ 3), no hold key. With the
# velocity of a note (100 = layer 4, which the engine ignores) the loop would play nothing.
SMOKE_ARGS ?= --d2 0x60

# lint-docs (platform/mk/lint.mk): the module's guides. ui-inventory.md and mockups/ are records and stay as made.
DOCMETA_FILES += $(SLOOP_MOD)/docs/README.md $(SLOOP_MOD)/docs/next-memory.md $(SLOOP_MOD)/tools/fonts/README.md
# and the module's old names: the wire magic, the make targets and the host tests.
DOCMETA_FORBID += --forbid-re '(?i)\bslnx' --forbid-re '(?i)\bsloop-(test|next|next-test|golden-song|bench-cross|font-force)\b' \
  --forbid-re '(?i)\btest_sloop_'

# gen: SLOOP's generated tables, in $(BUILD)/gen.
SLOOP_HEADERS := $(addprefix $(GEN)/,felucca_tables.h felucca_samples.h felucca_drumkits.h felucca_fm6.h)
gen: $(SLOOP_HEADERS) $(SLOOPFW_DONE) $(GEN)/sloop_bank.h $(GEN)/sloop_ids.h $(GEN)/sloop_font8.h

$(GEN)/felucca_tables.h:    $(SLOOP)/tools/gen_tables.py
$(GEN)/felucca_samples.h:   $(SLOOP)/tools/gen_samples.py
$(GEN)/felucca_drumkits.h:  $(SLOOP)/tools/gen_drumkits.py
$(GEN)/felucca_fm6.h:       $(SLOOP)/tools/gen_fm6_patches.py

$(GEN)/felucca_tables.h:   SCRIPT := gen_tables.py
$(GEN)/felucca_samples.h:  SCRIPT := gen_samples.py
$(GEN)/felucca_drumkits.h: SCRIPT := gen_drumkits.py
$(GEN)/felucca_fm6.h:      SCRIPT := gen_fm6_patches.py

$(SLOOP_HEADERS):
	@mkdir -p $(GEN)
	cd $(SLOOP) && python3 tools/$(SCRIPT) $(GEN)/$(notdir $@)

# The engine. SLOOP's own sources (pulled in by sloop_core.c, which includes SLOOP's firmware/host/preview.c) are
# built with -w, as a separate object: they are upstream code we don't change. Our C (the adapter, demo) builds
# with the daemon, with -Werror. proto/ holds the headers the engine shares with the Next app (the command set and
# the state block); the platform's proto/ has nbnx.h.
NB_ENGINES       += $(NB_FWID)
NB_ENGINE_SRC    += $(abspath $(SLOOP_SRC)/engine_sloop.c $(SLOOP_SRC)/sloop_engine_cmd.c $(SLOOP_SRC)/demo.c)
NB_ENGINE_OBJ    += sloop_core.o
NB_ENGINE_CFLAGS += $(SLOOP_INC) -I$(abspath $(SLOOP_SRC)) -I$(abspath $(SLOOP_PROTO)) -I$(abspath $(NB_PLATFORM)/proto)
NB_ENGINE_DEPS   += gen
MODULE_TESTS     += fm1-test
MODULE_PY_TESTS  += $(SLOOP_MOD)/tools/tests
SPDX_AREAS       += $(SLOOP_MOD)=GPL-3.0-only

# sloop_core.c includes SLOOP's firmware/host/preview.c and through it SLOOP's firmware sources: all of them are
# prerequisites, so a submodule bump or edit rebuilds the object.
SLOOP_FW := $(shell find $(SLOOP)/firmware -name '*.[ch]' 2>/dev/null)
# sloop_edit.c (the port of SLOOP's UI logic), sloop_keys.c (the Next key events), sloop_page.c (the page image) and
# sloop_files.c (the file images) are included by sloop_core.c, never compiled alone. The files use the platform's
# CRC-32 (proto/crc32.c): whatever links the core links it too (HOSTCORE_LINK; nextboxd has it already).
SLOOP_CORE_DEP = $(SLOOP_SRC)/sloop_core.c $(SLOOP_SRC)/sloop_core.h $(SLOOP_SRC)/sloop_edit.c $(SLOOP_SRC)/sloop_edit.h \
  $(SLOOP_SRC)/sloop_keys.c $(SLOOP_SRC)/sloop_page.c $(SLOOP_PROTO)/sloop_page.h $(NB_PLATFORM)/proto/nbnx.h \
  $(SLOOP_SRC)/sloop_files.c $(SLOOP_SRC)/sloop_files.h $(NB_PLATFORM)/proto/crc32.h \
  $(SLOOP_PROTO)/sloop_cmd.h $(SLOOP_PROTO)/sloop_state.h $(SLOOP_PROTO)/sloop_pattern.h $(SLOOP_HEADERS) $(SLOOP_FW) \
  $(SLOOPFW_DONE)

# REC_LAT from the build. SLOOP's firmware/src/seq.c has `#define REC_LAT 512u`, the lateness of a note as heard
# (key to ear, in samples). The submodule is never edited: the build makes $(GEN)/sloopfw/, a mirror of SLOOP's
# firmware/ tree (tools/mirror_fw.py: relative symlinks, so it also works in the Pi's build container) except
# src/seq.c, a sed copy with the value of SLOOP_REC_LAT. sloop_core.c includes sloopfw/host/preview.c through
# -I$(GEN), and preview.c reaches the rest by its ../src/ paths, so it gets the copy. The checks fail the build
# unless SLOOP still has exactly one REC_LAT line (512u) and the copy has at most one line changed (none at 512).
# $(GEN)/sloopfw.reclat holds the value the tree was made with: another value makes the tree again.
# Song mode (FELUCCA_ARRANGER 1, sloop_core.c): SLOOP's firmware (felucca.c:57) and its host tests (tests/hostsim.c:47)
# include arranger.c just before seq.c, which uses it; host/preview.c has no such line. The mirror's host/preview.c
# is a copy with `#if FELUCCA_ARRANGER / #include "../src/arranger.c" / #endif` added before its seq.c include. The
# checks fail the build unless preview.c has exactly one seq.c include and the copy adds those 3 lines, nothing else.
# 320: the measured average key to DAC, 7.0 ms x 44.1 = 309 samples, to a multiple of 32 (docs/spikes/spi-stalls.md).
SLOOP_REC_LAT ?= 320
SLOOPFW      := $(GEN)/sloopfw
SLOOPFW_DONE := $(SLOOPFW)/.done
SLOOPFW_VAL  := $(GEN)/sloopfw.reclat
SLOOP_SEQ_C  := $(SLOOP)/firmware/src/seq.c
SLOOP_PREVIEW_C := $(SLOOP)/firmware/host/preview.c

$(SLOOPFW_VAL): FORCE
	@mkdir -p $(GEN)
	@echo $(SLOOP_REC_LAT) | cmp -s - $@ || echo $(SLOOP_REC_LAT) > $@

$(SLOOPFW_DONE): $(SLOOPFW_VAL) $(SLOOP_FW) $(SLOOP_MOD)/tools/mirror_fw.py $(SLOOP_MOD)/module.mk
	@echo $(SLOOP_REC_LAT) | grep -Eq '^[0-9]+$$' || { echo "SLOOP_REC_LAT must be a number: $(SLOOP_REC_LAT)"; exit 1; }
	python3 $(SLOOP_MOD)/tools/mirror_fw.py $(SLOOP)/firmware $(SLOOPFW) --skip src/seq.c --skip host/preview.c
	awk '/^#include "\.\.\/src\/seq\.c"$$/ { print "#if FELUCCA_ARRANGER"; print "#include \"../src/arranger.c\""; \
	  print "#endif" } { print }' $(SLOOP_PREVIEW_C) > $(SLOOPFW)/host/preview.c
	@test "$$(grep -c '^#include "../src/seq.c"$$' $(SLOOP_PREVIEW_C))" = 1 || \
	  { echo "sloopfw: SLOOP's preview.c has not exactly one seq.c include line (did preview.c change?)"; exit 1; }
	@test "$$(diff $(SLOOP_PREVIEW_C) $(SLOOPFW)/host/preview.c | grep -c '^>')" = 3 && \
	  test "$$(diff $(SLOOP_PREVIEW_C) $(SLOOPFW)/host/preview.c | grep -c '^<')" = 0 || \
	  { echo "sloopfw: the preview.c copy does not add exactly the 3 arranger lines"; exit 1; }
	sed 's|^#define REC_LAT 512u$$|#define REC_LAT $(SLOOP_REC_LAT)u|' $(SLOOP_SEQ_C) > $(SLOOPFW)/src/seq.c
	@test "$$(grep -c '^#define REC_LAT 512u$$' $(SLOOP_SEQ_C))" = 1 || \
	  { echo "sloopfw: SLOOP's seq.c has not exactly one '#define REC_LAT 512u' line (did seq.c change?)"; exit 1; }
	@test "$$(grep -c '^#define REC_LAT $(SLOOP_REC_LAT)u$$' $(SLOOPFW)/src/seq.c)" = 1 || \
	  { echo "sloopfw: the sed did not set REC_LAT $(SLOOP_REC_LAT)u"; exit 1; }
	@test "$$(diff $(SLOOP_SEQ_C) $(SLOOPFW)/src/seq.c | grep -c '^>')" -le 1 || \
	  { echo "sloopfw: the sed changed more than one line of seq.c"; exit 1; }
	touch $@

.PHONY: FORCE
FORCE:

$(BUILD)/host/sloop_core.o: $(SLOOP_CORE_DEP)
	@mkdir -p $(@D)
	$(NB_HOSTCC) $(NB_HOSTBASE) $(SLOOP_INC) -w -c -o $@ $(SLOOP_SRC)/sloop_core.c

# For `make pi`: built by PI_CC (platform/mk/pi.mk) with paths relative to the top dir. Another compile line (the
# compiler, the image tag, a flag) removes the object when this file is read (pi_flags_check).
SLOOP_CORE_PI = $(PI_CC) $(NB_CROSSBASE) $(call pi_inc,$(SLOOP_INC)) -w
$(call pi_flags_check,$(BUILD)/pi/sloop_core.flags,$(SLOOP_CORE_PI),$(BUILD)/pi/sloop_core.o)
$(BUILD)/pi/sloop_core.o: $(SLOOP_CORE_DEP) | pi-image
	@mkdir -p $(@D)
	$(SLOOP_CORE_PI) -c -o $(call pi_path,$@) $(call pi_path,$(SLOOP_SRC)/sloop_core.c)

# The module's C tests. They use the platform's test helpers (t.h, capture.h, parse.h) and option parser.
HOSTDIR     := $(BUILD)/host
HOSTCORE    := $(HOSTDIR)/sloop_core.o
HOSTCORE_LINK := $(HOSTCORE) $(NB_PLATFORM)/proto/crc32.c
NB_PSRC     := $(NB_PLATFORM)/pi/src
NB_PT       := $(NB_PLATFORM)/pi/tests
SLOOP_TFLAGS = $(NB_HOSTBASE) $(NB_WARN) -DSLOOP_REC_LAT=$(SLOOP_REC_LAT) $(SLOOP_INC) -I$(SLOOP_SRC) -I$(NB_PSRC) -I$(NB_PT) -I$(SLOOP_PROTO) \
  -I$(NB_PLATFORM)/proto
SLOOP_CMD_DEP = $(SLOOP_SRC)/sloop_engine_cmd.c $(SLOOP_SRC)/sloop_engine_cmd.h $(SLOOP_SRC)/sloop_edit.h $(SLOOP_PROTO)/sloop_cmd.h \
  $(SLOOP_PROTO)/sloop_state.h $(SLOOP_PROTO)/sloop_pattern.h $(SLOOP_PROTO)/sloop_page.h $(NB_PLATFORM)/proto/nbnx.h \
  $(GEN)/sloop_ids.h $(GEN)/sloop_bank.h

$(HOSTDIR)/test_core: $(SLOOP_T)/test_core.c $(NB_PT)/t.h $(SLOOP_T)/fresh.h $(HOSTCORE) $(SLOOP_SRC)/sloop_core.h $(SLOOPFW_VAL)
	@mkdir -p $(HOSTDIR)
	$(NB_HOSTCC) $(SLOOP_TFLAGS) -o $@ $(SLOOP_T)/test_core.c $(HOSTCORE_LINK) -lm

$(HOSTDIR)/test_demo: $(SLOOP_T)/test_demo.c $(NB_PT)/t.h $(SLOOP_T)/fresh.h $(SLOOP_SRC)/demo.c $(SLOOP_SRC)/demo.h \
  $(HOSTCORE) $(SLOOP_SRC)/sloop_core.h $(NB_PSRC)/stats.h
	@mkdir -p $(HOSTDIR)
	$(NB_HOSTCC) $(SLOOP_TFLAGS) -o $@ $(SLOOP_T)/test_demo.c $(SLOOP_SRC)/demo.c $(HOSTCORE_LINK) -lm

$(HOSTDIR)/test_page: $(SLOOP_T)/test_page.c $(NB_PT)/t.h $(SLOOP_T)/fresh.h $(HOSTCORE) $(SLOOP_SRC)/sloop_core.h \
  $(SLOOP_PROTO)/sloop_page.h $(SLOOP_PROTO)/sloop_state.h $(GEN)/sloop_ids.h
	@mkdir -p $(HOSTDIR)
	$(NB_HOSTCC) $(SLOOP_TFLAGS) -o $@ $(SLOOP_T)/test_page.c $(HOSTCORE_LINK) -lm

$(HOSTDIR)/test_song_core: $(SLOOP_T)/test_song_core.c $(NB_PT)/t.h $(SLOOP_T)/fresh.h $(HOSTCORE) \
  $(SLOOP_SRC)/sloop_core.h $(GEN)/sloop_ids.h
	@mkdir -p $(HOSTDIR)
	$(NB_HOSTCC) $(SLOOP_TFLAGS) -o $@ $(SLOOP_T)/test_song_core.c $(HOSTCORE_LINK) -lm

# test_fm1_files (tests/test_files.c): the file images, and the milestone 4 acceptance test, which runs nxb_render on a
# song our core made; `test_fm1_files --accept FILE SECONDS` runs it on a file from the card (make filesmoke). Not
# named test_files: the Next app's host test of its files.c (next/Makefile) is $(HOSTDIR)/test_files, and with one name
# the build that ran last left its binary for both.
$(HOSTDIR)/test_fm1_files: $(SLOOP_T)/test_files.c $(NB_PT)/t.h $(SLOOP_T)/fresh.h $(HOSTCORE) $(SLOOP_SRC)/sloop_core.h \
  $(SLOOP_SRC)/sloop_files.h $(NB_PLATFORM)/proto/crc32.c $(NB_PLATFORM)/proto/crc32.h $(GEN)/sloop_ids.h \
  $(SLOOP_PROTO)/sloop_page.h $(HOSTDIR)/nxb_render
	@mkdir -p $(HOSTDIR)
	$(NB_HOSTCC) $(SLOOP_TFLAGS) -DNXB_RENDER='"$(abspath $(HOSTDIR))/nxb_render"' \
	  -DNXB_ACCEPT_FILE='"$(abspath $(HOSTDIR))/test_files_accept.nxb"' -o $@ $(SLOOP_T)/test_files.c $(HOSTCORE_LINK) -lm

# nxb_render: SLOOP's own host build (tools/nxb_render.c), the judge of the acceptance test. Built as SLOOP builds its
# tests/song_audio_test.c (run_tests.sh: -O2 -w -Ibuild/gen -Ifirmware/src), from the submodule's sources only: none
# of pi/src, not the generated sloopfw mirror. -ffp-contract=off as the core (NB_HOSTBASE), so the two use the same
# float rounding.
$(HOSTDIR)/nxb_render: $(SLOOP_MOD)/tools/nxb_render.c $(SLOOP_HEADERS) $(SLOOP_FW) $(SLOOP)/tests/hostsim.c \
  $(SLOOP)/tests/cpu1_host.c
	@mkdir -p $(HOSTDIR)
	$(NB_HOSTCC) $(NB_HOSTBASE) -w -I$(GEN) -I$(SLOOP)/firmware/src -I$(SLOOP)/tests -o $@ \
	  $(SLOOP_MOD)/tools/nxb_render.c -lm -lpthread

# fm1-golden-song: SLOOP's golden renders (tests/regress.c against tests/golden.txt) with song mode built in, as the
# core has it (FELUCCA_ARRANGER 1, project.c, arranger_scene.c: tools/regress_song.c), from the submodule's sources
# only. Spec 8: every golden still matches with the flag on. The CPU part of regress is not judged here (a copy of the
# baseline is rewritten, BUDGET_UPDATE=1): only the sounds. Built -ffp-contract=off (NB_HOSTBASE), as the core and
# bench-pi's regress. About 3 s on the Mac (the build, then 182 renders in 8 jobs, ~1 s). Not part of `make test`:
# SLOOP's goldens are made on a Mac, and CI's gcc on x86_64 has not been checked against them.
#
# `make fm1-golden-song PI=1`: the same renders and the core's acceptance hash for the Pi, the check after a change
# of the Pi's compiler or image. PI_CC builds regress_song and nxb_render (as the host rules, NB_CROSSBASE -w) and
# test_fm1_files (with the Pi's sloop_core.o) into $(PIGOLD), and `make pi` builds the daemon; PI_RUN runs them under
# QEMU (Alpine 3.23's musl, as on the Pi): regress_song judged as above, regress_song again with GOLDEN_UPDATE=1 on a
# copy of golden.txt (every render's hash), test_fm1_files (every test passes; its accept: line has both hashes).
# $(PIGOLD)/report.txt holds the summary line (without its time), the hashes, the accept: line and readelf -A of the
# stripped daemon: the reports of two compilers are the same when they render bit-exact. It is written before the
# verdict, so a failed run leaves one to compare. Not part of `make test` (QEMU: minutes).
PIGOLD := $(BUILD)/pi/golden
.PHONY: fm1-golden-song
ifneq ($(PI),)
fm1-golden-song: pi $(PIGOLD)/regress_song $(PIGOLD)/test_fm1_files
	cp $(SLOOP)/tests/cpu_baseline.txt $(PIGOLD)/regress_song_cpu.txt
	cp $(SLOOP)/tests/golden.txt $(PIGOLD)/golden.txt
	cp $(SLOOP)/tests/cpu_baseline.txt $(PIGOLD)/regress_update_cpu.txt
	@rm -f $(PIGOLD)/report.txt
	$(PI_RUN) env BUDGET_UPDATE=1 $(call pi_abs,$(PIGOLD)/regress_song) $(call pi_abs,$(SLOOP)/tests/golden.txt) \
	  $(call pi_abs,$(PIGOLD)/regress_song_cpu.txt) > $(PIGOLD)/regress_song.out 2>&1; echo $$? > $(PIGOLD)/regress_song.rc
	$(PI_RUN) env GOLDEN_UPDATE=1 BUDGET_UPDATE=1 $(call pi_abs,$(PIGOLD)/regress_song) \
	  $(call pi_abs,$(PIGOLD)/golden.txt) $(call pi_abs,$(PIGOLD)/regress_update_cpu.txt) \
	  > $(PIGOLD)/regress_update.out 2>&1; echo $$? > $(PIGOLD)/regress_update.rc
	$(PI_RUN) $(call pi_abs,$(PIGOLD)/test_fm1_files) > $(PIGOLD)/test_fm1_files.out 2>&1; \
	  echo $$? > $(PIGOLD)/test_fm1_files.rc
	$(PI_READELF) -A $(call pi_path,$(NB_PI_DAEMON).stripped) > $(PIGOLD)/readelf.out
	{ grep '^regress: [0-9]* golden renders' $(PIGOLD)/regress_song.out | sed -E 's/; [0-9.]+ s$$//'; \
	  grep -v '^#' $(PIGOLD)/golden.txt; grep '^accept:' $(PIGOLD)/test_fm1_files.out; \
	  cat $(PIGOLD)/readelf.out; } > $(PIGOLD)/report.txt
	@out=$(PIGOLD)/regress_song.out; rc=$$(cat $(PIGOLD)/regress_song.rc); grep '^regress: [0-9]* golden renders' $$out; \
	  grep -E '^regress: (GOLDEN|CRASH|HEALTH|NOT DET)|renders not in' $$out; \
	  test $$rc = 0 && grep -q '^regress: [0-9]* golden renders (0 changed, 0 gone)' $$out && \
	  ! grep -q 'renders not in' $$out || { echo "fm1-golden-song PI=1: regress FAIL (rc $$rc, $$out)"; exit 1; }
	@test "$$(cat $(PIGOLD)/regress_update.rc)" = 0 || \
	  { echo "fm1-golden-song PI=1: GOLDEN_UPDATE run FAIL ($(PIGOLD)/regress_update.out)"; exit 1; }
	@grep '^accept:' $(PIGOLD)/test_fm1_files.out; test "$$(cat $(PIGOLD)/test_fm1_files.rc)" = 0 || \
	  { tail -20 $(PIGOLD)/test_fm1_files.out; echo "fm1-golden-song PI=1: test_fm1_files FAIL"; exit 1; }
	@echo "fm1-golden-song PI=1: PASS ($(PIGOLD)/report.txt)"
else
fm1-golden-song: $(HOSTDIR)/regress_song
	cp $(SLOOP)/tests/cpu_baseline.txt $(HOSTDIR)/regress_song_cpu.txt
	BUDGET_UPDATE=1 $(HOSTDIR)/regress_song $(SLOOP)/tests/golden.txt $(HOSTDIR)/regress_song_cpu.txt \
	  > $(HOSTDIR)/regress_song.out 2>&1; rc=$$?; grep '^regress: [0-9]* golden renders' $(HOSTDIR)/regress_song.out; \
	  grep -E '^regress: (GOLDEN|CRASH|HEALTH|NOT DET)|renders not in' $(HOSTDIR)/regress_song.out; \
	  test $$rc = 0 && grep -q '^regress: [0-9]* golden renders (0 changed, 0 gone)' $(HOSTDIR)/regress_song.out && \
	  ! grep -q 'renders not in' $(HOSTDIR)/regress_song.out || { echo "fm1-golden-song: FAIL (rc $$rc, \
	  $(HOSTDIR)/regress_song.out)"; exit 1; }
endif

# The Pi's golden binaries: paths relative to the top dir (pi_path), /src/... inside the container (pi_abs). Another
# compile line (the compiler, its image's tag, a flag) or another PI_RUN image removes them and the report when this
# file is read.
pi_abs = /src/$(call pi_path,$(1))
PIGOLD_RENDER_CC = $(PI_CC) $(NB_CROSSBASE) -w \
  $(call pi_inc,-I$(abspath $(GEN)) -I$(abspath $(SLOOP))/firmware/src -I$(abspath $(SLOOP))/tests)
PIGOLD_TEST_CC = $(PI_CC) $(NB_CROSSBASE) $(NB_WARN) -DSLOOP_REC_LAT=$(SLOOP_REC_LAT) $(call pi_inc,$(SLOOP_INC) \
  $(addprefix -I,$(abspath $(SLOOP_SRC) $(NB_PSRC) $(NB_PT) $(SLOOP_PROTO) $(NB_PLATFORM)/proto))) \
  -DNXB_RENDER='"$(call pi_abs,$(PIGOLD)/nxb_render)"' -DNXB_ACCEPT_FILE='"$(call pi_abs,$(PIGOLD)/test_files_accept.nxb)"'
ifneq ($(PI),)
$(call pi_flags_check,$(PIGOLD)/cc.flags,$(PIGOLD_RENDER_CC) -lm -lpthread $(PIGOLD_TEST_CC) -lm $(PI_RUN),\
  $(PIGOLD)/regress_song $(PIGOLD)/nxb_render $(PIGOLD)/test_fm1_files $(PIGOLD)/report.txt)
endif

$(PIGOLD)/regress_song: $(SLOOP_MOD)/tools/regress_song.c $(SLOOP_HEADERS) $(SLOOP_FW) $(SLOOP)/tests/regress.c \
  $(SLOOP)/tests/hostsim.c $(SLOOP)/tests/cpu1_host.c | pi-image
	@mkdir -p $(@D)
	$(PIGOLD_RENDER_CC) -o $(call pi_path,$@) $(call pi_path,$(SLOOP_MOD)/tools/regress_song.c) -lm -lpthread

$(PIGOLD)/nxb_render: $(SLOOP_MOD)/tools/nxb_render.c $(SLOOP_HEADERS) $(SLOOP_FW) $(SLOOP)/tests/hostsim.c \
  $(SLOOP)/tests/cpu1_host.c | pi-image
	@mkdir -p $(@D)
	$(PIGOLD_RENDER_CC) -o $(call pi_path,$@) $(call pi_path,$(SLOOP_MOD)/tools/nxb_render.c) -lm -lpthread

$(PIGOLD)/test_fm1_files: $(SLOOP_T)/test_files.c $(NB_PT)/t.h $(SLOOP_T)/fresh.h $(BUILD)/pi/sloop_core.o \
  $(SLOOP_SRC)/sloop_core.h $(SLOOP_SRC)/sloop_files.h $(NB_PLATFORM)/proto/crc32.c $(NB_PLATFORM)/proto/crc32.h \
  $(GEN)/sloop_ids.h $(SLOOP_PROTO)/sloop_page.h $(PIGOLD)/nxb_render | pi-image
	@mkdir -p $(@D)
	$(PIGOLD_TEST_CC) -o $(call pi_path,$@) $(call pi_path,$(SLOOP_T)/test_files.c $(BUILD)/pi/sloop_core.o \
	  $(NB_PLATFORM)/proto/crc32.c) -lm

$(HOSTDIR)/regress_song: $(SLOOP_MOD)/tools/regress_song.c $(SLOOP_HEADERS) $(SLOOP_FW) $(SLOOP)/tests/regress.c \
  $(SLOOP)/tests/hostsim.c $(SLOOP)/tests/cpu1_host.c
	@mkdir -p $(HOSTDIR)
	$(NB_HOSTCC) $(NB_HOSTBASE) -w -I$(GEN) -I$(SLOOP)/firmware/src -I$(SLOOP)/tests -o $@ \
	  $(SLOOP_MOD)/tools/regress_song.c -lm -lpthread

# filesmoke (plan 4 task 16, spec 13 row 110): the milestone 4 save and load through the KS3 card, then the acceptance
# test on the file the card gave back. Needs nextbox running on the Next from this build (its map gives
# tools/filesmoke.py the addresses of the key ring and the app variables), attached, stopped, nobody at the keys, and
# nextboxd started with --dump-dir /tmp/nbdump (NEXTBOXD_ARGS in /etc/conf.d/nextboxd, for the run only). On the Pi,
# filesmoke.py stores a pattern into the sections, saves, makes a new song, opens the saved one, saves again, and
# checks that the image taken is the image made and that the second save made it again; it prints the times, the
# longest frames and render CPU. Then the image taken (the card's bytes) comes to the Mac and test_fm1_files --accept
# renders it in a fresh core and in SLOOP's own host build (nxb_render) for FILESMOKE_SECONDS: the same hash.
FILESMOKE_SECONDS ?= 20
FILESMOKE_MAP     := $(BUILD)/next/nextbox.map
.PHONY: filesmoke
filesmoke: $(HOSTDIR)/test_fm1_files $(HOSTDIR)/nxb_render
	@test -f $(FILESMOKE_MAP) || { echo "filesmoke: no $(FILESMOKE_MAP): make run-next APP=nextbox first"; exit 1; }
	$(NXDEV_RSYNC)
	scp -q $(NB_TOOLS)/smoke.py $(SLOOP_MOD)/tools/filesmoke.py nextpi:/opt/nextbox/
	ssh nextpi rm -f /tmp/filesmoke-card.nxb
	ssh nextpi python3 /opt/nextbox/filesmoke.py $$(python3 $(SLOOP_MOD)/tools/filesmoke.py --args-from-map $(FILESMOKE_MAP))
	scp -q nextpi:/tmp/filesmoke-card.nxb $(HOSTDIR)/filesmoke-card.nxb
	$(HOSTDIR)/test_fm1_files --accept $(HOSTDIR)/filesmoke-card.nxb $(FILESMOKE_SECONDS)

# perfcheck (plan 5a task 9): the render CPU with punches and rolls running, on the KS3. Needs nextbox on the Next and
# nextboxd attached with the demo playing, nobody at the keys. tools/perfcheck.py, run on the Pi, writes the PUNCH, throw
# and ROLL key events into the event ring as smoke.py does, samples render CPU from the stats socket and fails if a phase
# averages 60 % or more, or any xrun happens. (Run `make latency` apart, while playing notes and punches.)
PERFCHECK_ARGS ?=
.PHONY: perfcheck
perfcheck:
	$(NXDEV_RSYNC)
	scp -q $(NB_TOOLS)/smoke.py $(SLOOP_MOD)/tools/perfcheck.py nextpi:/opt/nextbox/
	ssh nextpi python3 /opt/nextbox/perfcheck.py $(PERFCHECK_ARGS)

SLOOP_ENGINE_SRC := $(SLOOP_SRC)/engine_sloop.c $(SLOOP_SRC)/sloop_engine_cmd.c $(SLOOP_SRC)/demo.c
SLOOP_OPTS_SRC   := $(NB_PSRC)/nbopts.c $(NB_PSRC)/stats.c
$(HOSTDIR)/test_fm1_opts: $(SLOOP_T)/test_fm1_opts.c $(NB_PT)/t.h $(SLOOP_T)/fresh.h $(NB_PT)/capture.h \
  $(NB_PT)/parse.h $(SLOOP_OPTS_SRC) $(NB_PSRC)/nbopts.h $(NB_PSRC)/engine.h $(NB_PSRC)/stats.h $(SLOOP_ENGINE_SRC) \
  $(SLOOP_SRC)/demo.h $(HOSTCORE) $(SLOOP_SRC)/sloop_core.h $(SLOOP_CMD_DEP) $(NB_RELEASE_H)
	@mkdir -p $(HOSTDIR)
	$(NB_HOSTCC) $(SLOOP_TFLAGS) -o $@ $(SLOOP_T)/test_fm1_opts.c $(SLOOP_OPTS_SRC) $(SLOOP_ENGINE_SRC) $(HOSTCORE_LINK) \
	  -lm -lpthread

$(HOSTDIR)/test_fm1_cmd: $(SLOOP_T)/test_fm1_cmd.c $(NB_PT)/t.h $(SLOOP_T)/fresh.h $(SLOOP_CMD_DEP) $(HOSTCORE) \
  $(SLOOP_SRC)/sloop_core.h
	@mkdir -p $(HOSTDIR)
	$(NB_HOSTCC) $(SLOOP_TFLAGS) -o $@ $(SLOOP_T)/test_fm1_cmd.c $(SLOOP_SRC)/sloop_engine_cmd.c $(HOSTCORE_LINK) -lm

$(HOSTDIR)/test_edit_rec: $(SLOOP_T)/test_edit_rec.c $(NB_PT)/t.h $(SLOOP_T)/fresh.h $(SLOOP_CMD_DEP) $(HOSTCORE) \
  $(SLOOP_SRC)/sloop_core.h
	@mkdir -p $(HOSTDIR)
	$(NB_HOSTCC) $(SLOOP_TFLAGS) -o $@ $(SLOOP_T)/test_edit_rec.c $(SLOOP_SRC)/sloop_engine_cmd.c $(HOSTCORE_LINK) -lm

$(HOSTDIR)/test_edit_steps: $(SLOOP_T)/test_edit_steps.c $(NB_PT)/t.h $(SLOOP_T)/fresh.h $(SLOOP_CMD_DEP) $(HOSTCORE) \
  $(SLOOP_SRC)/sloop_core.h
	@mkdir -p $(HOSTDIR)
	$(NB_HOSTCC) $(SLOOP_TFLAGS) -o $@ $(SLOOP_T)/test_edit_steps.c $(SLOOP_SRC)/sloop_engine_cmd.c $(HOSTCORE_LINK) -lm

$(HOSTDIR)/test_edit_notes: $(SLOOP_T)/test_edit_notes.c $(NB_PT)/t.h $(SLOOP_T)/fresh.h $(SLOOP_CMD_DEP) $(HOSTCORE) \
  $(SLOOP_SRC)/sloop_core.h
	@mkdir -p $(HOSTDIR)
	$(NB_HOSTCC) $(SLOOP_TFLAGS) -o $@ $(SLOOP_T)/test_edit_notes.c $(SLOOP_SRC)/sloop_engine_cmd.c $(HOSTCORE_LINK) -lm

$(HOSTDIR)/test_edit_drums: $(SLOOP_T)/test_edit_drums.c $(NB_PT)/t.h $(SLOOP_T)/fresh.h $(SLOOP_CMD_DEP) $(HOSTCORE) \
  $(SLOOP_SRC)/sloop_core.h
	@mkdir -p $(HOSTDIR)
	$(NB_HOSTCC) $(SLOOP_TFLAGS) -o $@ $(SLOOP_T)/test_edit_drums.c $(SLOOP_SRC)/sloop_engine_cmd.c $(HOSTCORE_LINK) -lm

$(HOSTDIR)/test_edit_keys: $(SLOOP_T)/test_edit_keys.c $(NB_PT)/t.h $(SLOOP_T)/fresh.h $(SLOOP_CMD_DEP) $(HOSTCORE) \
  $(SLOOP_SRC)/sloop_core.h
	@mkdir -p $(HOSTDIR)
	$(NB_HOSTCC) $(SLOOP_TFLAGS) -o $@ $(SLOOP_T)/test_edit_keys.c $(SLOOP_SRC)/sloop_engine_cmd.c $(HOSTCORE_LINK) -lm

$(HOSTDIR)/test_edit_perf: $(SLOOP_T)/test_edit_perf.c $(NB_PT)/t.h $(SLOOP_T)/fresh.h $(SLOOP_CMD_DEP) $(HOSTCORE) \
  $(SLOOP_SRC)/sloop_core.h
	@mkdir -p $(HOSTDIR)
	$(NB_HOSTCC) $(SLOOP_TFLAGS) -o $@ $(SLOOP_T)/test_edit_perf.c $(SLOOP_SRC)/sloop_engine_cmd.c $(HOSTCORE_LINK) -lm

$(HOSTDIR)/test_edit_song: $(SLOOP_T)/test_edit_song.c $(NB_PT)/t.h $(SLOOP_T)/fresh.h $(SLOOP_CMD_DEP) $(HOSTCORE) \
  $(SLOOP_SRC)/sloop_core.h
	@mkdir -p $(HOSTDIR)
	$(NB_HOSTCC) $(SLOOP_TFLAGS) -o $@ $(SLOOP_T)/test_edit_song.c $(SLOOP_SRC)/sloop_engine_cmd.c $(HOSTCORE_LINK) -lm

$(HOSTDIR)/test_edit_page: $(SLOOP_T)/test_edit_page.c $(NB_PT)/t.h $(SLOOP_T)/fresh.h $(SLOOP_CMD_DEP) $(HOSTCORE) \
  $(SLOOP_SRC)/sloop_core.h
	@mkdir -p $(HOSTDIR)
	$(NB_HOSTCC) $(SLOOP_TFLAGS) -o $@ $(SLOOP_T)/test_edit_page.c $(SLOOP_SRC)/sloop_engine_cmd.c $(HOSTCORE_LINK) -lm

$(HOSTDIR)/test_edit_home: $(SLOOP_T)/test_edit_home.c $(NB_PT)/t.h $(SLOOP_T)/fresh.h $(SLOOP_CMD_DEP) $(HOSTCORE) \
  $(SLOOP_SRC)/sloop_core.h
	@mkdir -p $(HOSTDIR)
	$(NB_HOSTCC) $(SLOOP_TFLAGS) -o $@ $(SLOOP_T)/test_edit_home.c $(SLOOP_SRC)/sloop_engine_cmd.c $(HOSTCORE_LINK) -lm

$(HOSTDIR)/test_pattern: $(SLOOP_T)/test_pattern.c $(NB_PT)/t.h $(SLOOP_T)/fresh.h $(NB_PT)/capture.h $(NB_PT)/parse.h \
  $(SLOOP_OPTS_SRC) $(NB_PSRC)/nbopts.h $(NB_PSRC)/engine.h $(NB_PSRC)/stats.h $(SLOOP_ENGINE_SRC) $(SLOOP_SRC)/demo.h \
  $(HOSTCORE) $(SLOOP_SRC)/sloop_core.h $(SLOOP_CMD_DEP)
	@mkdir -p $(HOSTDIR)
	$(NB_HOSTCC) $(SLOOP_TFLAGS) -o $@ $(SLOOP_T)/test_pattern.c $(SLOOP_OPTS_SRC) $(SLOOP_ENGINE_SRC) $(HOSTCORE_LINK) \
	  -lm -lpthread

# test_edit_files: the file jobs, user sounds, favourites, the counters, fresh and --dump-dir, through the engine table
# (engine_sloop.c: its options and hooks), the test playing the daemon.
$(HOSTDIR)/test_edit_files: $(SLOOP_T)/test_edit_files.c $(NB_PT)/t.h $(SLOOP_T)/fresh.h $(NB_PT)/capture.h \
  $(NB_PT)/parse.h $(SLOOP_OPTS_SRC) $(NB_PSRC)/nbopts.h $(NB_PSRC)/engine.h $(NB_PSRC)/stats.h $(SLOOP_ENGINE_SRC) \
  $(SLOOP_SRC)/demo.h $(HOSTCORE) $(SLOOP_SRC)/sloop_core.h $(SLOOP_SRC)/sloop_files.h $(SLOOP_CMD_DEP)
	@mkdir -p $(HOSTDIR)
	$(NB_HOSTCC) $(SLOOP_TFLAGS) -o $@ $(SLOOP_T)/test_edit_files.c $(SLOOP_OPTS_SRC) $(SLOOP_ENGINE_SRC) $(HOSTCORE_LINK) \
	  -lm -lpthread

SLOOP_TESTS := test_core test_demo test_fm1_opts test_fm1_cmd test_edit_rec test_edit_steps test_edit_notes test_edit_drums \
  test_edit_keys test_edit_perf test_edit_song test_pattern test_song_core test_fm1_files test_edit_files test_page \
  test_edit_page test_edit_home

# The tests, then a short host run of the daemon with the sloop engine (--demo); stderr goes to
# $(HOSTDIR)/*.log and is shown if the run fails. --sock: the default, /run/nextboxd.sock, cannot be created on the
# Mac; the run is in $(HOSTDIR) to keep the socket's path short (see platform/pi/Makefile).
# After pi-test, which builds the same daemon and engine tables (so `make -j test` does not race).
fm1-test: $(addprefix $(HOSTDIR)/,$(SLOOP_TESTS)) pi-test
	@for t in $(SLOOP_TESTS); do echo $(HOSTDIR)/$$t; $(HOSTDIR)/$$t || exit 1; done
	cd $(HOSTDIR) && ./$(notdir $(NB_HOST_DAEMON)) --engine $(NB_FWID) --demo --device null --seconds 1 --sock nextboxd-demo.sock \
	  2> nextboxd-demo.log || { cat nextboxd-demo.log; exit 1; }

# Spike 1a. bench-pi: cross-build (fm1-bench-cross), copy to /tmp/bench on the Pi, run test_core, and start
# regress DETACHED (it takes a long time on a Pi Zero). bench-pi-fetch: pull regress.out back once it has
# printed EXIT=; run it again until it succeeds.
BENCHDIR := $(BUILD)/bench

bench-pi: fm1-bench-cross
	ssh nextpi 'mkdir -p /tmp/bench && rm -f /tmp/bench/regress.out'
	scp $(BENCHDIR)/regress $(BENCHDIR)/test_core $(SLOOP)/tests/golden.txt $(SLOOP)/tests/cpu_baseline.txt nextpi:/tmp/bench/
	ssh nextpi '/tmp/bench/test_core' | tee $(BENCHDIR)/test_core.out
	ssh nextpi 'cd /tmp/bench && nohup sh -c "CPU_NS=1 VERBOSE=1 JOBS=1 ./regress golden.txt cpu_baseline.txt > regress.out 2>&1; echo EXIT=\$$? >> regress.out" >/dev/null 2>&1 &'

bench-pi-fetch:
	ssh nextpi 'grep -q ^EXIT= /tmp/bench/regress.out'
	scp nextpi:/tmp/bench/regress.out $(BENCHDIR)/regress.out
	python3 $(SLOOP_MOD)/tools/cpu_report.py $(BENCHDIR)/regress.out

# SLOOP's regress (with a per-scenario `cpuns` line added to a COPY in $(BUILD)/bench, since stock VERBOSE prints
# ns for only a few CPU scenarios) and test_core, for the Pi, built by PI_CC (paths relative to the top dir).
BENCHFLAGS = $(filter-out -g,$(NB_CROSSBASE)) -w $(call pi_inc,-I$(GEN) -I$(abspath $(SLOOP))/firmware/src -I$(abspath $(SLOOP))/tests \
  -I$(abspath $(SLOOP_PROTO)) -I$(abspath $(NB_PLATFORM))/proto)

fm1-bench-cross: gen | pi-image
	@mkdir -p $(BENCHDIR)
	sed 's|j->r\.rel = rel;|j->r.rel = rel; if (getenv("CPU_NS")) printf("regress: cpuns %s %.1f\\n", j->name, j->r.ns);|' \
	  $(SLOOP)/tests/regress.c > $(BENCHDIR)/regress_ns.c
	@grep -q 'regress: cpuns' $(BENCHDIR)/regress_ns.c || \
	  { echo "bench-cross: the cpuns sed matched nothing in $(SLOOP)/tests/regress.c (did regress.c change?)"; exit 1; }
	$(PI_CC) $(BENCHFLAGS) $(BENCHEXTRA) -o $(call pi_path,$(BENCHDIR)/regress) $(call pi_path,$(BENCHDIR)/regress_ns.c) \
	  -lm -lpthread
	$(PI_CC) $(BENCHFLAGS) $(BENCHEXTRA) -c -o $(call pi_path,$(BENCHDIR)/sloop_core.o) $(call pi_path,$(SLOOP_SRC)/sloop_core.c)
	$(PI_CC) $(filter-out -w,$(BENCHFLAGS)) $(NB_WARN) $(call pi_inc,-I$(abspath $(NB_PT))) $(BENCHEXTRA) \
	  -o $(call pi_path,$(BENCHDIR)/test_core) $(call pi_path,$(SLOOP_T)/test_core.c $(BENCHDIR)/sloop_core.o \
	  $(NB_PLATFORM)/proto/crc32.c) -lm

# cppcheck (platform/mk/lint.mk): our C in the module; sloop_core.c is left out, it includes SLOOP's sources, and so are
# sloop_edit.c and sloop_files.c, which only compile inside it.
LINT_C_SRC += $(filter-out %/sloop_core.c %/sloop_edit.c %/sloop_files.c,$(wildcard $(SLOOP_SRC)/*.c)) $(wildcard $(SLOOP_T)/*.c)
LINT_C_INC += -I $(SLOOP_SRC) -I $(SLOOP_PROTO) -I $(NB_PT) -I $(patsubst $(CURDIR)/%,%,$(GEN)) -I $(SLOOP)/firmware/src

# Generated for the app and the engine adapter: the preset bank (from SLOOP's ui.c) and the ids, ranges, kit
# and engine names (gen_ids, linked with the host core, so it reads SLOOP's own tables).
$(GEN)/sloop_bank.h: $(SLOOP_MOD)/tools/gen_bank.py $(SLOOP)/firmware/src/ui.c $(SLOOP)/firmware/src/core.h
	@mkdir -p $(GEN)
	python3 $(SLOOP_MOD)/tools/gen_bank.py $(SLOOP)/firmware/src/ui.c $(SLOOP)/firmware/src/core.h $@

$(HOSTDIR)/gen_ids: $(SLOOP_MOD)/tools/gen_ids.c $(HOSTCORE) $(SLOOP_SRC)/sloop_core.h
	@mkdir -p $(HOSTDIR)
	$(NB_HOSTCC) $(NB_HOSTBASE) $(SLOOP_INC) -I$(SLOOP_SRC) -w -o $@ $(SLOOP_MOD)/tools/gen_ids.c $(HOSTCORE_LINK) -lm

$(GEN)/sloop_ids.h: $(HOSTDIR)/gen_ids
	@mkdir -p $(GEN)
	$(HOSTDIR)/gen_ids $@

# The 8 x 8 font of the Next app (tools/gen_nextfont.py): sloop_font8.h by FONT_METHOD, made again when the header
# holds another method. unscii or font8x8 is that native 8 x 8 font (tools/fonts/README.md); or, or-fixed, even or
# odd reduce SLOOP Terminus Bold 8 x 16 (docs/next-memory.md). Under their own names, the four candidates of the
# tilespike font comparison (plan 3 task 13F): the OR method, OR with hand-fixed glyphs, unscii-8 and font8x8; the
# pattern rule still makes sloop_font8_even.h and sloop_font8_odd.h on demand. The app includes only sloop_font8.h.
# The owner chose OR at O1 (2026-12-05), then unscii-8 at the 13F comparison (2026-12-07).
FONT_METHOD ?= unscii
SLOOP_BDF   := $(SLOOP)/assets/fonts/ter-u16b.bdf
GEN_FONT    := $(SLOOP_MOD)/tools/gen_nextfont.py
FONT_DIR    := $(SLOOP_MOD)/tools/fonts
FONT_SRC_unscii  := $(FONT_DIR)/unscii-8-ascii.hex
FONT_SRC_font8x8 := $(FONT_DIR)/font8x8_basic.h.txt
FONT_NATIVE := $(filter $(FONT_METHOD),unscii font8x8)
FONT_ARGS   := $(if $(FONT_NATIVE),$(FONT_SRC_$(FONT_METHOD)) --source $(FONT_METHOD),$(SLOOP_BDF) --method $(FONT_METHOD))
SLOOP_FONTS := $(GEN)/sloop_font8.h $(foreach m,or orfixed unscii font8x8,$(GEN)/sloop_font8_$(m).h)
FONT_HAVE   := $(shell sed -n 's/^.define SL_FONT8_METHOD "\(.*\)"/\1/p' $(GEN)/sloop_font8.h 2>/dev/null)

$(GEN)/sloop_font8.h: $(GEN_FONT) $(if $(FONT_NATIVE),$(FONT_SRC_$(FONT_METHOD)),$(SLOOP_BDF)) \
  $(if $(filter-out $(FONT_METHOD),$(FONT_HAVE)),fm1-font-force)
	@mkdir -p $(GEN)
	python3 $(GEN_FONT) $(word 1,$(FONT_ARGS)) $@ $(wordlist 2,3,$(FONT_ARGS))

$(GEN)/sloop_font8_%.h: $(GEN_FONT) $(SLOOP_BDF)
	@mkdir -p $(GEN)
	python3 $(GEN_FONT) $(SLOOP_BDF) $@ --method $* --name sl_font8_$*

$(GEN)/sloop_font8_orfixed.h: $(GEN_FONT) $(SLOOP_BDF)
	@mkdir -p $(GEN)
	python3 $(GEN_FONT) $(SLOOP_BDF) $@ --method or-fixed --name sl_font8_orfixed

$(GEN)/sloop_font8_unscii.h: $(GEN_FONT) $(FONT_DIR)/unscii-8-ascii.hex
	@mkdir -p $(GEN)
	python3 $(GEN_FONT) $(FONT_DIR)/unscii-8-ascii.hex $@ --source unscii --name sl_font8_unscii

$(GEN)/sloop_font8_font8x8.h: $(GEN_FONT) $(FONT_DIR)/font8x8_basic.h.txt
	@mkdir -p $(GEN)
	python3 $(GEN_FONT) $(FONT_DIR)/font8x8_basic.h.txt $@ --source font8x8 --name sl_font8_font8x8

fm1-font-force:

# The logo of Nextbox on ABOUT (home.c): its 96 x 48 pixel version (docs/logo/nextbox-96x48.txt, made from
# nextbox.svg by tools/raster_logo.py) as its different tiles, the 12 x 6 map of them and its colours
# (tools/gen_logo.py)
GEN_LOGO := $(SLOOP_MOD)/tools/gen_logo.py
$(GEN)/nextbox_logo.h: $(GEN_LOGO) docs/logo/nextbox-96x48.txt
	@mkdir -p $(GEN)
	python3 $(GEN_LOGO) docs/logo/nextbox-96x48.txt $@

# The Next apps (z88dk in Docker): firmware/sloop/next/Makefile. fm1-next builds every app; each app is also a
# target of its own, which `make run-next APP=<app>` runs through NB_NEXT_APP_<app> (platform/mk/devloop.mk).
# fm1-next-test: the host tests of the app's portable C (no Docker).
SLOOP_NEXT_APPS := nextbox tilespike
SLOOP_NEXT_MAKE  = $(MAKE) --no-print-directory -C $(SLOOP_MOD)/next BUILD=$(BUILD) NB_MOUNT=$(CURDIR) GEN=$(GEN)
.PHONY: $(SLOOP_NEXT_APPS) fm1-next-test
fm1-next: $(SLOOP_NEXT_APPS)
$(SLOOP_NEXT_APPS): $(SLOOP_FONTS) $(GEN)/sloop_bank.h $(GEN)/sloop_ids.h $(GEN)/nextbox_logo.h
	+$(SLOOP_NEXT_MAKE) $@
NB_NEXT_APP_nextbox = $(MAKE) --no-print-directory nextbox
NB_NEXT_APP_tilespike     = $(MAKE) --no-print-directory tilespike

# The release (platform/mk/release.mk): `make release` packs nextbox with nextboxd-fm1 as
# dist/nextbox-installer.nex, the installer, which installs the app on the Next card as NB_INSTALL_NEX (spec 7, row 242:
# each module names its own). A release is built with every dev hook off: release-check cannot see one in the app
# bytes, so these flags are the guard. nb_release.h (platform/mk/pi.mk: the version, NB_INSTALL_NEX, NB_FWID) is made before the
# app.
NB_RELEASE_APP       := nextbox
NB_RELEASE_NAME      := nextbox-installer
NB_INSTALL_NEX       := C:/NEXTBOX/NEXTBOX.NEX
NB_RELEASE_MAKEFLAGS := PAGES_CANNED=0 LAUNCH_DEVFILE=
# No sloop or SLNX in the release files, the app or nextboxd (the payload binary is the stripped file).
NB_RELEASE_CHECKS    = python3 $(SLOOP_MOD)/tools/namecheck.py --need-names --names $$(ls $(DIST)/* $(DIST)-test/* 2>/dev/null) \
  --strings $(BUILD)/next/$(NB_RELEASE_APP).nex $(NB_PI_DAEMON).stripped $(NB_TOOLS)/nxdev/nbboot.py
nextbox: $(NB_RELEASE_H)
# The generated headers the app's sources include, made before lint-c reads them (a fresh tree has none).
NB_ENGINE_DEPS += $(NB_RELEASE_H) $(GEN)/nextbox_logo.h

# The generated headers the host tests include (tests/*.c, and the app sources they build).
fm1-next-test: $(GEN)/sloop_font8.h $(GEN)/nextbox_logo.h $(NB_RELEASE_H) $(GEN)/sloop_ids.h $(GEN)/sloop_bank.h
	+$(SLOOP_NEXT_MAKE) test
MODULE_TESTS += fm1-next-test

# The module's goals that may run together under make's default -j (platform/mk/defs.mk).
NB_PARALLEL_GOALS += gen nextbox tilespike fm1-next fm1-test fm1-next-test fm1-golden-song

# cppcheck: the app's portable C and its host tests (the z88dk-only sources need the z88dk headers).
LINT_C_SRC += $(SLOOP_MOD)/next/model.c $(SLOOP_MOD)/next/keys.c $(SLOOP_MOD)/next/dials.c $(SLOOP_MOD)/next/tracks.c \
  $(SLOOP_MOD)/next/names.c $(SLOOP_MOD)/next/cards.c $(SLOOP_MOD)/next/shared.c $(SLOOP_MOD)/next/screens.c \
  $(SLOOP_MOD)/next/screentab.c $(SLOOP_MOD)/next/notes.c \
  $(SLOOP_MOD)/next/applink.c $(SLOOP_MOD)/next/hold.c $(SLOOP_MOD)/next/vals.c $(SLOOP_MOD)/next/pages.c \
  $(SLOOP_MOD)/next/home.c $(SLOOP_MOD)/next/launch.c $(SLOOP_MOD)/next/lscreen.c \
  $(wildcard $(SLOOP_MOD)/next/tests/*.c)
LINT_C_INC += -I $(SLOOP_MOD)/next -I $(SLOOP_MOD)/next/tests -I $(NB_PLATFORM)/next/common
