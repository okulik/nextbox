# SPDX-License-Identifier: GPL-3.0-only
# The SLOOP module, included by the root Makefile between the platform's definitions (platform/mk/defs.mk) and its
# rules (platform/mk/rules.mk): registers the fm1 engine with the nextboxd build and the app (next/app.mk) with the
# Next build, runs SLOOP's table generators (gen), the module's tests (fm1-test, fm1-next-test, and the Python tests
# in tools/tests). Paths are relative to the root; NB_ENGINE_SRC and the -I paths are absolute.
# NB_FWID: the firmware id (the payload header of the release, the app's mb_open and nbb_probe through nb_release.h)
# and the engine name (--engine fm1, nextboxd-fm1, fm1_engine in nb_engines_fm1.c). The NXB1/NXC1 file headers carry
# the same id, written as a literal in pi/src/sloop_files.c; test_fm1_files checks it is fm1.
NB_FWID   := fm1
SLOOP_MOD := $(patsubst %/,%,$(dir $(lastword $(MAKEFILE_LIST))))
SLOOP     := $(SLOOP_MOD)/third_party/sloop-fm1
SLOOP_SRC := $(SLOOP_MOD)/pi/src
SLOOP_T   := $(SLOOP_MOD)/pi/tests
SLOOP_PROTO := $(SLOOP_MOD)/proto
SLOOP_INC := -I$(GEN) -I$(abspath $(SLOOP))/firmware/src -I$(abspath $(SLOOP_PROTO)) -I$(abspath $(NB_PLATFORM)/proto)

.PHONY: gen fm1-test

# make smoke (platform/mk/devloop.mk): the fm1 engine reads data2 of a key event as the flags byte (proto/sloop_cmd.h
# SLK_*), so smoke sends 0x60 with every event: the layer PLAY, octave 0 (+ 3), no hold key. With the
# velocity of a note (100 = layer 4, which the engine ignores) the loop would play nothing.
SMOKE_ARGS ?= --d2 0x60

# lint-docs (platform/mk/lint.mk): the module's guides. ui-inventory.md and mockups/ are records and stay as made.
DOCMETA_FILES += $(wildcard docs/manual/*.md) $(SLOOP_MOD)/docs/README.md $(SLOOP_MOD)/docs/next-memory.md $(SLOOP_MOD)/tools/fonts/README.md
# and the module's old names: the wire magic, the make targets and the host tests.
DOCMETA_FORBID += --forbid-re '(?i)\bslnx' --forbid-re '(?i)\bsloop-(test|next|next-test|golden-song|bench-cross|font-force)\b' \
  --forbid-re '(?i)\btest_sloop_' \
  --forbid-re '\b(tilespike|bench-pi|fm1-bench-cross|fm1-font-force|FONT_METHOD|module-py-test)\b' \
  --forbid-re '\bfm1-next\b(?!-test)'
# lint-links (platform/mk/lint.mk): every relative link and image of the manual resolves.
LINKCHECK_FILES += $(wildcard docs/manual/*.md)

# The module's lines of `make help`.
define NB_HELP
Module
  make gen                     the generated tables, the sound bank and the font, in build/gen
  make nextbox                 build the Next app, build/next/nextbox.nex
  make fm1-test                the module's host tests (the core, test_fm1_files and the others)
  make fm1-next-test           the host tests of the app's portable C
  make fm1-golden-song         the golden-song check (PI=1: in the Pi image, after a toolchain or image change)
  make filesmoke               the song save and load through the card, on the KS3
  make screenshots             the screenshots of the manual, docs/manual/images (the app's screens, House One)
  make screenshots-check       fails when an image there is not what the app draws now
  make diagrams                the diagrams of the manual's synthesis basics, docs/manual/images/syn-*.svg
  make manual                  the manual: dist/nextbox-manual.pdf and .html, from docs/manual (Pandoc in Docker)
  make perfcheck               the render CPU with punches and rolls, on the KS3
endef

# gen: SLOOP's generated tables, in $(BUILD)/gen.
SLOOP_HEADERS := $(addprefix $(GEN)/,felucca_tables.h felucca_samples.h felucca_drumkits.h felucca_fm6.h)
gen: $(SLOOP_HEADERS) $(GEN)/sloop_bank.h $(GEN)/sloop_ids.h $(GEN)/sloop_font8.h $(GEN)/nextbox_pic.h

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
  $(NB_PLATFORM)/proto/piusb.h \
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
# 320: the measured average key to DAC, 7.0 ms x 44.1 = 309 samples, to a multiple of 32.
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

$(BUILD)/host/sloop_core.o: $(SLOOP_CORE_DEP)
	@mkdir -p $(@D)
	$(NB_HOSTCC) $(NB_HOSTBASE) $(SLOOP_INC) -w -c -o $@ $(SLOOP_SRC)/sloop_core.c

# For `make pi`: built by PI_CC (platform/mk/defs.mk) with paths relative to the top dir. Another compile line (the
# compiler, the image tag, a flag) removes the object when this file is read (nb_flags_check).
SLOOP_CORE_PI = $(PI_CC) $(NB_CROSSBASE) $(call pi_inc,$(SLOOP_INC)) -w
$(call nb_flags_check,$(BUILD)/pi/sloop_core.flags,$(SLOOP_CORE_PI),$(BUILD)/pi/sloop_core.o)
$(BUILD)/pi/sloop_core.o: $(SLOOP_CORE_DEP) | pi-image
	@mkdir -p $(@D)
	$(SLOOP_CORE_PI) -c -o $(call pi_path,$@) $(call pi_path,$(SLOOP_SRC)/sloop_core.c)

# The module's C tests. They use the platform's test helpers (t.h, capture.h, parse.h) and option parser.
HOSTCORE    := $(HOSTDIR)/sloop_core.o
HOSTCORE_LINK := $(HOSTCORE) $(NB_PLATFORM)/proto/crc32.c $(NB_PLATFORM)/pi/src/piusb.c
NB_PSRC     := $(NB_PLATFORM)/pi/src
NB_PT       := $(NB_PLATFORM)/pi/tests
SLOOP_TFLAGS = $(NB_HOSTBASE) $(NB_WARN) -DSLOOP_REC_LAT=$(SLOOP_REC_LAT) $(SLOOP_INC) -I$(SLOOP_SRC) -I$(NB_PSRC) -I$(NB_PT) -I$(SLOOP_PROTO) \
  -I$(NB_PLATFORM)/proto

# The tests (nb_host_tests, platform/mk/defs.mk), in their run order; each links the host core (sloop_core.o) and the
# CRC-32. test_fm1_files (tests/test_files.c): the file images, and the acceptance test, which runs
# nxb_render on a song our core made; `test_fm1_files --accept FILE SECONDS` runs it on a file from the card (make
# filesmoke). Not named test_files: the Next app's host test of its files.c (next/app.mk) is $(HOSTDIR)/test_files,
# and with one name the build that ran last left its binary for both. test_edit_files: the file jobs, user sounds,
# favourites, the counters, fresh and --dump-dir, through the engine table (engine_sloop.c: its options and hooks),
# the test playing the daemon.
SLOOP_OPTS := $(abspath $(NB_PSRC)/nbopts.c),$(abspath $(NB_PSRC)/stats.c)
SLOOP_ENG  := src/engine_sloop.c,src/sloop_engine_cmd.c,src/demo.c
SLOOP_TESTS := core demo:src/demo.c fm1_opts:$(SLOOP_OPTS),$(SLOOP_ENG) fm1_cmd:src/sloop_engine_cmd.c \
  edit_rec:src/sloop_engine_cmd.c edit_steps:src/sloop_engine_cmd.c edit_notes:src/sloop_engine_cmd.c \
  edit_drums:src/sloop_engine_cmd.c edit_keys:src/sloop_engine_cmd.c edit_perf:src/sloop_engine_cmd.c \
  edit_song:src/sloop_engine_cmd.c pattern:$(SLOOP_OPTS),$(SLOOP_ENG) song_core fm1_files \
  edit_files:$(SLOOP_OPTS),$(SLOOP_ENG) page edit_page:src/sloop_engine_cmd.c edit_home:src/sloop_engine_cmd.c \
  fm1_song shot_core:$(SLOOP_OPTS),$(SLOOP_ENG),$(abspath $(SLOOP_MOD)/tools/shots/shot_core.c)
SLOOP_TESTS_DIR  := $(SLOOP_MOD)/pi
SLOOP_TESTS_CC    = $(NB_HOSTCC) $(SLOOP_TFLAGS)
SLOOP_TESTS_LINK := $(HOSTCORE_LINK) -lm
SLOOP_TESTS_DEP  := $(wildcard $(addsuffix /*.[ch],$(SLOOP_SRC) $(SLOOP_T) $(SLOOP_PROTO) $(NB_PSRC) $(NB_PT) \
  $(NB_PLATFORM)/proto)) $(SLOOP_HEADERS) $(GEN)/sloop_ids.h $(GEN)/sloop_bank.h $(NB_RELEASE_H) $(HOSTCORE) \
  $(SLOOPFW_VAL) $(SLOOP_FW)
T_SRC_fm1_files      := files
T_FLAGS_fm1_files    := -DNXB_RENDER='"$(abspath $(HOSTDIR))/nxb_render"' \
  -DNXB_ACCEPT_FILE='"$(abspath $(HOSTDIR))/test_files_accept.nxb"'
T_FLAGS_fm1_opts     := -lpthread
T_FLAGS_pattern      := -lpthread
T_FLAGS_edit_files   := -lpthread
SLOOP_SONGS := $(BUILD)/songs/house-one.nxb
# House One on the Next card, where the release copies it (NB_RELEASE_FILE_ARGS): its name
SLOOP_SONG_NAME := HOUSE ONE
T_FLAGS_fm1_song     := -DSONG_NXB='"$(abspath $(SLOOP_SONGS))"'
$(call nb_host_tests,SLOOP_TESTS)
$(HOSTDIR)/test_fm1_files: $(HOSTDIR)/nxb_render
$(HOSTDIR)/test_fm1_song: $(SLOOP_SONGS)

# The screenshots of the manual, their first step: tools/shots/shot_core runs SLOOP's core behind the fm1 engine table
# as nextboxd drives it, on House One opened as the app opens it, in song mode, and writes SHOT_DUMP: what nextboxd
# would send (shot_core.h: the state block, the pattern images and the page images). test_shot_core checks a dump
# made with the same SHOT_BLOCKS. House One plays at 122 BPM, a bar every 44100 x 240 / 122 samples (2,711.07 blocks
# of 32), its order A B C C D C of 4 bars each. 28,466 blocks after PLAY (whole periods of two blocks) is halfway
# into bar 11 of the song, the 3rd bar of the first C (entry 2): C is the one section where all four tracks play.
SHOTS_DIR     := $(SLOOP_MOD)/tools/shots
SHOT_BLOCKS   := 28466
SHOT_DUMP      = $(BUILD)/shots/core.dump
T_FLAGS_shot_core := -DSHOT_CORE_NO_MAIN -DSHOT_BLOCKS=$(SHOT_BLOCKS) -DSONG_NXB='"$(abspath $(SLOOP_SONGS))"' -lpthread
SHOT_CORE_SRC := $(SHOTS_DIR)/shot_core.c $(SLOOP_SRC)/engine_sloop.c $(SLOOP_SRC)/sloop_engine_cmd.c \
  $(SLOOP_SRC)/demo.c $(NB_PSRC)/nbopts.c $(NB_PSRC)/stats.c
$(HOSTDIR)/test_shot_core: $(SLOOP_SONGS) $(SHOTS_DIR)/shot_core.h $(SLOOP_MOD)/module.mk
$(HOSTDIR)/shot_core: $(SHOT_CORE_SRC) $(SHOTS_DIR)/shot_core.h $(SLOOP_TESTS_DEP)
	@mkdir -p $(@D)
	$(SLOOP_TESTS_CC) -o $@ $(SHOT_CORE_SRC) $(SLOOP_TESTS_LINK) -lpthread
$(SHOT_DUMP): $(HOSTDIR)/shot_core $(SLOOP_SONGS) $(SLOOP_MOD)/module.mk
	@mkdir -p $(@D)
	$(HOSTDIR)/shot_core $(SLOOP_SONGS) $(SHOT_BLOCKS) $@

# The demo songs: tools/song2nxb.py turns each songs/NAME.sloopsong into $(BUILD)/songs/NAME.nxb. test_fm1_song takes
# the file with the core; fm1-test also runs the acceptance judge on it (10 s).
.PHONY: songs
songs: $(SLOOP_SONGS)
$(BUILD)/songs/%.nxb: $(SLOOP_MOD)/songs/%.sloopsong $(SLOOP_MOD)/tools/song2nxb.py
	@mkdir -p $(@D)
	python3 $(SLOOP_MOD)/tools/song2nxb.py $< $@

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
# only: every golden matches with the flag on. The CPU part of regress is not judged here (a copy of the
# baseline is rewritten, BUDGET_UPDATE=1): only the sounds. Built -ffp-contract=off (NB_HOSTBASE), as the core.
# About 3 s on the Mac (the build, then 182 renders in 8 jobs, ~1 s). Not part of `make test`:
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
$(call nb_flags_check,$(PIGOLD)/cc.flags,$(PIGOLD_RENDER_CC) -lm -lpthread $(PIGOLD_TEST_CC) -lm $(PI_RUN),\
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

# filesmoke: the song save and load through the KS3 card, then the acceptance
# test on the file the card gave back. Needs nextbox running on the Next from this build (its map gives
# tools/filesmoke.py the addresses of the key ring and the app variables), attached, stopped, nobody at the keys, and
# nextboxd started with --dump-dir /tmp/nbdump (NEXTBOXD_ARGS in /etc/conf.d/nextboxd, for the run only). On the Pi,
# filesmoke.py stores a pattern into the sections, saves, makes a new song, opens the saved one, saves again, and
# checks that the image taken is the image made and that the second save made it again; it prints the times, the
# longest frames and render CPU. Then the image taken (the card's bytes) comes to the Mac and test_fm1_files --accept
# renders it in a fresh core and in SLOOP's own host build (nxb_render) for FILESMOKE_SECONDS: the same hash.
FILESMOKE_SECONDS ?= 20
FILESMOKE_MAP     := $(NEXTDIR)/nextbox.map
.PHONY: filesmoke
filesmoke: $(HOSTDIR)/test_fm1_files $(HOSTDIR)/nxb_render
	@test -f $(FILESMOKE_MAP) || { echo "filesmoke: no $(FILESMOKE_MAP): make run-next APP=nextbox first"; exit 1; }
	$(NXDEV_RSYNC)
	scp -q $(NB_TOOLS)/smoke.py $(SLOOP_MOD)/tools/filesmoke.py nextpi:/opt/nextbox/
	ssh nextpi rm -f /tmp/filesmoke-card.nxb
	ssh nextpi python3 /opt/nextbox/filesmoke.py $$(python3 $(SLOOP_MOD)/tools/filesmoke.py --args-from-map $(FILESMOKE_MAP))
	scp -q nextpi:/tmp/filesmoke-card.nxb $(HOSTDIR)/filesmoke-card.nxb
	$(HOSTDIR)/test_fm1_files --accept $(HOSTDIR)/filesmoke-card.nxb $(FILESMOKE_SECONDS)

# perfcheck: the render CPU with punches and rolls running, on the KS3. Needs nextbox on the Next and nextboxd attached
# with the demo playing, nobody at the keys. tools/perfcheck.py, run on the Pi, writes the PUNCH, throw and ROLL key
# events into the event ring as smoke.py does, samples render CPU from the stats socket and fails if a phase averages
# 60 % or more, or any xrun happens. (Run `make latency` apart, while playing notes and punches.)
PERFCHECK_ARGS ?=
.PHONY: perfcheck
perfcheck:
	$(NXDEV_RSYNC)
	scp -q $(NB_TOOLS)/smoke.py $(SLOOP_MOD)/tools/perfcheck.py nextpi:/opt/nextbox/
	ssh nextpi python3 /opt/nextbox/perfcheck.py $(PERFCHECK_ARGS)

# The tests, then a short host run of the daemon with the sloop engine (--demo); stderr goes to
# $(HOSTDIR)/*.log and is shown if the run fails. --sock: the default, /run/nextboxd.sock, cannot be created on the
# Mac; the run is in $(HOSTDIR) to keep the socket's path short (see platform/mk/pi.mk).
# After pi-test, which builds the same daemon and engine tables (so `make -j test` does not race).
fm1-test: $(SLOOP_TESTS_BINS) pi-test
	@for t in $(notdir $(SLOOP_TESTS_BINS)); do echo $(HOSTDIR)/$$t; $(HOSTDIR)/$$t || exit 1; done
	$(HOSTDIR)/test_fm1_files --accept $(SLOOP_SONGS) 10
	cd $(HOSTDIR) && ./$(notdir $(NB_HOST_DAEMON)) --engine $(NB_FWID) --demo --device null --seconds 1 --sock nextboxd-demo.sock \
	  2> nextboxd-demo.log || { cat nextboxd-demo.log; exit 1; }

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

# The 8 x 8 font of the Next app: sloop_font8.h is unscii-8 (tools/fonts/README.md), made by tools/gen_nextfont.py.
GEN_FONT    := $(SLOOP_MOD)/tools/gen_nextfont.py
FONT_DIR    := $(SLOOP_MOD)/tools/fonts

$(GEN)/sloop_font8.h: $(GEN_FONT) $(FONT_DIR)/unscii-8-ascii.hex
	@mkdir -p $(GEN)
	python3 $(GEN_FONT) $(FONT_DIR)/unscii-8-ascii.hex $@ --source unscii

# The logo of Nextbox on ABOUT (home.c): its 96 x 48 pixel version (docs/logo/nextbox-96x48.txt, made from
# nextbox.svg by tools/raster_logo.py) as its different tiles, the 12 x 6 map of them and its colours
# (tools/gen_logo.py)
GEN_LOGO := $(SLOOP_MOD)/tools/gen_logo.py
$(GEN)/nextbox_logo.h: $(GEN_LOGO) docs/logo/nextbox-96x48.txt
	@mkdir -p $(GEN)
	python3 $(GEN_LOGO) docs/logo/nextbox-96x48.txt $@

# The header picture of the Next app (the installer, the splash): docs/images/nextbox-hero-256x192.png (made from the
# hero image by tools/hero_next.py, run by hand) as the three 16 KB Layer 2 banks and its palette (tools/gen_pic.py).
# One pattern rule (the stem is nextbox) makes all four files in one run.
GEN_PIC := $(SLOOP_MOD)/tools/gen_pic.py
NB_PIC_GEN := $(GEN)/nextbox_pic.h $(GEN)/nextbox_pic0.bin $(GEN)/nextbox_pic1.bin $(GEN)/nextbox_pic2.bin
$(GEN)/%_pic.h $(GEN)/%_pic0.bin $(GEN)/%_pic1.bin $(GEN)/%_pic2.bin: \
		$(GEN_PIC) docs/images/nextbox-hero-256x192.png
	@mkdir -p $(GEN)
	python3 $(GEN_PIC) docs/images/nextbox-hero-256x192.png $(GEN)

# The Next app, nextbox (z88dk in Docker: `make nextbox`, `make run-next APP=nextbox`), and fm1-next-test, the host
# tests of its portable C (no Docker): next/app.mk.
include $(SLOOP_MOD)/next/app.mk
MODULE_TESTS += fm1-next-test

# The screenshots, their second step: tools/shots/shot_draw (shot_draw.h) runs the app's frame of main.c with every
# screen, built for the host as its tests are (next/app.mk SN_SHOT_SRC, so after its include), with shot_core --serve
# as its Pi, each shot of the list (tools/shots/shots.tsv: name, caption, the keys) from the moment of the dump, and
# writes the raw pixels of each; tools/shotpng.py writes them as PNG files. `make screenshots` writes
# docs/manual/images/<name>.png (and removes an image no shot makes); `make screenshots-check` renders into
# $(BUILD)/shots/raw and fails on any image that is not what the app draws now (pixels, not bytes). ABOUT and the
# install screens show SHOT_VERSION: shot_draw takes its own release header (SHOT_GEN/nb_release.h), so the images do
# not change with each commit. SLOOP_SONG_NAME: the song the release copies to the card, as OPEN, SAVE AS and the FILE
# card show it. The install screens and the splash show the picture as a release has it (LPIC_PICTURE): shot_draw
# reads the three banks of NB_PIC_GEN (SHOT_PIC0 to 2) into the host picture banks. test_shots (next/app.mk) checks
# the list and the TRACKS shot.
SHOT_VERSION   := v0.6.7
SHOT_LIST      := $(SHOTS_DIR)/shots.tsv
SHOT_IMAGES    := docs/manual/images
SHOT_RAW        = $(BUILD)/shots/raw
SHOT_GEN        = $(BUILD)/shots/gen
SHOT_DRAW_ARGS  = $(SHOT_DUMP) $(SHOT_LIST) $(SHOT_RAW) $(HOSTDIR)/shot_core $(SLOOP_SONGS) $(SHOT_BLOCKS)
SHOT_DRAW_SRC   = $(addprefix $(SLOOP_MOD)/next/,$(SN_SHOT_SRC))
SHOT_DRAW_FLAGS = -DMB=host_mb -DSHOT_SONG_NAME='"$(SLOOP_SONG_NAME)"' -DLPIC_PICTURE \
  $(foreach i,0 1 2,-DSHOT_PIC$(i)='"$(abspath $(GEN))/nextbox_pic$(i).bin"')
T_FLAGS_shots   = -DSHOT_DRAW_NO_MAIN $(SHOT_DRAW_FLAGS) -DSHOTS_TSV='"$(abspath $(SHOT_LIST))"' \
  -DSHOT_DUMP_FILE='"$(abspath $(SHOT_DUMP))"' -DSHOT_CORE_BIN='"$(abspath $(HOSTDIR))/shot_core"' \
  -DSONG_NXB='"$(abspath $(SLOOP_SONGS))"' -DSHOT_BLOCKS=$(SHOT_BLOCKS)
$(HOSTDIR)/test_shots: $(SHOT_DUMP) $(HOSTDIR)/shot_core $(SHOT_LIST) $(NB_PIC_GEN) $(SLOOP_MOD)/module.mk
$(SHOT_GEN)/nb_release.h: $(SLOOP_MOD)/module.mk $(NB_PLATFORM)/mk/release.mk
	@mkdir -p $(@D)
	@$(call nb_release_h,$(SHOT_VERSION)) > $@
# -iquote: the release header of the screenshots before that of the build ("nb_release.h", found before any -I dir)
$(HOSTDIR)/shot_draw: $(SHOT_DRAW_SRC) $(SHOT_GEN)/nb_release.h $(SN_TESTS_DEP) $(NB_PIC_GEN) $(SLOOP_MOD)/module.mk
	@mkdir -p $(@D)
	$(SN_TESTS_CC) -iquote $(SHOT_GEN) $(SHOT_DRAW_FLAGS) -o $@ $(SHOT_DRAW_SRC)
.PHONY: screenshots screenshots-check shot-raw
shot-raw: $(HOSTDIR)/shot_draw $(SHOT_DUMP) $(HOSTDIR)/shot_core $(SLOOP_SONGS) $(SHOT_LIST)
	rm -rf $(SHOT_RAW)
	@mkdir -p $(SHOT_RAW)
	$(HOSTDIR)/shot_draw $(SHOT_DRAW_ARGS)
screenshots: shot-raw
	@mkdir -p $(SHOT_IMAGES)
	@for r in $(SHOT_RAW)/*.rgb; do n=$$(basename $$r .rgb); \
	  python3 $(SLOOP_MOD)/tools/shotpng.py write $$r $(SHOT_IMAGES)/$$n.png || exit 1; done
	@for p in $(SHOT_IMAGES)/*.png; do [ -e "$$p" ] || continue; n=$$(basename $$p .png); \
	  [ -e $(SHOT_RAW)/$$n.rgb ] || { echo "rm $$p (no shot)"; rm -f $$p; }; done
	@echo "$(SHOT_IMAGES): $$(ls $(SHOT_RAW) | wc -l | tr -d ' ') images"
screenshots-check: shot-raw
	python3 $(SLOOP_MOD)/tools/shotpng.py check $(SHOT_RAW) $(SHOT_IMAGES)

# The diagrams of the manual's synthesis basics: tools/diagrams.py draws them as docs/manual/images/syn-*.svg (the
# curves are computed); test_diagrams (py-test) fails when a committed file is not what it draws now.
.PHONY: diagrams
diagrams:
	python3 $(SLOOP_MOD)/tools/diagrams.py $(SHOT_IMAGES)

# The manual (docs/manual): `make manual` writes $(DIST)/nextbox-manual.pdf and nextbox-manual.html, which Pandoc makes
# in Docker (platform/mk/docs.mk) from the chapters that docs/manual/manual.yaml lists, the screenshots and
# diagrams in docs/manual/images and the cover image (docs/images/nextbox-hero.jpg). Typst makes the PDF with the
# layout of template.typ, in the fonts of the image; the HTML is one file with its images inlined. The sources are
# copied to $(BUILD)/manual/stage first (Typst reads no file outside its root folder, and the cover image lies
# outside docs/manual); the cover and the title show VERSION, which is rewritten only when it changes. `make release`
# carries the PDF (NB_RELEASE_EXTRA).
MANUAL_DIR   := docs/manual
MANUAL_BUILD := $(BUILD)/manual
MANUAL_REL   := $(patsubst $(CURDIR)/%,%,$(MANUAL_BUILD))
MANUAL_SRC   := $(wildcard $(MANUAL_DIR)/*.md $(MANUAL_DIR)/*.yaml $(MANUAL_DIR)/*.typ $(MANUAL_DIR)/*.lua $(MANUAL_DIR)/images/*.png $(MANUAL_DIR)/images/*.svg) \
  docs/images/nextbox-hero.jpg
MANUAL_ARGS   = -d manual.yaml -M subtitle='Version $(VERSION)'
.PHONY: manual manual-version-force
manual: $(DIST)/nextbox-manual.pdf $(DIST)/nextbox-manual.html
$(MANUAL_BUILD)/version: manual-version-force
	@mkdir -p $(@D)
	@echo '$(VERSION)' > $@.tmp; if cmp -s $@.tmp $@; then rm -f $@.tmp; else mv -f $@.tmp $@; fi
# The list of the sources, rewritten only when it changes, so that deleting a chapter or an image restages too.
$(MANUAL_BUILD)/sources: manual-version-force
	@mkdir -p $(@D)
	@echo '$(MANUAL_SRC)' > $@.tmp; if cmp -s $@.tmp $@; then rm -f $@.tmp; else mv -f $@.tmp $@; fi
$(MANUAL_BUILD)/stage.stamp: $(MANUAL_SRC) $(MANUAL_BUILD)/version $(MANUAL_BUILD)/sources
	rm -rf $(MANUAL_BUILD)/stage
	mkdir -p $(MANUAL_BUILD)/stage/logo
	cp -R $(MANUAL_DIR)/. $(MANUAL_BUILD)/stage
	cp docs/images/nextbox-hero.jpg $(MANUAL_BUILD)/stage/logo/
	@touch $@
$(DIST)/nextbox-manual.pdf: $(MANUAL_BUILD)/stage.stamp $(NB_PLATFORM)/docker/pandoc.Dockerfile | pandoc-image
	$(call nb_pandoc,$(MANUAL_REL)/stage,$(MANUAL_ARGS) -s -t typst-smart -V mainfont=Inter \
	  -V codefont='DejaVu Sans Mono' -o nextbox-manual.typ)
	$(call nb_typst,$(MANUAL_REL)/stage,compile nextbox-manual.typ ../nextbox-manual.pdf)
	@mkdir -p $(DIST)
	cp $(MANUAL_BUILD)/nextbox-manual.pdf $@
$(DIST)/nextbox-manual.html: $(MANUAL_BUILD)/stage.stamp $(NB_PLATFORM)/docker/pandoc.Dockerfile | pandoc-image
	$(call nb_pandoc,$(MANUAL_REL)/stage,$(MANUAL_ARGS) -s --embed-resources -o ../nextbox-manual.html)
	@mkdir -p $(DIST)
	cp $(MANUAL_BUILD)/nextbox-manual.html $@

# The release (platform/mk/release.mk): `make release` packs nextbox with nextboxd-fm1 as
# dist/nextbox-installer.nex, the installer, which installs the app on the Next card as NB_INSTALL_NEX (each
# module names its own). A release is built with every dev hook off: its checks cannot see one in the app
# bytes, so these flags are the guard; and with the header picture (banks 37 to 39, next/app.mk PICTURE).
# nb_release.h (platform/mk/release.mk: the version, NB_INSTALL_NEX, NB_FWID) is one of the app's generated headers.
NB_RELEASE_APP       := nextbox
NB_RELEASE_NAME      := nextbox-installer
NB_INSTALL_NEX       := C:/NEXTBOX/NEXTBOX.NEX
NB_RELEASE_MAKEFLAGS := PAGES_CANNED=0 LAUNCH_DEVFILE= PICTURE=1 NB_EMU=0
# The songs the payload carries (the files part, platform/proto/nbpl.h): the app copies each into NB_RELEASE_FILES_DIR
# on the Next card after its launch, when no file of that name is there (next/lfiles.c). House One is the demo song.
NB_RELEASE_FILES     = $(SLOOP_SONGS)
NB_RELEASE_FILE_ARGS = --file '$(SLOOP_SONG_NAME).nxb=$(SLOOP_SONGS)'
NB_RELEASE_FILES_DIR = C:/NEXTBOX/SONGS
# No sloop or SLNX in the release files, the app or nextboxd (the payload binary is the stripped file): run at the end
# of release and of release-broken.
NB_RELEASE_CHECKS    = python3 $(SLOOP_MOD)/tools/namecheck.py --need-names --names $$(ls $(DIST)/* $(DIST)-test/* 2>/dev/null) \
  --strings $(NEXTDIR)/$(NB_RELEASE_APP).nex $(NB_PI_DAEMON).stripped $(NB_TOOLS)/nxdev/nbboot.py \

# The manual's PDF goes in dist/ beside the installer; its HTML too (`make manual` writes both), and
# make release-publish wants both on the draft.
NB_RELEASE_EXTRA     := manual
NB_RELEASE_PUBLISH_ASSETS := nextbox-manual.pdf nextbox-manual.html
# The screenshots show SHOT_VERSION (ABOUT, the install screens), so a release made from a stale one would ship a
# manual whose images name another version: with RELEASE_TAG set (a tagged release) the release fails unless
# SHOT_VERSION is the VERSION; a release without a tag only warns. It runs first, before the build.
.PHONY: shot-version-guard
shot-version-guard:
	@$(SHOT_VERSION_GUARD)
release release-broken: shot-version-guard
SHOT_VERSION_GUARD   = if [ "$(SHOT_VERSION)" = "$(VERSION)" ]; then :; \
  elif [ -n "$(RELEASE_TAG)" ]; then echo "make release: SHOT_VERSION $(SHOT_VERSION) (firmware/sloop/module.mk) is not VERSION $(VERSION): set it, make screenshots, commit, then tag"; exit 1; \
  else echo "warning: SHOT_VERSION $(SHOT_VERSION) is not VERSION $(VERSION); a tagged release needs them equal"; fi
# The generated headers the app's sources include, made before lint-c reads them (a fresh tree has none).
NB_ENGINE_DEPS += $(NB_RELEASE_H) $(GEN)/nextbox_logo.h

# The module's goals that may run together under make's default -j (platform/mk/defs.mk).
NB_PARALLEL_GOALS += gen nextbox fm1-test fm1-next-test fm1-golden-song

# cppcheck: the app's portable C and its host tests (the z88dk-only sources need the z88dk headers), and the host
# tools of the screenshots.
LINT_C_SRC += $(SLOOP_MOD)/next/model.c $(SLOOP_MOD)/next/keys.c $(SLOOP_MOD)/next/dials.c $(SLOOP_MOD)/next/tracks.c \
  $(SLOOP_MOD)/next/names.c $(SLOOP_MOD)/next/cards.c $(SLOOP_MOD)/next/shared.c $(SLOOP_MOD)/next/screens.c \
  $(SLOOP_MOD)/next/screentab.c $(SLOOP_MOD)/next/notes.c \
  $(SLOOP_MOD)/next/applink.c $(SLOOP_MOD)/next/hold.c $(SLOOP_MOD)/next/vals.c $(SLOOP_MOD)/next/pages.c \
  $(SLOOP_MOD)/next/home.c $(SLOOP_MOD)/next/launch.c $(SLOOP_MOD)/next/lscreen.c $(SLOOP_MOD)/next/lpic.c \
  $(SLOOP_MOD)/next/lfiles.c \
  $(wildcard $(SLOOP_MOD)/next/tests/*.c) $(wildcard $(SLOOP_MOD)/tools/shots/*.c)
LINT_C_INC += -I $(SLOOP_MOD)/next -I $(SLOOP_MOD)/next/tests -I $(NB_PLATFORM)/next/common
