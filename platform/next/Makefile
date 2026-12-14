# SPDX-License-Identifier: MIT
# The platform's Next apps (z88dk in Docker, see platform/mk/next.mk) and the host test of their portable C.
# Run by the root Makefile and platform/Makefile, which pass BUILD and NB_MOUNT; standalone, output goes to
# platform/build/next.
BUILD    ?= $(abspath ../build)
NB_MOUNT ?= $(abspath ..)
include ../mk/next.mk
COMMON := common/nextreg.h common/frame.h Z88DK_IMAGE

APPS := hello nbdev bank5test uartprobe mbtest spike kbdtest filespike filespike-rom0 filespike-sysvars nbspike
# One app at a time: each zcc call writes the .lis files of common/ next to them and moves them to $(OUT).
.NOTPARALLEL:
.PHONY: all test $(APPS) clean
all: $(APPS)
hello: $(OUT)/hello.nex
nbdev: $(OUT)/nbdev.nex
bank5test: $(OUT)/bank5test.nex
uartprobe: $(OUT)/uartprobe.nex
mbtest: $(OUT)/mbtest.nex
spike: $(OUT)/spike.nex
kbdtest: $(OUT)/kbdtest.nex
filespike: $(OUT)/filespike.nex
filespike-rom0: $(OUT)/filespike-rom0.nex
filespike-sysvars: $(OUT)/filespike-sysvars.nex
nbspike: $(OUT)/nbspike.nex

$(OUT)/hello.nex: hello/hello.c $(COMMON)
	$(call build,hello/hello.c,hello)

# The resident dev launcher (task 8): see launcher/nbdev.c and tools/nxdev/push.py.
$(OUT)/nbdev.nex: launcher/nbdev.c common/pages.c common/pages.h $(COMMON)
	$(call build,launcher/nbdev.c common/pages.c,nbdev)

# Hardware check that nxdev push puts bank 5 into the ULA BRAM (task 8: banks 5 and 7 live in BRAM).
$(OUT)/bank5test.nex: bank5test/bank5test.c bank5test/screen.asm $(COMMON)
	$(call build,bank5test/bank5test.c bank5test/screen.asm,bank5test,31)

# UART launch spike (task 10): types a command on the Pi's serial console. See docs/spikes/uart-launch.md.
$(OUT)/uartprobe.nex: uartprobe/uartprobe.c $(COMMON)
	$(call build,uartprobe/uartprobe.c,uartprobe)

# nextboxd attach/detach check (task 12): a fixed-page NBNX mailbox with a moving heartbeat, no events.
$(OUT)/mbtest.nex: mbtest/mbtest.c ../proto/nbnx.h $(COMMON)
	$(call build,mbtest/mbtest.c,mbtest)

# Spikes 1c/1d (task 13): NextZXOS mailbox, 1 kHz keyboard scan on CTC 0, event ring.
SPIKE_SRC := spike/spike.c common/mailbox.c common/pages.c common/pages_next.c common/cmdring.c common/stread.c common/evring.c common/kbd.asm \
  common/farea.c ../proto/crc32.c
$(OUT)/spike.nex: $(SPIKE_SRC) common/farea.h ../proto/crc32.h common/kbd.h common/mailbox.h common/pages.h common/cmdring.h common/stread.h common/evring.h ../proto/nbnx.h $(COMMON)
	$(call build,$(SPIKE_SRC),spike)
	@mv -f common/*.lis ../proto/*.lis $(OUT)/ 2>/dev/null || true

# The keyboard library under test (Plan 2 task 6): synthetic rows through kbd_decode, result for tools/kbdcheck.py.
KBDTEST_SRC := kbdtest/kbdtest.c common/mailbox.c common/pages.c common/pages_next.c common/cmdring.c common/stread.c common/evring.c common/kbd.asm
$(OUT)/kbdtest.nex: $(KBDTEST_SRC) common/kbd.h common/mailbox.h common/pages.h common/cmdring.h common/stread.h common/evring.h ../proto/nbnx.h $(COMMON)
	$(call build,$(KBDTEST_SRC),kbdtest)
	@mv -f common/*.lis $(OUT)/ 2>/dev/null || true

# The esxDOS file spike (Plan 4 task 1): file calls through common/esx.asm from an app with the memory map of the
# tilemap apps (the mailbox in slot 1, the IM2 table at 0x5800, the tilemap in bank 5); result for tools/filecheck.py.
# Every file that includes mailbox.h or kbd.h is built with the same flags (both IM2 flags: see kbd.h).
FILESPIKE_SRC := filespike/filespike.c common/esx.asm common/mailbox.c common/pages.c common/pages_next.c \
  common/cmdring.c common/stread.c common/evring.c common/kbd.asm
FILESPIKE_FLAGS := -DMB_SLOT=1 -DKBD_IM2_I=0x58 -Ca-DKBD_IM2_I=0x58
FILESPIKE_DEP := $(FILESPIKE_SRC) common/esx.h common/kbd.h common/mailbox.h common/pages.h common/cmdring.h \
  common/stread.h common/evring.h ../proto/nbnx.h $(COMMON)
$(OUT)/filespike.nex: $(FILESPIKE_DEP)
	$(call build,$(FILESPIKE_SRC) $(FILESPIKE_FLAGS),filespike,31)
	@mv -f common/*.lis $(OUT)/ 2>/dev/null || true

# Its test builds, each a .nex of its own (make run-next APP=filespike-rom0 ...):
#   filespike-rom0     ROM 0 selected before the calls: they work only if esx_call selects ROM 3 itself;
#   filespike-sysvars  0x5B00-0x5CFF (the NextZXOS stubs and system variables) filled with a pattern before the
#                      calls, checked and filled again after each one, and the free stack below the app painted.
$(OUT)/filespike-rom0.nex: $(FILESPIKE_DEP)
	$(call build,$(FILESPIKE_SRC) $(FILESPIKE_FLAGS) -DFS_ROM0,filespike-rom0,31)
	@mv -f common/*.lis $(OUT)/ 2>/dev/null || true

$(OUT)/filespike-sysvars.nex: $(FILESPIKE_DEP)
	$(call build,$(FILESPIKE_SRC) $(FILESPIKE_FLAGS) -DFS_SYSVARS,filespike-sysvars,31)
	@mv -f common/*.lis $(OUT)/ 2>/dev/null || true

# The packaging spike (plan 6 task 1, docs/spikes/packaging.md): started from the Browser, not pushed. The z88dk
# terminal (startup 1, printf); nb_bank30 in nbspike.c puts a constant in BANK_30, so the NEX has bank 30 too.
# tools/spikes/nbspike_pack.py makes nbspike-sd.nex from it, the file that goes on the card.
NBSPIKE_SRC := nbspike/nbspike.c common/esx.asm common/pages.c
$(OUT)/nbspike.nex: $(NBSPIKE_SRC) common/esx.h common/pages.h ../proto/nbnx.h $(COMMON)
	$(call build,$(NBSPIKE_SRC),nbspike,1)
	@mv -f common/*.lis $(OUT)/ 2>/dev/null || true

# next/tests: the Next app's portable C (evring.c, cmdring.c, stread.c), built with the host cc.
$(BUILD)/host/test_evring: tests/test_evring.c common/evring.c common/evring.h ../proto/nbnx.h ../pi/tests/t.h
	@mkdir -p $(@D)
	cc -O2 -Wall -Wextra -Werror -o $@ tests/test_evring.c

$(BUILD)/host/test_cmdring: tests/test_cmdring.c common/cmdring.c common/cmdring.h ../proto/nbnx.h ../pi/tests/t.h
	@mkdir -p $(@D)
	cc -O2 -Wall -Wextra -Werror -o $@ tests/test_cmdring.c

$(BUILD)/host/test_stread: tests/test_stread.c common/stread.c common/stread.h ../proto/nbnx.h ../pi/tests/t.h
	@mkdir -p $(@D)
	cc -O2 -Wall -Wextra -Werror -o $@ tests/test_stread.c

$(BUILD)/host/test_pages: tests/test_pages.c common/pages.c common/pages.h ../pi/tests/t.h
	@mkdir -p $(@D)
	cc -O2 -Wall -Wextra -Werror -o $@ tests/test_pages.c

$(BUILD)/host/test_bulk: tests/test_bulk.c common/bulk.c common/bulk.h ../proto/nbnx.h ../pi/tests/t.h
	@mkdir -p $(@D)
	cc -O2 -Wall -Wextra -Werror -o $@ tests/test_bulk.c

$(BUILD)/host/test_crc32: tests/test_crc32.c ../proto/crc32.c ../proto/crc32.h ../pi/tests/t.h
	@mkdir -p $(@D)
	cc -O2 -Wall -Wextra -Werror -o $@ tests/test_crc32.c

# The version order (proto/nbver.c) on the table tools/nxdev/tests/test_nbpack.py reads too.
$(BUILD)/host/test_nbver: tests/test_nbver.c ../proto/nbver.c ../proto/nbver.h ../proto/nbver_cases.txt ../pi/tests/t.h
	@mkdir -p $(@D)
	cc -O2 -Wall -Wextra -Werror -DNBVER_CASES='"$(abspath ../proto/nbver_cases.txt)"' -o $@ tests/test_nbver.c

# The Pi console reader and the launch of a release (uart.c, nbboot.c) through fakes of the console, the Pi loader
# and the card.
$(BUILD)/host/test_uart: tests/test_uart.c common/uart.c common/uart.h ../pi/tests/t.h
	@mkdir -p $(@D)
	cc -O2 -Wall -Wextra -Werror -o $@ tests/test_uart.c

NBBOOT_DEP := common/nbboot.c common/nbboot.h common/uart.c common/uart.h common/esx.h common/mailbox.h \
  ../proto/nbpl.h ../proto/nbver.c ../proto/nbver.h ../proto/crc32.c ../proto/crc32.h ../pi/tests/t.h
$(BUILD)/host/test_nbboot: tests/test_nbboot.c $(NBBOOT_DEP)
	@mkdir -p $(@D)
	cc -O2 -Wall -Wextra -Werror -o $@ tests/test_nbboot.c

$(BUILD)/host/test_farea: tests/test_farea.c common/farea.c common/farea.h ../proto/nbnx.h ../pi/tests/t.h
	@mkdir -p $(@D)
	cc -O2 -Wall -Wextra -Werror -o $@ tests/test_farea.c

test: $(BUILD)/host/test_uart $(BUILD)/host/test_nbboot $(BUILD)/host/test_crc32 $(BUILD)/host/test_nbver $(BUILD)/host/test_farea $(BUILD)/host/test_evring $(BUILD)/host/test_cmdring $(BUILD)/host/test_stread $(BUILD)/host/test_pages $(BUILD)/host/test_bulk
	$(BUILD)/host/test_evring
	$(BUILD)/host/test_cmdring
	$(BUILD)/host/test_stread
	$(BUILD)/host/test_pages
	$(BUILD)/host/test_bulk
	$(BUILD)/host/test_crc32
	$(BUILD)/host/test_nbver
	$(BUILD)/host/test_farea
	$(BUILD)/host/test_uart
	$(BUILD)/host/test_nbboot

clean:
	rm -rf $(OUT)
