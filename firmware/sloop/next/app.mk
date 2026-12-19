# SPDX-License-Identifier: GPL-3.0-only
# The SLOOP Next app, nextbox (main.c), registered with the platform's Next build (platform/mk/next.mk: NB_NEXT_APPS,
# z88dk in Docker), and the host tests of its portable C (fm1-next-test). Included by module.mk. Output goes to
# $(NEXTDIR) like the platform apps, the host tests to $(HOSTDIR). The app's lists and the tests' table are relative
# to its dir, SN; PNC and PPROTO are the platform's next/common and proto from there (SN_UP: the way up to the top).
SN     := $(patsubst %/,%,$(dir $(lastword $(MAKEFILE_LIST))))
SN_UP  := $(subst $(nb_space),/,$(patsubst %,..,$(subst /, ,$(SN))))
PNC    := $(SN_UP)/$(NB_PLATFORM)/next/common
PPROTO := $(SN_UP)/$(NB_PLATFORM)/proto
ZGEN   := /src/$(patsubst $(NB_MOUNT)/%,%,$(GEN))

# The mailbox in MMU slot 1, so all of bank 5 is the screen (docs/next-memory.md): every file that includes
# mailbox.h is built with it.
APP_FLAGS := -DMB_SLOT=1 -I$(PNC) -I$(ZGEN)
COMMON_SRC := $(PNC)/mailbox.c $(PNC)/pages.c $(PNC)/pages_next.c $(PNC)/cmdring.c $(PNC)/stread.c $(PNC)/evring.c \
  $(PNC)/kbd.asm
COMMON_DEP := $(PNC)/kbd.h $(PNC)/mailbox.h $(PNC)/pages.h $(PNC)/cmdring.h $(PNC)/stread.h $(PNC)/evring.h \
  $(PNC)/nextreg.h $(PPROTO)/nbnx.h

# -startup=31: no stdio (z88dk terminal output reads the ROM font, and the ROM is not in reach after mb_open).
# Banked (docs/next-memory.md): tracks.c and rec.c go to the screen bank 24 (with ring_at of tracks.c, tracks_ram.asm),
# cards.c to 25, steps.c and erase.c to 26 (with the variables of erase.c, erase_ram.asm), drums.c to 27 (with model.c
# and the state buffers, model_ram.asm, and lmap.c), notes.c to 29, savel.c, song.c and the four layers (lpunch.c,
# lroll.c, lkey.c, lmix.c, and keybed.c) to 30 (with the variables of savel.c and song.c, song_ram.asm), files.c to 31
# (with its variables, files_ram.asm, and the platform farea.c, which it includes: only the file job uses it), open.c
# and saveas.c to 32 (with the variables of open.c, open_ram.asm), pages.c to 33 (with its image and variables,
# pages_ram.asm), home.c to 34 (HOME, ABOUT and the logo, with its image and variables, home_ram.asm), the code of
# mouse_init.c (the pointer set up once, after the launch) to 36 with the launch screens (below); names.c,
# shared.c, applink.c and vals.c to the shared page (PAGE_56, bank 28), by the codeseg and constseg pragmas of each
# file. bulk.c (the platform bk_copy), hold.c and esx.asm (esx_call: files.c, open.c and saveas.c call it from two
# banks) stay resident. The IM2 table moves to 0x5800 in bank 5 (kbd.h KBD_IM2_I: the C flag and the assembler flag
# both, or kbd.asm keeps 0xFE00), since slot 7 is now the screen window. mapcheck.py checks the budget after the link
# (resident under 0xBF00, each bank 16 KB but banks 31 and 32 8 KB, bank 33 up to its buffers at 0xF500 in its second
# page, 13,568 bytes, and bank 34 up to its buffers at 0xFC00, 15,360 bytes: pg_fetch maps the second bulk page into
# slot 6; the shared page code under 0x1000) and fails the build past it. The logo of ABOUT is $(GEN)/nextbox_logo.h
# (tools/gen_logo.py, from docs/logo/nextbox-96x48.txt: module.mk).
# PAGES_CANNED=1 builds a dev hook: pages.c draws canned page images ($(GEN)/sloop_canned.h, tools/gen_canned.py: ENV +
# LFO, FX, EDIT ANALOG and GLO of the mockups) in place of the Pi's, on the row of TRACKS (screentab.c), so the app
# starts on them; SPACE shows the next. A change of the flag builds the app again (nextbox.canned holds the value it was
# built with): `make run-next APP=nextbox PAGES_CANNED=1` to run it, a plain `make nextbox` to go back.
# CANNED=FX,ENVLFO,EDIT,GLO puts another first (the screens and their order, gen_canned.py --screens), to time each full
# draw on the KS3. That build never copies from the Pi.
# The launch of a release (launch.h): launch.c to bank 35, with the platform nbboot.c, uart.c, nbboot_next.c and
# proto/nbver.c, which it includes; lscreen.c (the texts and the install screen) and lpic.c (Layer 2, the copper and the
# copy of the picture, with its line buffer, lpic_ram.asm) to bank 36; both banks at most 8 KB (mapcheck); their state
# nbb and the launch block in bank 5 under the IM2 jump (launch.h). The files step of the launch, lfiles.c, goes to
# bank 25 with cards.c, with the platform nbfiles.c and nbfiles_next.c, which it includes, and its buffer
# (lfiles_ram.asm); its state nbf in bank 5 after nbb (launch.h NBF_ADDR). The version on ABOUT and the installed file
# come from $(GEN)/nb_release.h (platform/mk/release.mk). LAUNCH_DEVFILE=<path> (empty: off) builds the
# dev hook: a pushed app (no NEX handle) opens that file on the card and takes it as its own, so `make run-next
# APP=nextbox LAUNCH_DEVFILE=C:/DEV/nextbox.nex` runs an install, and LAUNCH_DEVFILE=C:/NEXTBOX/NEXTBOX.NEX a start. It
# joins the stamp of PAGES_CANNED (a change builds the app again) and reaches launch.c as $(GEN)/sloop_launch.h. A
# release is built with it empty (module.mk NB_RELEASE_MAKEFLAGS).
# The header picture ($(GEN)/nextbox_pic0.bin to 2.bin, module.mk NB_PIC_GEN) goes into the NEX as banks 37 to 39
# (lpic_data.asm, LPIC_PICTURE: lpic_present) when PICTURE=1, which a release sets (module.mk NB_RELEASE_MAKEFLAGS),
# or LAUNCH_DEVFILE is set (an install test); a plain `make nextbox` leaves the 48 KB out. PICTURE joins the stamp. A
# build with the picture passes --picture to mapcheck: the three banks must be in its map.
# Each object is built again when its source changes, or any header or .inc of the app, a generated header (but
# nb_release.h: only its includers, below), the flags (nextbox.canned) or the image. The `#pragma output` lines of the
# app are in zpragma.inc, given to the link.
NB_NEXT_APPS    += nextbox
nextbox_DIR     := $(SN)
nextbox_SRC     := main.c model.c scr.c keys.c dials.c screens.c screentab.c names.c shared.c tracks.c tracks_ram.asm \
  rec.c steps.c cards.c notes.c drums.c erase.c erase_ram.asm model_ram.asm mouse.c applink.c hold.c vals.c savel.c \
  song.c song_ram.asm files.c files_ram.asm open.c open_ram.asm saveas.c lpunch.c lroll.c lkey.c lmix.c keybed.c \
  lmap.c pages.c pages_ram.asm home.c home_ram.asm launch.c lscreen.c lpic.c lpic_ram.asm mouse_init.c lfiles.c \
  lfiles_ram.asm $(PNC)/bulk.c $(PNC)/esx.asm $(COMMON_SRC)
nextbox_DEP     := model.h scr.h keys.h dials.h screens.h names.h shared.h tracks.h rec.h steps.h cards.h notes.h \
  drums.h erase.h mouse.h layout.h applink.h hold.h vals.h savel.h song.h files.h fname.h open.h saveas.h lpunch.h \
  lroll.h lkey.h lmix.h keybed.h pages.h home.h theme.h tiletext.h $(GEN)/nextbox_logo.h $(PNC)/bulk.h \
  $(PNC)/esx.h $(PNC)/farea.c $(PNC)/farea.h $(PPROTO)/crc32.h \
  ../proto/sloop_cmd.h ../proto/sloop_state.h ../proto/sloop_pattern.h ../proto/sloop_page.h $(GEN)/sloop_bank.h \
  $(GEN)/sloop_ids.h $(GEN)/sloop_font8.h $(NEXTDIR)/nextbox.canned \
  launch.h lpic.h $(GEN)/nextbox_pic.h $(GEN)/sloop_launch.h $(PNC)/nbboot.c $(PNC)/nbboot.h $(PNC)/nbboot_next.c \
  $(PNC)/uart.c $(PNC)/uart.h $(PPROTO)/nbver.c $(PPROTO)/nbver.h $(PPROTO)/nbpl.h $(PNC)/nbfiles.c $(PNC)/nbfiles.h \
  $(PNC)/nbfiles_next.c $(COMMON_DEP)
nextbox_PRAGMA  := zpragma.inc
nextbox_STARTUP := 31
nextbox_FLAGS   := $(APP_FLAGS) -DKBD_IM2_I=0x58 -Ca-DKBD_IM2_I=0x58
nextbox_LINK    := $(SLOOP_MOD)/tools/mapcheck.py
nextbox_CHECK   := python3 $(SLOOP_MOD)/tools/mapcheck.py $(NEXTDIR)/nextbox.map
PAGES_CANNED ?= 0
CANNED ?= ENVLFO,FX,EDIT,GLO
LAUNCH_DEVFILE ?=
ifneq ($(findstring ",$(LAUNCH_DEVFILE))$(findstring ',$(LAUNCH_DEVFILE))$(findstring \,$(LAUNCH_DEVFILE)),)
$(error LAUNCH_DEVFILE=$(LAUNCH_DEVFILE): a path on the card, with no quote or backslash)
endif
ifeq ($(PAGES_CANNED),1)
nextbox_FLAGS += -DPAGES_CANNED
nextbox_DEP += $(GEN)/sloop_canned.h
endif
PICTURE ?= 0
ifneq ($(filter 1,$(PICTURE))$(LAUNCH_DEVFILE),)
nextbox_SRC += lpic_data.asm
nextbox_FLAGS += -DLPIC_PICTURE -Ca-I$(ZGEN)
nextbox_DEP += $(NB_PIC_GEN)
nextbox_CHECK += --picture
endif
# nb_release.h carries the version, which changes with every commit: only the sources that include it (found here)
# depend on it, so a new version compiles those and links. A file of nextbox_DEP that included it would hide it
# from its includers: the build stops instead.
NEXTBOX_REL := $(shell cd $(SN) && grep -lE 'include[[:space:]]*["<]nb_release\.h' $(filter-out $(BUILD)/%,\
  $(nextbox_SRC) $(nextbox_DEP)) $(nextbox_PRAGMA))
ifneq ($(filter-out $(nextbox_SRC),$(NEXTBOX_REL)),)
$(error $(filter-out $(nextbox_SRC),$(NEXTBOX_REL)): only a source of nextbox_SRC includes nb_release.h (next/app.mk))
endif
$(foreach s,$(NEXTBOX_REL),$(eval nextbox_DEP_$(s) := $(NB_RELEASE_H)))
# A change of the flags removes the objects, the NEX and the headers of the flags when the makefile is read
# (nb_flags_check, platform/mk/defs.mk; `make release` right after a dev build), for a run that builds the app: the
# goal nextbox, or run-next APP=nextbox. Another goal that needs the NEX finds a new nextbox.canned (its rule writes
# it when the flags differ), so the objects are older than it.
NEXTBOX_FLAGS := $(strip $(PAGES_CANNED) $(CANNED) $(PICTURE) $(LAUNCH_DEVFILE))
ifneq ($(filter nextbox,$(MAKECMDGOALS) $(if $(filter run-next,$(MAKECMDGOALS)),$(APP))),)
$(call nb_flags_check,$(NEXTDIR)/nextbox.canned,$(NEXTBOX_FLAGS),$(NEXTDIR)/nextbox.obj/*.o $(NEXTDIR)/nextbox.nex \
  $(GEN)/sloop_launch.h $(GEN)/sloop_canned.h)
endif
$(NEXTDIR)/nextbox.canned: FORCE
	@mkdir -p $(@D)
	@printf '%s\n' '$(NEXTBOX_FLAGS)' | cmp -s - $@ || printf '%s\n' '$(NEXTBOX_FLAGS)' > $@
$(GEN)/sloop_launch.h: $(NEXTDIR)/nextbox.canned
	@mkdir -p $(@D)
	@{ echo '/* Generated by firmware/sloop/next/app.mk: LAUNCH_DEVFILE (launch.h), not defined when off */'; \
	  $(if $(LAUNCH_DEVFILE),echo '#define LAUNCH_DEVFILE "$(LAUNCH_DEVFILE)"';) true; } > $@
$(GEN)/sloop_canned.h: $(SLOOP_MOD)/tools/gen_canned.py $(NEXTDIR)/nextbox.canned
	@mkdir -p $(@D)
	python3 $(SLOOP_MOD)/tools/gen_canned.py $@ --screens $(CANNED)

# tests/: the portable C (model.c, keys.c, lmap.c, dials.c, names.c, shared.c, screens.c, screentab.c, tracks.c, rec.c,
# cards.c, notes.c, drums.c, erase.c, savel.c, song.c, open.c, saveas.c, lpunch.c, lroll.c, lkey.c, lmix.c, keybed.c,
# mouse.c, vals.c, applink.c, hold.c, files.c, fname.h, pages.c, home.c, theme.h, tiletext.h) and what the app draws,
# through the host screen (tests/scr_host.c), built with the host cc: a table (nb_host_tests, platform/mk/defs.mk),
# its sources relative to SN as the app's lists, in the run order. screen_bank and shared_map do nothing there. The
# layers: lpunch.c (and lmix.c with it: the helpers of the layers) with savel.c and song.c, the tile helpers of the
# bank; lroll.c and lkey.c with keybed.c (the keys as tiles). pages.c and home.c with pg_fetch (applink.c) on the host
# second bulk page (tests/scr_host.c host_bulk1); test_fm1_pages (tests/test_pages.c: the platform has a test_pages of
# its own) with bk_copy and its test hook (BK_TEST: a copy the Pi tears); home.c with keys.c for its key mode
# (HOME_KL). theme.h (COLOR): the styles and the greys of the art each theme loads (scr_host.c host_art). launch.c
# (bank 35), lscreen.c and lpic.c (bank 36) and lfiles.c (bank 25) with a double of the nbboot.c and nbfiles.c APIs in
# the test (both have their own tests in platform/next/tests); MB is the host page host_mb, and LPIC_PICTURE puts the
# picture in (the test fills host_pic). files.c, open.c and saveas.c (with open.c: the names underneath, its leave)
# on the fake card (tests/esx_fake.c); files.c with the real CRC-32, the file area and the command ring doubles in the
# test. test_raster (in the tools of the screenshots, SN_SHOTS: T_MAIN_raster) turns the host screen
# into pixels, with the art tiles of scr.c itself (tests/scr_host.c includes them); test_shots (T_MAIN_shots) runs the
# list of the screenshots and the TRACKS shot through shot_draw (SN_SHOT_SRC, below), with the core of shot_core.
SN_SCR  := names.c,shared.c,tests/scr_host.c
SN_SHOTS := ../tools/shots
SN_SONG := savel.c,song.c,vals.c,$(SN_SCR)
SN_BULK := names.c,shared.c,applink.c,hold.c,tests/scr_host.c,$(PNC)/bulk.c
SN_LINK := applink.c,hold.c,shared.c,tests/scr_host.c,$(PNC)/bulk.c
SN_ALL  := screentab.c screens.c tracks.c rec.c cards.c steps.c notes.c drums.c erase.c savel.c song.c open.c saveas.c \
  lpunch.c lroll.c lkey.c lmix.c keybed.c pages.c home.c vals.c names.c shared.c applink.c hold.c tests/scr_host.c \
  $(PNC)/bulk.c tests/esx_fake.c
# The screenshots (module.mk): shot_draw, the app's frame of main.c with every screen, the keys, the state read, the
# launch and the raster, as test_shots links it (T_MAIN_shots, its flags in module.mk) and the tool shot_draw.
SN_SHOT_SRC := $(SN_SHOTS)/shot_draw.c $(SN_SHOTS)/raster.c $(SN_ALL) keys.c lmap.c dials.c model.c launch.c \
  lscreen.c lpic.c lfiles.c $(PNC)/stread.c
SN_TESTS := model:model.c scr:tests/scr_host.c raster:$(SN_SHOTS)/raster.c,tests/scr_host.c keys:keys.c,lmap.c \
  dials:dials.c tracks:tracks.c,cards.c,names.c,shared.c,screens.c,tests/scr_host.c \
  cards:cards.c,$(SN_SCR) mouse:mouse.c \
  applink:$(SN_LINK) vals:vals.c hold:$(SN_LINK) rec:rec.c,tracks.c,vals.c,$(SN_SCR) steps:steps.c,vals.c,$(SN_BULK) \
  notes:notes.c,vals.c,$(SN_SCR) drums:drums.c,vals.c,$(SN_BULK) erase:erase.c,vals.c,$(SN_SCR) \
  screens:$(subst $(nb_space),$(nb_comma),$(strip $(SN_ALL))) savel:$(SN_SONG) song:$(SN_SONG) fname \
  files:files.c,tests/esx_fake.c,$(PPROTO)/crc32.c open:open.c,$(SN_SCR),tests/esx_fake.c \
  saveas:saveas.c,open.c,$(SN_SCR),tests/esx_fake.c lpunch:lpunch.c,$(SN_SONG) lmix:lmix.c,lpunch.c,$(SN_SONG) \
  lroll:lroll.c,keybed.c,lpunch.c,$(SN_SONG) lkey:lkey.c,keybed.c,lpunch.c,$(SN_SONG) fm1_pages:pages.c,$(SN_BULK) \
  theme:tests/scr_host.c home:home.c,keys.c,shared.c,applink.c,hold.c,tests/scr_host.c,$(PNC)/bulk.c \
  launch:launch.c,lscreen.c,lpic.c,lfiles.c,tests/scr_host.c lpic:lpic.c,tests/scr_host.c \
  shots:$(subst $(nb_space),$(nb_comma),$(strip $(SN_SHOT_SRC)))
SN_TESTS_DIR := $(SN)
# keys.c and dials.c include kbd.h and the generated headers; kbd.h names a z88dk calling convention.
SN_HOSTCC    := $(NB_HOSTCC) -O2 $(NB_WARN) -I$(NB_PLATFORM)/pi/tests -I$(SN)/tests
SN_TESTS_CC  := $(SN_HOSTCC) -I$(NB_PLATFORM)/next/common -I$(GEN) -D__z88dk_fastcall=
SN_TESTS_DEP := $(wildcard $(addsuffix /*.[ch],$(SN) $(SN)/tests $(SLOOP_MOD)/proto $(NB_PLATFORM)/next/common \
  $(NB_PLATFORM)/proto $(NB_PLATFORM)/pi/tests $(SLOOP_MOD)/tools/shots)) $(GEN)/sloop_font8.h $(GEN)/nextbox_logo.h \
  $(NB_RELEASE_H) $(GEN)/sloop_ids.h $(GEN)/sloop_bank.h $(GEN)/nextbox_pic.h
T_CC_model         := $(SN_HOSTCC)
T_CC_scr           := $(SN_HOSTCC) -I$(GEN)
T_CC_fname         := $(SN_HOSTCC)
T_FLAGS_applink    := -DBK_TEST
T_FLAGS_files      := -I$(NB_PLATFORM)/proto
T_SRC_fm1_pages    := pages
T_FLAGS_fm1_pages  := -DBK_TEST
T_FLAGS_launch     := -DMB=host_mb -DLPIC_PICTURE
T_FLAGS_lpic       := -DLPIC_PICTURE
T_MAIN_raster      := $(SN_SHOTS)/test_raster.c
T_MAIN_shots       := $(SN_SHOTS)/test_shots.c
$(call nb_host_tests,SN_TESTS)

.PHONY: fm1-next-test
fm1-next-test: $(SN_TESTS_BINS)
	@for t in $(notdir $(SN_TESTS_BINS)); do echo $(HOSTDIR)/$$t; $(HOSTDIR)/$$t || exit 1; done
