# Next apps, built with z88dk in Docker (image pinned in Z88DK_IMAGE).
# -startup=1 (default): z88dk's 32-column terminal (font from the ROM), so printf and
# AT codes work. -startup=31: no stdio at all (bank5test, which must not touch the screen).
# Outputs: ../build/next/<app>.nex, .lis (per-file list), .map
IMAGE := $(shell cat Z88DK_IMAGE)
OUT   := ../build/next
ZCC   := docker run --rm -v $(CURDIR)/..:/src -w /src/next $(IMAGE) zcc +zxn \
         -subtype=nex -clib=sdcc_iy -SO3 --list --c-code-in-asm -m -create-app
COMMON := common/nextreg.h common/frame.h Z88DK_IMAGE

# Warnings fail the build: zcc output (sdcc C and z80asm alike) goes to $(OUT)/<app>.log, and any line with
# "warning" (case-insensitive) fails the recipe. Checked with the pinned image: sdcc prints its C warnings on
# stderr as "file.c:N: warning NNN: ..." (e.g. 110 in spike.c, since fixed), so they do fail reliably. The
# pinned zcc prints no warnings for its crt or libraries on any of these apps, so no filter is needed.
# $(call build,<sources>,<app>[,<startup>])
define build
	@mkdir -p $(OUT)
	@# zcc output is kept in $(OUT)/<app>.log; any warning in it fails the build (see the note above the macro).
	@# zcc's own exit status is kept via a status file, because plain sh has no pipefail.
	@{ $(ZCC) -startup=$(if $(3),$(3),1) $(1) -o ../build/next/$(2).bin 2>&1; echo $$? >$(OUT)/$(2).rc; } | tee $(OUT)/$(2).log; \
	  rc=`cat $(OUT)/$(2).rc`; rm -f $(OUT)/$(2).rc; \
	  if [ "$$rc" != 0 ]; then echo "zcc failed ($$rc)"; exit 1; fi; \
	  if grep -i 'warning' $(OUT)/$(2).log; then echo "error: zcc warnings in $(2) (lines above)"; rm -f $@; exit 1; fi
	@mv -f $(dir $(firstword $(1)))*.lis ../build/next/ 2>/dev/null || true
	@ls -l $@
endef

.PHONY: hello sloopdev bank5test uartprobe mbtest spike clean
hello: $(OUT)/hello.nex
sloopdev: $(OUT)/sloopdev.nex
bank5test: $(OUT)/bank5test.nex
uartprobe: $(OUT)/uartprobe.nex
mbtest: $(OUT)/mbtest.nex
spike: $(OUT)/spike.nex

$(OUT)/hello.nex: hello/hello.c $(COMMON)
	$(call build,hello/hello.c,hello)

# The resident dev launcher (task 8): see launcher/sloopdev.c and tools/nxdev/push.py.
$(OUT)/sloopdev.nex: launcher/sloopdev.c $(COMMON)
	$(call build,launcher/sloopdev.c,sloopdev)

# Hardware check that nxdev push puts bank 5 into the ULA BRAM (task 8: banks 5 and 7 live in BRAM).
$(OUT)/bank5test.nex: bank5test/bank5test.c bank5test/screen.asm $(COMMON)
	$(call build,bank5test/bank5test.c bank5test/screen.asm,bank5test,31)

# UART launch spike (task 10): types a command on the Pi's serial console. See docs/spikes/uart-launch.md.
$(OUT)/uartprobe.nex: uartprobe/uartprobe.c $(COMMON)
	$(call build,uartprobe/uartprobe.c,uartprobe)

# sloopd attach/detach check (task 12): a fixed-page SLNX mailbox with a moving heartbeat, no events.
$(OUT)/mbtest.nex: mbtest/mbtest.c ../proto/slnx.h $(COMMON)
	$(call build,mbtest/mbtest.c,mbtest)

# Spikes 1c/1d (task 13): NextZXOS mailbox, 1 kHz keyboard scan on CTC 0, event ring.
SPIKE_SRC := spike/spike.c common/mailbox.c common/evring.c common/kbd.asm
$(OUT)/spike.nex: $(SPIKE_SRC) common/kbd.h common/mailbox.h common/evring.h ../proto/slnx.h $(COMMON)
	$(call build,$(SPIKE_SRC),spike)
	@mv -f common/*.lis ../build/next/ 2>/dev/null || true

clean:
	rm -rf $(OUT)
