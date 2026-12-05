# SPDX-License-Identifier: GPL-3.0-only
# The SLOOP Next app (z88dk in Docker, through platform/mk/next.mk). Run by the root Makefile (firmware/sloop/
# module.mk: `make sloop-next`, `make run-next APP=tilespike`), which passes BUILD, NB_MOUNT (the repo root) and GEN
# (the generated headers: the fonts). Output goes to $(BUILD)/next like the platform apps.
# Only the tilemap spike for now (T13); T14 adds the app.
BUILD    ?= $(abspath ../../../build)
NB_MOUNT ?= $(abspath ../../..)
GEN      ?= $(BUILD)/gen
include ../../../platform/mk/next.mk

PNC   := ../../../platform/next/common
PPROTO := ../../../platform/proto
ZGEN  := /src/$(patsubst $(NB_MOUNT)/%,%,$(GEN))
# The mailbox in MMU slot 1, so all of bank 5 is the screen (docs/next-memory.md): every file that includes
# mailbox.h is built with it.
APP_FLAGS := -DMB_SLOT=1 -I$(PNC) -I$(ZGEN)
COMMON_SRC := $(PNC)/mailbox.c $(PNC)/pages.c $(PNC)/pages_next.c $(PNC)/cmdring.c $(PNC)/stread.c $(PNC)/evring.c \
  $(PNC)/kbd.asm
COMMON_DEP := $(COMMON_SRC) $(PNC)/kbd.h $(PNC)/mailbox.h $(PNC)/pages.h $(PNC)/cmdring.h $(PNC)/stread.h \
  $(PNC)/evring.h $(PNC)/nextreg.h $(PPROTO)/slnx.h ../../../platform/next/Z88DK_IMAGE
FONTS := $(addprefix $(GEN)/,sloop_font8.h sloop_font8_or.h sloop_font8_even.h sloop_font8_odd.h)

APPS := tilespike
.PHONY: all $(APPS) clean
all: $(APPS)
tilespike: $(OUT)/tilespike.nex

# -startup=31: no stdio (z88dk terminal output reads the ROM font, and the ROM is not in reach after mb_open).
TILESPIKE_SRC := tilespike.c scr.c $(COMMON_SRC)
$(OUT)/tilespike.nex: $(TILESPIKE_SRC) scr.h $(COMMON_DEP) $(FONTS)
	$(call build,$(TILESPIKE_SRC) $(APP_FLAGS),tilespike,31)
	@mv -f $(PNC)/*.lis $(OUT)/ 2>/dev/null || true

clean:
	rm -f $(OUT)/tilespike.*
