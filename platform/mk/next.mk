# SPDX-License-Identifier: MIT
# The Next apps, built with z88dk in Docker (ZCC, defs.mk), and the host tests of their portable C (rules.mk).
#
# A Next app (the platform's below; a module registers its own in its module.mk): NB_NEXT_APPS += <app>, and
#   <app>_DIR      its dir, relative to the top dir: zcc works there
#   <app>_SRC      its sources (.c .asm), relative to <app>_DIR, in link order (the link order decides the layout)
#   <app>_DEP      every other file its sources read (.h .inc, a .c they include), relative to <app>_DIR, and the
#                  files under BUILD they need (generated headers, stamps)
#   <app>_PRAGMA   the file of its `#pragma output` lines, relative to <app>_DIR (none when empty)
#   <app>_STARTUP  zcc -startup: 1 (the default) is z88dk's 32-column terminal with the ROM font, so printf and AT
#                  codes work; 31 is no stdio (an app that must not touch the screen)
#   <app>_FLAGS    zcc flags of every compile and of the link
#   <app>_LINK     more prerequisites of the link
#   <app>_CHECK    a command run after the link; its failure removes the NEX
# Outputs: $(NEXTDIR)/<app>.nex, .map, .log and a .lis per source. The goal <app> makes the NEX.
#
# One zcc -c per source and one link: make runs the compiles in parallel and builds again only what changed. zcc runs
# in the app's copy of its sources, $(NEXTDIR)/<app>.src: each file it compiles or includes at its path under the top
# dir (so relative includes and the paths in the lists are those of the tree), with zcc's work dir the app's dir
# there. The .lis files and anything else zcc writes land in the copy, never in the tree, and two apps never write the
# same file. The files under BUILD are not copied: an -I reaches them. A compile drops the `#pragma output` lines of
# its source: the app gives them to the link in its pragma file, and a compile fails on one in its source or in a file
# of <app>_DEP. Each object depends on its source, every file of <app>_DEP and the image; the link on the objects, the
# pragma file and <app>_LINK. zcc -c also drops what zcc's pre-pass finds in a one-shot build (-autoformat: the
# CRT_printf_format of the printf formats used), so an app that needs float printf (%f %e %g) says so in its pragma
# file (`#pragma printf ...` or CLIB_OPT_PRINTF).
ifneq ($(filter-out $(NB_MOUNT)/%,$(BUILD)/),)
$(error BUILD=$(BUILD) must be under the top dir $(NB_MOUNT), mounted at /src for z88dk)
endif

# Warnings fail the build: zcc output (sdcc C and z80asm alike) goes to a log, and any line with ": warning" or
# "warning at file" (case-insensitive: compiler and assembler diagnostics, not a Docker "WARNING: platform mismatch"
# line) fails the recipe. Checked with the pinned image: sdcc prints its C warnings on stderr as
# "file.c:N: warning NNN: ...", so they do fail reliably. The pinned zcc prints no warnings for its crt or libraries
# on any of these apps, so no filter is needed.
# $(call zcc_run,<zcc command>,<log>,<files>): its output to the terminal and to <log>; any warning in it fails the
# build, and so does its exit status, kept in a status file because plain sh has no pipefail. A failure removes the
# target and <files>.
define zcc_run
	@{ $(1) 2>&1; echo $$? >$(2).rc; } | tee $(2); \
	  rc=`cat $(2).rc`; rm -f $(2).rc; \
	  if [ "$$rc" != 0 ]; then echo "zcc failed ($$rc)"; rm -f $@ $(3); exit 1; fi; \
	  if grep -iE ': warning|warning at file' $(2); then echo "error: zcc warnings in $(2) (lines above)"; \
	    rm -f $@ $(3); exit 1; fi
endef

# $(call zcc_copy,<app>,<files>): the copies of the .c .h .asm .inc files among <files> (relative to the app's dir)
zcc_copy = $(addprefix $(NEXTDIR)/$(1).src/,$(patsubst $(NB_MOUNT)/%,%,$(abspath $(addprefix $($(1)_DIR)/,$(filter \
  %.c %.h %.asm %.inc,$(filter-out $(BUILD)/%,$(2)))))))
zcc_copies = $(sort $(call zcc_copy,$(1),$($(1)_SRC) $($(1)_DEP) $($(1)_PRAGMA)))
# $(call zcc_prune,<app>): removes the .c .h .asm .inc files of the app's copy that it no longer lists, when the
# makefile is read (never under make -n), so a header removed from the list cannot be found in a stale copy.
zcc_prune = $(if $(NB_DRYRUN),,$(if $(wildcard $(NEXTDIR)/$(1).src),$(shell rm -f $(filter-out \
  $(call zcc_copies,$(1)),$(filter %.c %.h %.asm %.inc,$(shell find $(NEXTDIR)/$(1).src -type f))))))
# $(call zcc_o,<source>,<app>): the object of a source, its path with / and .. made _
zcc_o  = $(NEXTDIR)/$(2).obj/$(subst /,_,$(subst ..,_,$(1))).o
# $(call zcc_wd,<app>): zcc's work dir, the app's dir in its copy, inside the container
zcc_wd = /src/$(patsubst $(NB_MOUNT)/%,%,$(NEXTDIR))/$(1).src/$(patsubst $(NB_MOUNT)/%,%,$(abspath $($(1)_DIR)))

# $(call zcc_obj,<source>,<app>): the recipe of the source's object; its log is <object>.log. A failure removes the
# object and the source's copy, so a file put back within the second of the copy (make 3.81 compares whole seconds)
# is copied again on the next run; never the other copies, which the compiles running at the same time read.
define zcc_obj
	@mkdir -p $(@D)
	@echo "zcc -c $(1) ($(2))"
	@if grep -nE '^[[:space:]]*#[[:space:]]*pragma[[:space:]]+output' $(filter $(NEXTDIR)/$(2).src/%,$^); then \
	  echo "error: #pragma output (lines above) is lost in zcc -c: it goes in the pragma file of the link"; \
	  rm -f $@ $(call zcc_copy,$(2),$(1)); exit 1; fi
	$(call zcc_run,$(call ZCC,$(call zcc_wd,$(2))) -startup=$(or $($(2)_STARTUP),1) $($(2)_FLAGS) -c $(1) \
	  -o /src/$(patsubst $(NB_MOUNT)/%,%,$@),$@.log,$(call zcc_copy,$(2),$(1)))
endef

# $(call zcc_link,<app>): the recipe of $(NEXTDIR)/<app>.nex, from the objects of its sources in their order. The
# lists go to $(NEXTDIR)/<source file>.lis, in the order of the sources (of two sources with the same file name, the
# later one's list stays; each copied whole, then renamed, as another app may write the same name at once).
define zcc_link
	@mkdir -p $(NEXTDIR)
	$(call zcc_run,$(call ZCC,$(call zcc_wd,$(1))) -m -create-app -startup=$(or $($(1)_STARTUP),1) $($(1)_FLAGS) \
	  $(if $($(1)_PRAGMA),-pragma-include:$($(1)_PRAGMA)) $(patsubst $(NB_MOUNT)/%,/src/%,$(foreach \
	  s,$($(1)_SRC),$(call zcc_o,$(s),$(1)))) -o /src/$(patsubst $(NB_MOUNT)/%,%,$(NEXTDIR))/$(1).bin,$(NEXTDIR)/$(1).log)
	@for f in $(addsuffix .lis,$(call zcc_copy,$(1),$($(1)_SRC))); do cp -p $$f $(NEXTDIR)/$(1).lis.tmp && \
	  mv -f $(NEXTDIR)/$(1).lis.tmp $(NEXTDIR)/$${f##*/} || exit 1; done
	@ls -l $@
	$(if $($(1)_CHECK),@$($(1)_CHECK) || { rm -f $@; exit 1; })
endef

# $(call nb_next_app,<app>) and $(call nb_next_obj,<app>,<source>), under $(eval): the rules of an app
define nb_next_app
.PHONY: $(1)
$(1): $(NEXTDIR)/$(1).nex
$(call zcc_prune,$(1))
$(1)_OBJDEP := $(call zcc_copy,$(1),$($(1)_DEP)) $(filter $(BUILD)/%,$($(1)_DEP)) $(Z88DK_IMAGE_FILE)
$(call zcc_copies,$(1)): $(NEXTDIR)/$(1).src/%: $(NB_MOUNT)/%
	@mkdir -p $$(@D)
	@cp -p $$< $$@
$(NEXTDIR)/$(1).nex: $(foreach s,$($(1)_SRC),$(call zcc_o,$(s),$(1))) $(call zcc_copy,$(1),$($(1)_PRAGMA)) $($(1)_LINK)
	$$(call zcc_link,$(1))
endef
define nb_next_obj
$(call zcc_o,$(2),$(1)): $(call zcc_copy,$(1),$(2)) $($(1)_OBJDEP)
	$$(call zcc_obj,$(2),$(1))
endef

# The platform's apps (`make next`; run-next builds one): hello (the dev loop's first app), nbdev (the resident dev
# launcher: launcher/nbdev.c and tools/nxdev/push.py), spike (the mailbox, the 1 kHz keyboard scan on CTC 0, the
# event ring: make smoke) and kbdtest (the keyboard library on synthetic rows through kbd_decode, for make kbdcheck).
NEXT_APPS := hello nbdev spike kbdtest
NB_NEXT_APPS += $(NEXT_APPS)
NX := $(NB_PLATFORM)/next
NX_DEP := common/nextreg.h common/frame.h
NX_RING_SRC := common/mailbox.c common/pages.c common/pages_next.c common/cmdring.c common/stread.c common/evring.c \
  common/kbd.asm
NX_RING_DEP := common/kbd.h common/mailbox.h common/pages.h common/cmdring.h common/stread.h common/evring.h \
  ../proto/nbnx.h $(NX_DEP)
$(foreach a,$(NEXT_APPS),$(eval $(a)_DIR := $(NX)))
hello_SRC     := hello/hello.c
hello_DEP     := $(NX_DEP)
nbdev_SRC     := launcher/nbdev.c common/pages.c
nbdev_DEP     := common/pages.h $(NX_DEP)
nbdev_PRAGMA  := launcher/zpragma.inc
spike_SRC     := spike/spike.c $(NX_RING_SRC) common/farea.c ../proto/crc32.c
spike_DEP     := common/farea.h ../proto/crc32.h $(NX_RING_DEP)
spike_PRAGMA  := spike/zpragma.inc
kbdtest_SRC   := kbdtest/kbdtest.c $(NX_RING_SRC)
kbdtest_DEP   := $(NX_RING_DEP)
kbdtest_PRAGMA := kbdtest/zpragma.inc

$(foreach a,$(NB_NEXT_APPS),$(eval $(call nb_next_app,$(a)))$(foreach s,$($(a)_SRC),$(eval $(call \
  nb_next_obj,$(a),$(s)))))

.PHONY: next next-test
next: $(NEXT_APPS)

# next/tests: the Next app's portable C (evring.c, cmdring.c, stread.c, pages.c, bulk.c, farea.c), the CRC-32 and the
# version order (proto/nbver.c, on the table tools/nxdev/tests/test_nbpack.py reads too), the Pi console reader and
# the launch of a release (uart.c, nbboot.c, through fakes of the console, the Pi loader and the card); host cc.
NEXT_CC := $(NB_HOSTCC) -O2 $(NB_WARN)
NEXT_TESTS := test_evring test_cmdring test_stread test_pages test_bulk test_crc32 test_nbver test_farea test_uart \
  test_nbboot

$(HOSTDIR)/test_evring: $(NX)/tests/test_evring.c $(NX)/common/evring.c $(NX)/common/evring.h $(PROTO)/nbnx.h \
  $(PTEST)/t.h
$(HOSTDIR)/test_cmdring: $(NX)/tests/test_cmdring.c $(NX)/common/cmdring.c $(NX)/common/cmdring.h $(PROTO)/nbnx.h \
  $(PTEST)/t.h
$(HOSTDIR)/test_stread: $(NX)/tests/test_stread.c $(NX)/common/stread.c $(NX)/common/stread.h $(PROTO)/nbnx.h \
  $(PTEST)/t.h
$(HOSTDIR)/test_pages: $(NX)/tests/test_pages.c $(NX)/common/pages.c $(NX)/common/pages.h $(PTEST)/t.h
$(HOSTDIR)/test_bulk: $(NX)/tests/test_bulk.c $(NX)/common/bulk.c $(NX)/common/bulk.h $(PROTO)/nbnx.h $(PTEST)/t.h
$(HOSTDIR)/test_crc32: $(NX)/tests/test_crc32.c $(PROTO)/crc32.c $(PROTO)/crc32.h $(PTEST)/t.h
$(HOSTDIR)/test_nbver: $(NX)/tests/test_nbver.c $(PROTO)/nbver.c $(PROTO)/nbver.h $(PROTO)/nbver_cases.txt $(PTEST)/t.h
$(HOSTDIR)/test_nbver: NEXT_TFLAGS := -DNBVER_CASES='"$(abspath $(PROTO)/nbver_cases.txt)"'
$(HOSTDIR)/test_farea: $(NX)/tests/test_farea.c $(NX)/common/farea.c $(NX)/common/farea.h $(PROTO)/nbnx.h $(PTEST)/t.h
$(HOSTDIR)/test_uart: $(NX)/tests/test_uart.c $(NX)/common/uart.c $(NX)/common/uart.h $(PTEST)/t.h
$(HOSTDIR)/test_nbboot: $(NX)/tests/test_nbboot.c $(addprefix $(NX)/common/,nbboot.c nbboot.h uart.c uart.h esx.h \
  mailbox.h) $(addprefix $(PROTO)/,nbpl.h nbver.c nbver.h crc32.c crc32.h) $(PTEST)/t.h

# Each test is its own file, with the code under test included.
$(addprefix $(HOSTDIR)/,$(NEXT_TESTS)): $(HOSTDIR)/%: $(NX)/tests/%.c
	@mkdir -p $(@D)
	$(NEXT_CC) $(NEXT_TFLAGS) -o $@ $<

next-test: $(addprefix $(HOSTDIR)/,$(NEXT_TESTS))
	@for t in $(NEXT_TESTS); do echo $(HOSTDIR)/$$t; $(HOSTDIR)/$$t || exit 1; done
