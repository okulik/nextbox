# SPDX-License-Identifier: MIT
# Next apps, built with z88dk in Docker (image pinned in platform/next/Z88DK_IMAGE). Included by a Next app's
# Makefile (platform/next/Makefile; later a module's Next app) for the zcc build macro, and by the top-level
# makefiles (NB_TOP set) for the targets at the end.
#
# The app's Makefile sets BUILD (absolute) and NB_MOUNT, the dir that holds both its sources and $(BUILD): the
# container mounts it at /src. The root Makefile passes the repo root; standalone, it is platform/.
# -startup=1 (default): z88dk's 32-column terminal (font from the ROM), so printf and AT codes work.
# -startup=31: no stdio at all (bank5test, which must not touch the screen).
# Outputs: $(BUILD)/next/<app>.nex, .lis (per-file list), .map
# Two ways to build an app: `build`, one zcc call over all its sources (it writes the .lis files next to the sources,
# then moves them to $(OUT)), or one zcc -c per source and one link (zcc_obj, zcc_link: make runs the compiles in
# parallel and builds again only what changed).
NB_NEXT_MK := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))

ifndef NB_TOP
ifneq ($(filter-out $(NB_MOUNT)/%,$(CURDIR)/ $(BUILD)/),)
$(error NB_MOUNT=$(NB_MOUNT) must hold both $(CURDIR) and BUILD=$(BUILD))
endif
Z88DK_IMAGE := $(NB_NEXT_MK)/../next/Z88DK_IMAGE
IMAGE := $(shell cat $(Z88DK_IMAGE))
OUT   := $(BUILD)/next
# The same paths inside the container.
ZOUT  := /src/$(patsubst $(NB_MOUNT)/%,%,$(OUT))
ZWD   := /src/$(patsubst $(NB_MOUNT)/%,%,$(CURDIR))
ZDOCKER := docker run --rm -v $(NB_MOUNT):/src
ZCC_OPTS := +zxn -subtype=nex -clib=sdcc_iy -SO3 --list --c-code-in-asm
ZCC   := $(ZDOCKER) -w $(ZWD) $(IMAGE) zcc $(ZCC_OPTS) -m -create-app

# Warnings fail the build: zcc output (sdcc C and z80asm alike) goes to $(OUT)/<app>.log, and any line with
# ": warning" or "warning at file" (case-insensitive: compiler and assembler diagnostics, not a Docker
# "WARNING: platform mismatch" line) fails the recipe. Checked with the pinned image: sdcc prints its C warnings on
# stderr as "file.c:N: warning NNN: ..." (e.g. 110 in spike.c, since fixed), so they do fail reliably. The
# pinned zcc prints no warnings for its crt or libraries on any of these apps, so no filter is needed.
# $(call zcc_run,<zcc command>,<log>[,<files>]): its output to the terminal and to <log>; any warning in it fails the
# build (see the note above), and so does its exit status, kept in a status file because plain sh has no pipefail. A
# failure removes the target and <files>.
define zcc_run
	@{ $(1) 2>&1; echo $$? >$(2).rc; } | tee $(2); \
	  rc=`cat $(2).rc`; rm -f $(2).rc; \
	  if [ "$$rc" != 0 ]; then echo "zcc failed ($$rc)"; rm -f $@ $(3); exit 1; fi; \
	  if grep -iE ': warning|warning at file' $(2); then echo "error: zcc warnings in $(2) (lines above)"; \
	    rm -f $@ $(3); exit 1; fi
endef

# $(call build,<sources>,<app>[,<startup>])
define build
	@mkdir -p $(OUT)
	$(call zcc_run,$(ZCC) -startup=$(if $(3),$(3),1) $(1) -o $(ZOUT)/$(2).bin,$(OUT)/$(2).log)
	@mv -f $(dir $(firstword $(1)))*.lis $(OUT)/ 2>/dev/null || true
	@ls -l $@
endef

# One zcc -c per source. zcc runs in the app's copy of its sources, $(OUT)/<app>.src: each file it compiles or
# includes at its path under NB_MOUNT (so relative includes and the paths in the lists are those of the tree), with
# zcc's working dir the app's dir there. The .lis files and anything else zcc writes land in the copy, never in the
# tree, and two apps never write the same file. The generated headers (under BUILD) are not copied: an -I reaches
# them. A compile drops the `#pragma output` lines of its source: the app gives them to the link in a file, and a
# compile fails on one in its source or in a header it depends on. A source or header in the copy that the app no
# longer lists goes when the makefile is read, so a header removed from the list cannot be found in a stale copy.
# $(call zcc_copy,<app>,<files>): the copies of the files (.c .h .asm .inc; paths relative to the app's dir)
zcc_copy = $(addprefix $(OUT)/$(1).src/,$(patsubst $(NB_MOUNT)/%,%,$(filter-out $(BUILD)/%,$(abspath \
  $(filter %.c %.h %.asm %.inc,$(2))))))
# $(call zcc_prune,<app>,<copies>): removes the .c .h .asm .inc files of the app's copy that are not in <copies>
zcc_prune = $(if $(wildcard $(OUT)/$(1).src),$(shell rm -f $(filter-out $(2),$(filter %.c %.h %.asm %.inc,$(shell \
  find $(OUT)/$(1).src -type f)))))
# $(call zcc_copy_rule,<app>,<files>), under $(eval): the rule that makes the copies (once per app, every file)
define zcc_copy_rule
$(call zcc_prune,$(1),$(call zcc_copy,$(1),$(2)))
$(sort $(call zcc_copy,$(1),$(2))): $(OUT)/$(1).src/%: $(NB_MOUNT)/%
	@mkdir -p $$(@D)
	@cp -p $$< $$@
endef
# $(call zcc_o,<source>,<app>): the object of a source, its path with / and .. made _
zcc_o = $(OUT)/$(2).obj/$(subst /,_,$(subst ..,_,$(1))).o
zcc_wd = $(ZOUT)/$(1).src/$(patsubst $(NB_MOUNT)/%,%,$(CURDIR))
# $(call zcc_obj,<source>,<app>,<startup>,<flags>): the recipe of the source's object; its log is <object>.log. A
# failure removes the object and the copies it found newer ($?, all of them when it had no object): a file put back
# within the second of the copy (make 3.81 compares whole seconds) is copied again on the next run.
define zcc_obj
	@mkdir -p $(@D)
	@echo "zcc -c $(1) ($(2))"
	@if grep -nE '^[[:space:]]*#[[:space:]]*pragma[[:space:]]+output' $(filter $(OUT)/$(2).src/%,$^); then \
	  echo "error: #pragma output (lines above) is lost in zcc -c: it goes in the pragma file of the link"; \
	  rm -f $@ $(filter $(OUT)/$(2).src/%,$?); exit 1; fi
	$(call zcc_run,$(ZDOCKER) -w $(call zcc_wd,$(2)) $(IMAGE) zcc $(ZCC_OPTS) -startup=$(3) $(4) -c $(1) \
	  -o /src/$(patsubst $(NB_MOUNT)/%,%,$@),$@.log,$(filter $(OUT)/$(2).src/%,$?))
endef
# $(call zcc_link,<app>,<sources>,<startup>,<flags>,<pragma file>): the recipe of $(OUT)/<app>.nex, from the objects
# of the sources in their order (the link order decides the layout). The pragma file holds the `#pragma output`
# lines (zcc -pragma-include, relative to the app's dir). The lists go to $(OUT)/<source file>.lis, in the order of
# the sources: of two sources with the same file name, the later one's list stays.
define zcc_link
	@mkdir -p $(OUT)
	$(call zcc_run,$(ZDOCKER) -w $(call zcc_wd,$(1)) $(IMAGE) zcc $(ZCC_OPTS) -m -create-app -startup=$(3) $(4) \
	  -pragma-include:$(5) $(patsubst $(NB_MOUNT)/%,/src/%,$(foreach s,$(2),$(call zcc_o,$(s),$(1)))) \
	  -o $(ZOUT)/$(1).bin,$(OUT)/$(1).log)
	@for f in $(addsuffix .lis,$(call zcc_copy,$(1),$(2))); do cp -p $$f $(OUT)/ || exit 1; done
	@ls -l $@
endef

else
# The top-level makefiles (root, platform/Makefile): the platform's Next apps and their host test.
NB_NEXT_MAKE = $(MAKE) --no-print-directory -C $(NB_PLATFORM)/next BUILD=$(BUILD) NB_MOUNT=$(CURDIR)

.PHONY: next next-test
# All the platform's Next apps (run-next builds one).
next:
	+$(NB_NEXT_MAKE) all

next-test:
	+$(NB_NEXT_MAKE) test
endif
