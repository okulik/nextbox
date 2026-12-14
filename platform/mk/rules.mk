# SPDX-License-Identifier: MIT
# The rules, read last by the top-level makefiles (after defs.mk and, at the root, the modules): every list a module
# appends to is final here, so the fragments use them as plain prerequisites. One make sees the whole graph.
# The default goal: the first target a module defines, or test for the platform alone.
.DEFAULT_GOAL := $(or $(.DEFAULT_GOAL),test)
.PHONY: test clean FORCE
FORCE:

include $(addprefix $(NB_PLATFORM)/mk/,pi.mk next.mk devloop.mk lint.mk release.mk)

# The platform's tests (with the modules' engines in nextboxd), then each module's.
test: pi-test next-test py-test $(MODULE_TESTS)

clean:
	rm -rf $(BUILD)

# -j by default (defs.mk), now that the modules have added their goals.
$(eval MAKEFLAGS += $(NB_JOBS_FLAG))
