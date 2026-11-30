# Next apps, built with z88dk in Docker (image pinned in Z88DK_IMAGE).
# -startup=1: ROM console, so printf and AT codes work (startup 31 has no stdout).
# Outputs: ../build/next/<app>.nex, .lis (per-file list), .map
IMAGE := $(shell cat Z88DK_IMAGE)
OUT   := ../build/next
ZCC   := docker run --rm -v $(CURDIR)/..:/src -w /src/next $(IMAGE) zcc +zxn \
         -subtype=nex -clib=sdcc_iy -startup=1 -SO3 --list -m -create-app

.PHONY: hello clean
hello: $(OUT)/hello.nex

$(OUT)/hello.nex: hello/hello.c common/nextreg.h Z88DK_IMAGE
	@mkdir -p $(OUT)
	$(ZCC) hello/hello.c -o ../build/next/hello.bin
	@mv -f hello/*.lis ../build/next/ 2>/dev/null || true
	@ls -l $@

clean:
	rm -rf $(OUT)
