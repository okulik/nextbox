# SPDX-License-Identifier: GPL-3.0-only
# The SLOOP Next app, nextbox (main.c), registered with the platform's Next build (platform/mk/next.mk: NB_NEXT_APPS,
# z88dk in Docker), and the host tests of its portable C (fm1-next-test). Included by module.mk. Output goes to
# $(NEXTDIR) like the platform apps, the host tests to $(HOSTDIR). The app's lists are relative to its dir, SN; so
# are the host tests' commands, which run there.
SN     := $(patsubst %/,%,$(dir $(lastword $(MAKEFILE_LIST))))
SN_UP  := $(subst $(nb_space),/,$(patsubst %,..,$(subst /, ,$(SN))))
PNC    := $(SN_UP)/$(NB_PLATFORM)/next/common
PPROTO := $(SN_UP)/$(NB_PLATFORM)/proto
PT     := $(SN_UP)/$(NB_PLATFORM)/pi/tests
ZGEN   := /src/$(patsubst $(NB_MOUNT)/%,%,$(GEN))
# $(call sn,<files>): the files, relative to SN, as make names them from the top dir (absolute ones as they are)
sn = $(foreach f,$(1),$(if $(filter /%,$(f)),$(f),$(SN)/$(f)))

# The mailbox in MMU slot 1, so all of bank 5 is the screen (docs/next-memory.md): every file that includes
# mailbox.h is built with it.
APP_FLAGS := -DMB_SLOT=1 -I$(PNC) -I$(ZGEN)
COMMON_SRC := $(PNC)/mailbox.c $(PNC)/pages.c $(PNC)/pages_next.c $(PNC)/cmdring.c $(PNC)/stread.c $(PNC)/evring.c \
  $(PNC)/kbd.asm
COMMON_DEP := $(PNC)/kbd.h $(PNC)/mailbox.h $(PNC)/pages.h $(PNC)/cmdring.h $(PNC)/stread.h $(PNC)/evring.h \
  $(PNC)/nextreg.h $(PPROTO)/nbnx.h

# -startup=31: no stdio (z88dk terminal output reads the ROM font, and the ROM is not in reach after mb_open).
# Banked (docs/next-memory.md): tracks.c and rec.c go to the screen bank 24 (with ring_at of tracks.c,
# tracks_ram.asm), cards.c to 25, steps.c and erase.c to 26 (with the variables of erase.c, erase_ram.asm), drums.c
# to 27 (with model.c and the state buffers, model_ram.asm, and lmap.c), notes.c to 29, savel.c, song.c and the four layers of plan
# 5a (lpunch.c, lroll.c, lkey.c, lmix.c, and keybed.c) to 30 (with the variables of savel.c and song.c, song_ram.asm), files.c to 31 (with its variables, files_ram.asm, and the platform farea.c, which it
# includes: only the file job uses it), open.c and saveas.c to 32 (with the variables of open.c, open_ram.asm), pages.c to
# 33 (with its image and variables, pages_ram.asm), home.c to 34 (HOME, ABOUT and the logo, with its image and variables,
# home_ram.asm); names.c, shared.c, applink.c and vals.c to the shared page (PAGE_56, bank 28),
# by the codeseg and constseg pragmas of each file. bulk.c (the platform bk_copy), hold.c and esx.asm (esx_call: files.c,
# open.c and saveas.c call it from two banks) stay resident. The IM2 table
# moves to 0x5800 in bank 5 (kbd.h KBD_IM2_I: the C flag and the assembler flag both, or kbd.asm keeps 0xFE00),
# since slot 7 is now the screen window. mapcheck.py checks the budget after the link (resident under 0xBF00, each
# bank 16 KB but banks 31 and 32 8 KB, bank 33 up to its buffers at 0xF500 in its second page, 13,568 bytes, and bank
# 34 up to its buffers at 0xFC00, 15,360 bytes: pg_fetch maps the second bulk page into slot 6; the shared page code
# under 0x1000) and fails the build past it. The logo of ABOUT is $(GEN)/nextbox_logo.h (tools/gen_logo.py, from
# docs/logo/nextbox-96x48.txt: module.mk).
# PAGES_CANNED=1 builds the dev hook of plan 5b task 4 (owner checkpoint O1): pages.c draws canned page images
# ($(GEN)/sloop_canned.h, tools/gen_canned.py: ENV + LFO, FX, EDIT ANALOG and GLO of the mockups) in place of
# the Pi's, on the row of TRACKS (screentab.c), so the app starts on them; SPACE shows the next. A change of the flag
# builds the app again (nextbox.canned holds the value it was built with): `make run-next APP=nextbox
# PAGES_CANNED=1` to run it, a plain `make nextbox` to go back. CANNED=FX,ENVLFO,EDIT,GLO puts another first (the
# screens and their order, gen_canned.py --screens), to time each full draw on the KS3. That build never copies from
# the Pi.
# The launch of a release (launch.h, spec 7, plan 6 task 6): launch.c to bank 35, with the platform nbboot.c, uart.c,
# nbboot_next.c and proto/nbver.c, which it includes; lscreen.c (the texts and the install screen) to bank 36; both at
# most 8 KB (mapcheck); their state nbb and the launch block in bank 5 under the IM2 jump (launch.h). The version on
# ABOUT and the installed file come from $(GEN)/nb_release.h (platform/mk/release.mk). LAUNCH_DEVFILE=<path> (spec
# row 240, empty: off) builds the dev hook: a pushed app (no NEX handle) opens that file on the card and takes it as
# its own, so `make run-next APP=nextbox LAUNCH_DEVFILE=C:/DEV/nextbox.nex` runs an install, and
# LAUNCH_DEVFILE=C:/NEXTBOX/NEXTBOX.NEX a start. It joins the stamp of PAGES_CANNED (a change builds the app again)
# and reaches launch.c as $(GEN)/sloop_launch.h. A release is built with it empty (module.mk NB_RELEASE_MAKEFLAGS).
# Each object is built again when its source changes, or any header or .inc of the app, a generated header, the flags
# (nextbox.canned) or the image. The `#pragma output` lines of the app are in zpragma.inc, given to the link.
NB_NEXT_APPS    += nextbox
nextbox_DIR     := $(SN)
nextbox_SRC     := main.c model.c scr.c keys.c dials.c screens.c screentab.c names.c shared.c tracks.c tracks_ram.asm \
  rec.c steps.c cards.c notes.c drums.c erase.c erase_ram.asm model_ram.asm mouse.c applink.c hold.c vals.c savel.c \
  song.c song_ram.asm files.c files_ram.asm open.c open_ram.asm saveas.c lpunch.c lroll.c lkey.c lmix.c keybed.c \
  lmap.c pages.c pages_ram.asm home.c home_ram.asm launch.c lscreen.c $(PNC)/bulk.c $(PNC)/esx.asm $(COMMON_SRC)
nextbox_DEP     := model.h scr.h keys.h dials.h screens.h names.h shared.h tracks.h rec.h steps.h cards.h notes.h \
  drums.h erase.h mouse.h layout.h applink.h hold.h vals.h savel.h song.h files.h fname.h open.h saveas.h lpunch.h \
  lroll.h lkey.h lmix.h keybed.h pages.h home.h theme.h tiletext.h $(GEN)/nextbox_logo.h $(PNC)/bulk.h \
  $(PNC)/esx.h $(PNC)/farea.c $(PNC)/farea.h $(PPROTO)/crc32.h \
  ../proto/sloop_cmd.h ../proto/sloop_state.h ../proto/sloop_pattern.h ../proto/sloop_page.h $(GEN)/sloop_bank.h \
  $(GEN)/sloop_ids.h $(GEN)/sloop_font8.h $(NEXTDIR)/nextbox.canned \
  launch.h $(NB_RELEASE_H) $(GEN)/sloop_launch.h $(PNC)/nbboot.c $(PNC)/nbboot.h $(PNC)/nbboot_next.c \
  $(PNC)/uart.c $(PNC)/uart.h $(PPROTO)/nbver.c $(PPROTO)/nbver.h $(PPROTO)/nbpl.h $(COMMON_DEP)
nextbox_PRAGMA  := zpragma.inc
nextbox_STARTUP := 31
nextbox_FLAGS   := $(APP_FLAGS) -DKBD_IM2_I=0x58 -Ca-DKBD_IM2_I=0x58
nextbox_LINK    := $(SLOOP_MOD)/tools/mapcheck.py
nextbox_CHECK   := python3 $(SLOOP_MOD)/tools/mapcheck.py $(NEXTDIR)/nextbox.map
PAGES_CANNED ?= 0
CANNED ?= ENVLFO,FX,EDIT,GLO
LAUNCH_DEVFILE ?=
ifneq ($(findstring ",$(LAUNCH_DEVFILE))$(findstring \,$(LAUNCH_DEVFILE)),)
$(error LAUNCH_DEVFILE=$(LAUNCH_DEVFILE): a path on the card, with no quote or backslash)
endif
ifeq ($(PAGES_CANNED),1)
nextbox_FLAGS += -DPAGES_CANNED
nextbox_DEP += $(GEN)/sloop_canned.h
endif
# A change of the flags removes the objects, the NEX and the headers of the flags when the makefile is read, before
# make looks at a time: make 3.81 compares whole seconds, so a stamp written in the second of the last build would
# not be newer than its objects (`make release` right after a dev build). Only for a run that builds the app
# (the goal nextbox, or run-next APP=nextbox), and never under make -n.
NEXTBOX_FLAGS := $(strip $(PAGES_CANNED) $(CANNED) $(LAUNCH_DEVFILE))
ifeq ($(NB_DRYRUN)$(firstword $(filter nextbox,$(MAKECMDGOALS) $(if $(filter run-next,$(MAKECMDGOALS)),$(APP)))),nextbox)
ifneq ($(NEXTBOX_FLAGS),$(shell cat $(NEXTDIR)/nextbox.canned 2>/dev/null))
$(shell rm -f $(NEXTDIR)/nextbox.obj/*.o $(NEXTDIR)/nextbox.nex $(GEN)/sloop_launch.h $(GEN)/sloop_canned.h; \
  mkdir -p $(NEXTDIR); echo $(NEXTBOX_FLAGS) > $(NEXTDIR)/nextbox.canned)
endif
endif
$(NEXTDIR)/nextbox.canned: FORCE
	@mkdir -p $(@D)
	@echo $(PAGES_CANNED) $(CANNED) $(LAUNCH_DEVFILE) | cmp -s - $@ || \
	  echo $(PAGES_CANNED) $(CANNED) $(LAUNCH_DEVFILE) > $@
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
# through the host screen (tests/scr_host.c), built with the host cc. screen_bank and shared_map do nothing there.
SN_CC     = cd $(SN) && $(NB_HOSTCC) -O2 $(NB_WARN) -I$(PT) -Itests
SN_TESTS := test_model test_scr test_keys test_dials test_tracks test_cards test_mouse test_applink test_vals \
  test_hold test_rec test_steps test_notes test_drums test_erase test_screens test_savel test_song test_fname \
  test_files test_open test_saveas test_lpunch test_lmix test_lroll test_lkey test_fm1_pages test_theme test_home \
  test_launch
# keys.c and dials.c include kbd.h and the generated headers; kbd.h names a z88dk calling convention.
SN_CC_APP = $(SN_CC) -I$(PNC) -I$(GEN) -D__z88dk_fastcall=
# The generated headers the tests include (tests/*.c, and the app sources they build), made before any of them.
$(addprefix $(HOSTDIR)/,$(SN_TESTS)): | $(GEN)/sloop_font8.h $(GEN)/nextbox_logo.h $(NB_RELEASE_H) $(GEN)/sloop_ids.h \
  $(GEN)/sloop_bank.h
HOSTCC_APP := $(SN_CC) -I$(PNC) -I$(GEN) -D__z88dk_fastcall=

$(HOSTDIR)/test_model: $(call sn,tests/test_model.c model.c model.h ../proto/sloop_state.h ../proto/sloop_cmd.h $(PT)/t.h)
	@mkdir -p $(@D)
	$(SN_CC) -o $@ tests/test_model.c model.c

$(HOSTDIR)/test_scr: $(call sn,tests/test_scr.c tests/scr_host.c tests/scr_host.h scr.h $(GEN)/sloop_font8.h $(PT)/t.h)
	@mkdir -p $(@D)
	$(SN_CC) -I$(GEN) -o $@ tests/test_scr.c tests/scr_host.c

$(HOSTDIR)/test_keys: $(call sn,tests/test_keys.c keys.c keys.h lmap.c cards.h model.h $(PNC)/kbd.h $(PNC)/evring.h \
  $(PPROTO)/nbnx.h ../proto/sloop_cmd.h ../proto/sloop_state.h $(GEN)/sloop_ids.h $(PT)/t.h)
	@mkdir -p $(@D)
	$(SN_CC_APP) -o $@ tests/test_keys.c keys.c lmap.c

$(HOSTDIR)/test_dials: $(call sn,tests/test_dials.c dials.c dials.h ../proto/sloop_cmd.h $(GEN)/sloop_ids.h $(PT)/t.h)
	@mkdir -p $(@D)
	$(SN_CC_APP) -o $@ tests/test_dials.c dials.c

# Before the first rule that names it: a prerequisite list expands when its rule is read (final review)
LINK_DEP := applink.c applink.h hold.c hold.h shared.c shared.h scr.h tests/scr_host.c tests/scr_host.h \
  $(PNC)/bulk.c $(PNC)/bulk.h $(PPROTO)/nbnx.h ../proto/sloop_cmd.h ../proto/sloop_pattern.h $(GEN)/sloop_font8.h \
  $(PT)/t.h
SCREEN_DEP := tracks.c tracks.h names.c names.h shared.c shared.h layout.h model.h dials.h scr.h tests/scr_host.c \
  tests/scr_host.h screens.h applink.h hold.h vals.h keys.h \
  $(GEN)/sloop_font8.h \
  ../proto/sloop_state.h ../proto/sloop_cmd.h $(GEN)/sloop_bank.h $(GEN)/sloop_ids.h $(PT)/t.h
$(HOSTDIR)/test_tracks: $(call sn,tests/test_tracks.c cards.c cards.h keys.h theme.h screens.c screens.h $(PNC)/kbd.h $(SCREEN_DEP))
	@mkdir -p $(@D)
	$(SN_CC_APP) -o $@ tests/test_tracks.c tracks.c cards.c names.c shared.c screens.c tests/scr_host.c

$(HOSTDIR)/test_cards: $(call sn,tests/test_cards.c cards.c cards.h keys.h theme.h $(PNC)/kbd.h $(SCREEN_DEP))
	@mkdir -p $(@D)
	$(SN_CC_APP) -o $@ tests/test_cards.c cards.c names.c shared.c tests/scr_host.c

$(HOSTDIR)/test_rec: $(call sn,tests/test_rec.c rec.c rec.h vals.c vals.h cards.h keys.h $(PNC)/kbd.h $(SCREEN_DEP))
	@mkdir -p $(@D)
	$(SN_CC_APP) -o $@ tests/test_rec.c rec.c tracks.c vals.c names.c shared.c tests/scr_host.c

$(HOSTDIR)/test_steps: $(call sn,tests/test_steps.c steps.c steps.h vals.c vals.h cards.h keys.h $(PNC)/kbd.h $(SCREEN_DEP) $(LINK_DEP))
	@mkdir -p $(@D)
	$(SN_CC_APP) -o $@ tests/test_steps.c steps.c vals.c names.c shared.c applink.c hold.c tests/scr_host.c \
	  $(PNC)/bulk.c

$(HOSTDIR)/test_notes: $(call sn,tests/test_notes.c notes.c notes.h cards.h vals.c vals.h keys.h $(PNC)/kbd.h \
  ../proto/sloop_pattern.h $(SCREEN_DEP))
	@mkdir -p $(@D)
	$(SN_CC_APP) -o $@ tests/test_notes.c notes.c vals.c names.c shared.c tests/scr_host.c

$(HOSTDIR)/test_drums: $(call sn,tests/test_drums.c drums.c drums.h cards.h vals.c vals.h keys.h $(PNC)/kbd.h \
  ../proto/sloop_pattern.h $(SCREEN_DEP) $(LINK_DEP))
	@mkdir -p $(@D)
	$(SN_CC_APP) -o $@ tests/test_drums.c drums.c vals.c names.c shared.c applink.c hold.c tests/scr_host.c \
	  $(PNC)/bulk.c

$(HOSTDIR)/test_erase: $(call sn,tests/test_erase.c erase.c erase.h steps.h cards.h vals.c vals.h keys.h $(PNC)/kbd.h \
  ../proto/sloop_pattern.h $(SCREEN_DEP))
	@mkdir -p $(@D)
	$(SN_CC_APP) -o $@ tests/test_erase.c erase.c vals.c names.c shared.c tests/scr_host.c

$(HOSTDIR)/test_savel: $(call sn,tests/test_savel.c savel.c savel.h song.c song.h files.h cards.h vals.c vals.h keys.h $(PNC)/kbd.h \
  $(SCREEN_DEP))
	@mkdir -p $(@D)
	$(SN_CC_APP) -o $@ tests/test_savel.c savel.c song.c vals.c names.c shared.c tests/scr_host.c

$(HOSTDIR)/test_song: $(call sn,tests/test_song.c savel.c savel.h song.c song.h files.h cards.h vals.c vals.h keys.h $(PNC)/kbd.h \
  $(SCREEN_DEP))
	@mkdir -p $(@D)
	$(SN_CC_APP) -o $@ tests/test_song.c savel.c song.c vals.c names.c shared.c tests/scr_host.c

# lpunch.c (and lmix.c with it: the helpers of the layers) with savel.c and song.c, the tile helpers of the bank
$(HOSTDIR)/test_lpunch: $(call sn,tests/test_lpunch.c lpunch.c lpunch.h savel.c savel.h song.c song.h steps.h files.h cards.h \
  vals.c vals.h keys.h $(PNC)/kbd.h $(SCREEN_DEP))
	@mkdir -p $(@D)
	$(SN_CC_APP) -o $@ tests/test_lpunch.c lpunch.c savel.c song.c vals.c names.c shared.c tests/scr_host.c

$(HOSTDIR)/test_lmix: $(call sn,tests/test_lmix.c lmix.c lmix.h lpunch.c lpunch.h savel.c savel.h song.c song.h steps.h files.h \
  cards.h vals.c vals.h keys.h $(PNC)/kbd.h $(SCREEN_DEP))
	@mkdir -p $(@D)
	$(SN_CC_APP) -o $@ tests/test_lmix.c lmix.c lpunch.c savel.c song.c vals.c names.c shared.c tests/scr_host.c

# lroll.c and lkey.c with keybed.c (the keys as tiles) and lpunch.c (the helpers of the layers), savel.c and song.c
$(HOSTDIR)/test_lroll: $(call sn,tests/test_lroll.c lroll.c lroll.h keybed.c keybed.h lpunch.c lpunch.h savel.c savel.h song.c \
  song.h steps.h files.h cards.h vals.c vals.h keys.h $(PNC)/kbd.h ../proto/sloop_pattern.h $(SCREEN_DEP))
	@mkdir -p $(@D)
	$(SN_CC_APP) -o $@ tests/test_lroll.c lroll.c keybed.c lpunch.c savel.c song.c vals.c names.c shared.c \
	  tests/scr_host.c

$(HOSTDIR)/test_lkey: $(call sn,tests/test_lkey.c lkey.c lkey.h keybed.c keybed.h lpunch.c lpunch.h savel.c savel.h song.c song.h \
  steps.h files.h cards.h vals.c vals.h keys.h $(PNC)/kbd.h $(SCREEN_DEP))
	@mkdir -p $(@D)
	$(SN_CC_APP) -o $@ tests/test_lkey.c lkey.c keybed.c lpunch.c savel.c song.c vals.c names.c shared.c \
	  tests/scr_host.c

$(HOSTDIR)/test_screens: $(call sn,tests/test_screens.c screentab.c screens.c screens.h rec.c rec.h cards.c cards.h steps.c steps.h \
  notes.c notes.h drums.c drums.h erase.c erase.h savel.c savel.h song.c song.h open.c open.h saveas.c saveas.h \
  lpunch.c lpunch.h lroll.c lroll.h lkey.c lkey.h lmix.c lmix.h keybed.c keybed.h pages.c pages.h home.c home.h \
  theme.h tiletext.h mouse.h ../proto/sloop_page.h vals.c vals.h keys.h fname.h $(PNC)/kbd.h $(PNC)/esx.h \
  tests/esx_fake.c tests/esx_fake.h $(GEN)/nextbox_logo.h $(SCREEN_DEP) $(LINK_DEP))
	@mkdir -p $(@D)
	$(SN_CC_APP) -o $@ tests/test_screens.c screentab.c screens.c tracks.c rec.c cards.c steps.c notes.c drums.c \
	  erase.c savel.c song.c open.c saveas.c lpunch.c lroll.c lkey.c lmix.c keybed.c pages.c home.c vals.c names.c \
	  shared.c applink.c hold.c tests/scr_host.c $(PNC)/bulk.c tests/esx_fake.c

# pages.c with pg_fetch (applink.c) on the host second bulk page (tests/scr_host.c host_bulk1), bk_copy with its
# test hook (BK_TEST: a copy the Pi tears). test_fm1_pages: the platform has a test_pages of its own in $(HOSTDIR).
$(HOSTDIR)/test_fm1_pages: $(call sn,tests/test_pages.c pages.c pages.h theme.h tiletext.h cards.h keys.h mouse.h $(PNC)/kbd.h \
  ../proto/sloop_page.h $(SCREEN_DEP) $(LINK_DEP))
	@mkdir -p $(@D)
	$(SN_CC_APP) -DBK_TEST -o $@ tests/test_pages.c pages.c names.c shared.c applink.c hold.c tests/scr_host.c \
	  $(PNC)/bulk.c

# theme.h (COLOR) on the host screen: the styles and the greys of the art each theme loads (scr_host.c host_art)
$(HOSTDIR)/test_theme: $(call sn,tests/test_theme.c theme.h cards.h scr.h tests/scr_host.c tests/scr_host.h $(GEN)/sloop_font8.h \
  $(PT)/t.h)
	@mkdir -p $(@D)
	$(SN_CC_APP) -o $@ tests/test_theme.c tests/scr_host.c

# home.c with pg_fetch (applink.c) on the host second bulk page, keys.c for its key mode (HOME_KL), the logo of
# $(GEN)/nextbox_logo.h
$(HOSTDIR)/test_home: $(call sn,tests/test_home.c home.c home.h theme.h tiletext.h keys.c keys.h cards.h layout.h $(PNC)/kbd.h \
  ../proto/sloop_page.h $(GEN)/nextbox_logo.h $(GEN)/nb_release.h $(SCREEN_DEP) $(LINK_DEP))
	@mkdir -p $(@D)
	$(SN_CC_APP) -o $@ tests/test_home.c home.c keys.c shared.c applink.c hold.c tests/scr_host.c $(PNC)/bulk.c

# launch.c (bank 35) and lscreen.c (bank 36) on the host screen, with a double of the nbboot.c API in the test (nbboot.c
# has its own test in platform/next/tests); MB is the host page host_mb
LAUNCH_DEP := launch.c launch.h lscreen.c keys.h applink.h hold.h scr.h tests/scr_host.c tests/scr_host.h \
  $(PNC)/nbboot.h $(PNC)/uart.h $(PNC)/esx.h $(PNC)/kbd.h $(PNC)/mailbox.h $(PNC)/pages.h $(PPROTO)/nbpl.h \
  $(PPROTO)/nbver.h $(PPROTO)/nbnx.h $(GEN)/nb_release.h $(GEN)/nextbox_logo.h $(GEN)/sloop_font8.h $(PT)/t.h
$(HOSTDIR)/test_launch: $(call sn,tests/test_launch.c $(LAUNCH_DEP))
	@mkdir -p $(@D)
	$(SN_CC_APP) -DMB=host_mb -o $@ tests/test_launch.c launch.c lscreen.c tests/scr_host.c

$(HOSTDIR)/test_mouse: $(call sn,tests/test_mouse.c mouse.c mouse.h layout.h cards.h keys.h model.h $(PNC)/kbd.h ../proto/sloop_state.h $(PT)/t.h)
	@mkdir -p $(@D)
	$(SN_CC_APP) -o $@ tests/test_mouse.c mouse.c

$(HOSTDIR)/test_applink: $(call sn,tests/test_applink.c $(LINK_DEP))
	@mkdir -p $(@D)
	$(SN_CC_APP) -DBK_TEST -o $@ tests/test_applink.c applink.c hold.c shared.c tests/scr_host.c $(PNC)/bulk.c

$(HOSTDIR)/test_hold: $(call sn,tests/test_hold.c $(LINK_DEP))
	@mkdir -p $(@D)
	$(SN_CC_APP) -o $@ tests/test_hold.c applink.c hold.c shared.c tests/scr_host.c $(PNC)/bulk.c

$(HOSTDIR)/test_fname: $(call sn,tests/test_fname.c fname.h $(PT)/t.h)
	@mkdir -p $(@D)
	$(SN_CC) -o $@ tests/test_fname.c

# files.c on the fake card (tests/esx_fake.c), with the real CRC-32; the file area and the command ring are doubles
# in the test
FILES_DEP := files.c files.h fname.h open.h model.h applink.h hold.h keys.h cards.h screens.h tests/esx_fake.c \
  tests/esx_fake.h $(PNC)/esx.h $(PNC)/farea.h $(PNC)/cmdring.h $(PNC)/kbd.h $(PPROTO)/crc32.c $(PPROTO)/crc32.h \
  $(PPROTO)/nbnx.h ../proto/sloop_cmd.h ../proto/sloop_state.h $(GEN)/sloop_ids.h $(PT)/t.h
$(HOSTDIR)/test_files: $(call sn,tests/test_files.c $(FILES_DEP))
	@mkdir -p $(@D)
	$(SN_CC_APP) -I$(PPROTO) -o $@ tests/test_files.c files.c tests/esx_fake.c $(PPROTO)/crc32.c

# open.c on the fake card (tests/esx_fake.c), through the host screen
$(HOSTDIR)/test_open: $(call sn,tests/test_open.c open.c open.h fname.h files.h cards.h keys.h layout.h screens.h tests/esx_fake.c \
  tests/esx_fake.h $(PNC)/esx.h $(PNC)/kbd.h $(SCREEN_DEP))
	@mkdir -p $(@D)
	$(SN_CC_APP) -o $@ tests/test_open.c open.c names.c shared.c tests/scr_host.c tests/esx_fake.c

# saveas.c with open.c (the names underneath, its leave) on the fake card, through the host screen
$(HOSTDIR)/test_saveas: $(call sn,tests/test_saveas.c saveas.c saveas.h open.c open.h fname.h files.h cards.h keys.h layout.h \
  screens.h tests/esx_fake.c tests/esx_fake.h $(PNC)/esx.h $(PNC)/kbd.h $(SCREEN_DEP))
	@mkdir -p $(@D)
	$(SN_CC_APP) -o $@ tests/test_saveas.c saveas.c open.c names.c shared.c tests/scr_host.c tests/esx_fake.c

$(HOSTDIR)/test_vals: $(call sn,tests/test_vals.c vals.c vals.h ../proto/sloop_cmd.h $(GEN)/sloop_ids.h $(PT)/t.h)
	@mkdir -p $(@D)
	$(SN_CC_APP) -o $@ tests/test_vals.c vals.c

.PHONY: fm1-next-test
fm1-next-test: $(addprefix $(HOSTDIR)/,$(SN_TESTS))
	@for t in $(SN_TESTS); do echo $(HOSTDIR)/$$t; $(HOSTDIR)/$$t || exit 1; done
