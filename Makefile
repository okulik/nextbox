# SPDX-License-Identifier: GPL-3.0-only
# The repo root: the platform (platform/mk/*.mk) and the firmware modules (firmware/*/module.mk), with the same
# target names as always. All output goes to build/. `make -C platform ...` builds the platform alone.
include platform/mk/defs.mk
BUILD       := $(CURDIR)/build
NB_PLATFORM := platform
NB_TOP      := 1

.PHONY: all test module-py-test clean
all: gen

# Licences: the root's files are GPL-3.0-only, the platform's are MIT (modules add their areas, see lint-spdx).
SPDX_DEFAULT := GPL-3.0-only
SPDX_AREAS   := $(NB_PLATFORM)=MIT

# The platform must not reach the modules or SLOOP's upstream (lint-boundary).
BOUNDARY_FORBID := --forbid firmware/ --forbid third_party/ --forbid-re '\b(from|import)\s+firmware\.[A-Za-z_]'

# The root's docs, checked by lint-docs (the platform's and the modules' add theirs).
DOCMETA_FILES := README.md SUPPORTED.md LICENSING.md

include $(NB_PLATFORM)/mk/pi.mk $(NB_PLATFORM)/mk/next.mk $(NB_PLATFORM)/mk/devloop.mk $(NB_PLATFORM)/mk/release.mk \
  $(NB_PLATFORM)/mk/lint.mk
include $(wildcard firmware/*/module.mk)

# The platform's tests (with the modules' engines in nextboxd), then each module's.
test: pi-test next-test nxdev-test lint-test $(MODULE_TESTS) module-py-test

module-py-test:
	@for d in $(MODULE_PY_TESTS); do python3 -m unittest discover -s $$d || exit 1; done

clean:
	rm -rf $(BUILD)

NB_PARALLEL_GOALS += module-py-test
# -j by default (platform/mk/defs.mk), now that the modules have added their goals.
$(eval MAKEFLAGS += $(NB_JOBS_FLAG))
