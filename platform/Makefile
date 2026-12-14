# SPDX-License-Identifier: MIT
# The platform on its own: `make -C platform test lint` needs no module present. Output goes to
# platform/build. nextboxd is built with the platform's test engine only (nextboxd-testeng). The root Makefile
# includes the same fragments, then the modules.
include mk/defs.mk
BUILD       ?= $(CURDIR)/build
NB_PLATFORM := .
NB_TOP      := 1

.PHONY: all test clean
all: nextboxd-host

include mk/pi.mk mk/next.mk mk/devloop.mk mk/release.mk mk/lint.mk

test: pi-test next-test nxdev-test lint-test

clean:
	rm -rf $(BUILD)

# -j by default (mk/defs.mk).
$(eval MAKEFLAGS += $(NB_JOBS_FLAG))
