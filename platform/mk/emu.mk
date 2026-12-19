# SPDX-License-Identifier: MIT
# The emulator: CSpect runs the Next app and nextboxd runs on the Mac (rules.mk, after devloop.mk). emu-setup prepares
# the card once. CSpect is not part of the build: CSPECT= is the folder of the user's own copy (CSpect.exe, its
# hdfmonkey/ folder), by default the first .tmp/CSpect*/ that holds CSpect.exe.
.PHONY: emu-setup emu

EMU_CACHE   ?= $(HOME)/.cache/nextbox-emu
EMU_VERSION := 26.11a
EMU_URL     := https://downloads.specnext.com/distro/$(EMU_VERSION)/sn-emulator-$(EMU_VERSION).zip
EMU_ZIP     := $(EMU_CACHE)/sn-emulator-$(EMU_VERSION).zip
EMU_DIR     := $(BUILD)/emu
EMU_CARD    := $(EMU_DIR)/cspect-next-1gb.img
EMU_READY   := $(EMU_DIR)/card.ready
EMU_ROMS    := enNextZX.rom enNxtmmc.rom
EMUCARD     := python3 $(NB_TOOLS)/emu/emucard.py

CSPECT ?=
ifeq ($(CSPECT),)
CSPECT := $(patsubst %/CSpect.exe,%,$(firstword $(wildcard .tmp/CSpect*/CSpect.exe)))
endif

# CSpect's own hdfmonkey for this machine, copied next to the card (the zip keeps no execute bit). When CSpect's
# folder has none, $(EMU_DIR)/hdfmonkey is missing and emucard.py falls back to mtools in Docker.
EMU_HDF_ARCH = $(strip $(if $(filter Darwin,$(shell uname -s)), \
  $(if $(filter arm64,$(shell uname -m)),macos-mn,macos-intel),linux-musl))

# $(call EMU_PUT,<file>,<path on the card>) and $(call EMU_RENAME,<old>,<new>): one edit of the card; the card is
# $(EMU_CARD), the tool the copy of hdfmonkey in $(EMU_DIR) when it is there.
EMU_PUT    = $(EMUCARD) --hdfmonkey $(EMU_DIR)/hdfmonkey put $(EMU_CARD) $(1) $(2)
EMU_RENAME = $(EMUCARD) --hdfmonkey $(EMU_DIR)/hdfmonkey rename $(EMU_CARD) $(1) $(2)

# The tools emu-setup needs, checked when it is a goal (a rule that needs them would first make the zip).
ifneq ($(filter emu-setup emu,$(MAKECMDGOALS)),)
$(if $(shell command -v mono),,$(error mono not found: brew install mono))
$(if $(CSPECT),,$(error CSpect not found: download it from https://mdf200.itch.io/cspect, unpack it and pass \
  CSPECT=/path/to/CSpect, or unpack it in .tmp/))
$(if $(wildcard $(CSPECT)/CSpect.exe),,$(error $(CSPECT)/CSpect.exe not found: CSPECT= is the folder of CSpect.exe))
endif

# The zip is made only when the card or a ROM is missing, never because it is newer than the card: the card holds
# the edits and the apps put on it, so it is unpacked once and kept.
EMU_ROMFILES := $(addprefix $(CSPECT)/,$(EMU_ROMS))
EMU_NEED_ZIP := $(if $(and $(wildcard $(EMU_CARD)),$(filter 2,$(words $(wildcard $(EMU_ROMFILES))))),,$(EMU_ZIP))

$(EMU_ZIP):
	mkdir -p $(EMU_CACHE)
	@echo 'emu-setup: downloading $(EMU_URL) (about 70 MB)'
	curl -fsSL -o $@.part $(EMU_URL)
	mv $@.part $@

$(EMU_CARD): | $(EMU_NEED_ZIP)
	mkdir -p $(EMU_DIR)
	unzip -p $(EMU_ZIP) cspect-next-1gb.img > $@.part
	mv $@.part $@

$(EMU_ROMFILES): $(CSPECT)/%: | $(EMU_NEED_ZIP)
	unzip -q -j -o -d $(CSPECT) $(EMU_ZIP) $*

# The card boots into the app: autoexec.1st (the Welcome program) steps aside, autoexec.bas loads /nextbox.nex.
$(EMU_READY): $(EMU_CARD) $(NB_TOOLS)/emu/emucard.py
	rm -f $(EMU_DIR)/hdfmonkey
	if cp $(CSPECT)/hdfmonkey/$(EMU_HDF_ARCH)/hdfmonkey $(EMU_DIR)/hdfmonkey 2>/dev/null; then \
	  chmod +x $(EMU_DIR)/hdfmonkey; xattr -d com.apple.quarantine $(EMU_DIR)/hdfmonkey 2>/dev/null; true; fi
	$(EMUCARD) autoexec nextbox.nex $(EMU_DIR)/autoexec.bas
	$(call EMU_RENAME,nextzxos/autoexec.1st,nextzxos/autoexec.off)
	$(call EMU_PUT,$(EMU_DIR)/autoexec.bas,nextzxos/autoexec.bas)
	touch $@
	@echo "emu-setup: the card $(EMU_CARD) and CSpect in $(CSPECT) are ready"

# No recipe: a run that made nothing says so (make: Nothing to be done for 'emu-setup').
emu-setup: $(EMU_ROMFILES) $(EMU_READY)

# emu APP=nextbox [EMU_ARGS=...]: the app ($(NEXTDIR)/<app>.nex) and the emulator daemon are built, the app is put
# on the card as <app>.nex with an autoexec that loads it, then emurun.py runs CSpect from $(CSPECT) and, once its
# DeZog port answers, nextboxd (sockets and locks in $(EMU_DIR)); Ctrl+C stops both. EMU_ARGS go to nextboxd last.
EMU_PORT        ?= 11000
EMU_CSPECT_ARGS ?= -w2 -zxnext -nextrom -sound -esc
EMU_DAEMON_ARGS  = --link dzrp --dzrp 127.0.0.1:$(EMU_PORT) --device default --sock $(EMU_DIR)/nextboxd.sock \
  --lock $(EMU_DIR)/nextboxd.lock --spilock $(EMU_DIR)/spi.lock

ifneq ($(filter emu,$(MAKECMDGOALS)),)
$(if $(filter command line environment,$(origin APP)),,$(error emu needs APP=<app>, e.g. make emu APP=nextbox))
endif

emu: emu-setup $(NEXTDIR)/$(APP).nex $(NB_EMU_DAEMON)
	$(EMUCARD) autoexec $(APP).nex $(EMU_DIR)/autoexec-$(APP).bas
	$(call EMU_PUT,$(NEXTDIR)/$(APP).nex,$(APP).nex)
	$(call EMU_PUT,$(EMU_DIR)/autoexec-$(APP).bas,nextzxos/autoexec.bas)
	python3 $(NB_TOOLS)/emu/emurun.py --port $(EMU_PORT) --dir $(CSPECT) \
	  mono CSpect.exe $(EMU_CSPECT_ARGS) -mmc=$(EMU_CARD) -- \
	  $(NB_EMU_DAEMON) $(EMU_DAEMON_ARGS) $(EMU_ARGS)
