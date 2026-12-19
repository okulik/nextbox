# SPDX-License-Identifier: GPL-3.0-only
# The repo root: the platform's definitions, the firmware modules (firmware/*/module.mk), the website (site/site.mk),
# then the platform's rules; one make and one graph. All output goes to build/. `make -C platform ...` builds the
# platform alone.
include platform/mk/defs.mk

# Licences: the root's files are GPL-3.0-only, the platform's are MIT (modules add their areas, see lint-spdx).
SPDX_DEFAULT := GPL-3.0-only
SPDX_AREAS   := $(NB_PLATFORM)=MIT

# The platform must not reach the modules or SLOOP's upstream (lint-boundary).
BOUNDARY_FORBID := --forbid firmware/ --forbid third_party/ --forbid-re '\b(from|import)\s+firmware\.[A-Za-z_]'

# The root's docs, checked by lint-docs (the platform's and the modules' add theirs).
DOCMETA_FILES := README.md SUPPORTED.md LICENSING.md CONTRIBUTING.md
# and their relative links and images, checked by lint-links (the modules add their docs).
LINKCHECK_FILES := README.md CONTRIBUTING.md

include $(wildcard firmware/*/module.mk)
include site/site.mk
include platform/mk/rules.mk
