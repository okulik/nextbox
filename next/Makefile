# Next apps, built with z88dk in Docker (image pinned in Z88DK_IMAGE).
# -startup=1: z88dk's 32-column terminal (font from the ROM), so printf and AT codes
# work (startup 31 has no stdout).
# Outputs: ../build/next/<app>.nex, .lis (per-file list), .map
IMAGE := $(shell cat Z88DK_IMAGE)
OUT   := ../build/next
ZCC   := docker run --rm -v $(CURDIR)/..:/src -w /src/next $(IMAGE) zcc +zxn \
         -subtype=nex -clib=sdcc_iy -startup=1 -SO3 --list -m -create-app
COMMON := common/nextreg.h common/frame.h Z88DK_IMAGE

# $(call build,<source>,<app>)
define build
	@mkdir -p $(OUT)
	$(ZCC) $(1) -o ../build/next/$(2).bin
	@mv -f $(dir $(1))*.lis ../build/next/ 2>/dev/null || true
	@ls -l $@
endef

.PHONY: hello sloopdev clean
hello: $(OUT)/hello.nex
sloopdev: $(OUT)/sloopdev.nex

$(OUT)/hello.nex: hello/hello.c $(COMMON)
	$(call build,hello/hello.c,hello)

# The resident dev launcher (task 8): see launcher/sloopdev.c and tools/nxdev/push.py.
$(OUT)/sloopdev.nex: launcher/sloopdev.c $(COMMON)
	$(call build,launcher/sloopdev.c,sloopdev)

clean:
	rm -rf $(OUT)
