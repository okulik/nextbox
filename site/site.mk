# SPDX-License-Identifier: GPL-3.0-only
# The website nextbox.nisdom.com (site/), included by the root Makefile after the modules and before the platform's
# rules (platform/mk/rules.mk). site/build.sh builds it from a folder with docs/manual and docs/logo and a folder
# with a release's files; site/release-build.sh builds it for a published release (the Pages workflow). make test
# runs its tools' unit tests, make lint its shell scripts; site-test builds the site from this tree's manual with a
# stand-in release (site/tests/fake-release.sh) and runs its build cases, then the release build's cases
# (site/tests/release.sh, with stand-ins for gh and curl).
SITE := $(patsubst %/,%,$(dir $(lastword $(MAKEFILE_LIST))))

MODULE_PY_TESTS += $(SITE)/tools
LINT_SH_FILES   += $(SITE)/build.sh $(SITE)/release-build.sh $(SITE)/tests/run.sh $(SITE)/tests/layout.sh \
  $(SITE)/tests/fake-release.sh $(SITE)/tests/release.sh

.PHONY: site-test

# The search case needs npx and the network, so it is left out here: bash site/tests/run.sh SRC ASSETS VERSION
# runs it.
site-test:
	@tmp=$$(mktemp -d) && trap 'rm -rf "$$tmp"' EXIT && mkdir -p "$$tmp/src/docs" && \
	  cp -R docs/manual docs/logo "$$tmp/src/docs/" && \
	  bash $(SITE)/tests/fake-release.sh "$$tmp/assets" v9.9.9 "$$tmp/src" && \
	  bash $(SITE)/tests/run.sh --no-search "$$tmp/src" "$$tmp/assets" v9.9.9
	@bash $(SITE)/tests/release.sh

# The site's lines of `make help`, after the module's (GNU make 3.81 has no define +=).
define SITE_HELP
Site (nextbox.nisdom.com)
  make site-test               build the site from docs/manual with a stand-in release and run its build cases,
                               then the release build's cases
endef
define SITE_NL


endef
NB_HELP := $(if $(NB_HELP),$(NB_HELP)$(SITE_NL))$(SITE_HELP)
