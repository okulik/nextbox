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
ZCC   := docker run --rm -v $(NB_MOUNT):/src -w $(ZWD) $(IMAGE) zcc +zxn \
         -subtype=nex -clib=sdcc_iy -SO3 --list --c-code-in-asm -m -create-app

# Warnings fail the build: zcc output (sdcc C and z80asm alike) goes to $(OUT)/<app>.log, and any line with
# ": warning" or "warning at file" (case-insensitive: compiler and assembler diagnostics, not a Docker
# "WARNING: platform mismatch" line) fails the recipe. Checked with the pinned image: sdcc prints its C warnings on
# stderr as "file.c:N: warning NNN: ..." (e.g. 110 in spike.c, since fixed), so they do fail reliably. The
# pinned zcc prints no warnings for its crt or libraries on any of these apps, so no filter is needed.
# $(call build,<sources>,<app>[,<startup>])
define build
	@mkdir -p $(OUT)
	@# zcc output is kept in $(OUT)/<app>.log; any warning in it fails the build (see the note above the macro).
	@# zcc's own exit status is kept via a status file, because plain sh has no pipefail.
	@{ $(ZCC) -startup=$(if $(3),$(3),1) $(1) -o $(ZOUT)/$(2).bin 2>&1; echo $$? >$(OUT)/$(2).rc; } | tee $(OUT)/$(2).log; \
	  rc=`cat $(OUT)/$(2).rc`; rm -f $(OUT)/$(2).rc; \
	  if [ "$$rc" != 0 ]; then echo "zcc failed ($$rc)"; exit 1; fi; \
	  if grep -iE ': warning|warning at file' $(OUT)/$(2).log; then echo "error: zcc warnings in $(2) (lines above)"; rm -f $@; exit 1; fi
	@mv -f $(dir $(firstword $(1)))*.lis $(OUT)/ 2>/dev/null || true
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
