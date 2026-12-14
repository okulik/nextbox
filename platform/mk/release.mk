# SPDX-License-Identifier: MIT
# The release (spec 7): the installer NEX of a module, packed by tools/nxdev/nbpack.py. Included by the top-level
# makefiles (root, platform/Makefile) after devloop.mk; paths are relative to the top dir.
#
# A module names its release in its module.mk (read when the rules run, so the module is included after this file):
#   NB_RELEASE_APP        the app target: its NEX is $(BUILD)/next/<app>.nex
#   NB_RELEASE_NAME       the release file: $(DIST)/<name>.nex
#   NB_FWID               the firmware id in the payload header ([A-Za-z0-9_]{1,8})
#   NB_RELEASE_MAKEFLAGS  variables the app is built with for a release (dev hooks off)
#   NB_INSTALL_NEX        the installed file on the Next card (the app reads it from nb_release.h: pi.mk)
#   NB_RELEASE_CHECKS     extra commands run at the end of release and release-broken (empty by default)
#
# make release         refuses a dirty tree (git status --porcelain, submodules included) unless ALLOW_DIRTY=1, and
#                      with RELEASE_TAG set a VERSION that differs; builds nextboxd (make pi) and the app with this
#                      run's VERSION, in parallel; writes $(DIST)/<name>.nex (verified as it is packed),
#                      <name>.nex.sha256, nextbox-<version>-source.tar.gz (tools/srcarchive.py: under
#                      nextbox-<version>/) and SUPPORTED.md; then verifies $(DIST)/<name>.nex for VERSION and NB_FWID
#                      and its .sha256, and runs NB_RELEASE_CHECKS.
# make release-broken  $(DIST)-test/<name>-broken.nex: version <VERSION>-broken, one byte of the xz stream flipped
#                      after the header is made (the install failure screen: the Pi finds it damaged); then runs
#                      NB_RELEASE_CHECKS. `make release release-broken` runs the two in order, so the checks of the
#                      second see both files.
DIST         ?= $(CURDIR)/dist
NB_SUPPORTED ?= SUPPORTED.md
NBPACK       := python3 $(NB_TOOLS)/nxdev/nbpack.py
NB_RELEASE_NEX = $(DIST)/$(NB_RELEASE_NAME).nex
NB_BROKEN_NEX  = $(DIST)-test/$(NB_RELEASE_NAME)-broken.nex
NB_SRC_NAME    = nextbox-$(VERSION)
SHA256SUM    ?= $(if $(shell command -v sha256sum 2>/dev/null),sha256sum,shasum -a 256)

# $(error) in the recipe, so `make -n` refuses too.
NB_RELEASE_NEEDS = @$(if $(and $(NB_RELEASE_APP),$(NB_RELEASE_NAME),$(NB_FWID)),,$(error no module names a release: \
  NB_RELEASE_APP, NB_RELEASE_NAME and NB_FWID are set by a module.mk (use the root Makefile)))true

# nextboxd and the app with this run's VERSION (the payload gets the same one): one sub-make, so the two build in
# parallel. It joins this make's jobserver; when this make runs its goals in order (`make release release-broken`)
# there is none, and the sub-make gets its own -j.
NB_RELEASE_JOBS  = $(if $(findstring jobserver,$(MAKEFLAGS)),,-j$(NB_JOBS))
NB_RELEASE_BUILD = $(MAKE) --no-print-directory $(NB_RELEASE_JOBS) pi $(NB_RELEASE_APP) VERSION='$(VERSION)' \
  $(NB_RELEASE_MAKEFLAGS)
NB_PACK_ARGS = --nex $(BUILD)/next/$(NB_RELEASE_APP).nex --bin $(NB_PI_DAEMON).stripped \
  --loader $(NB_TOOLS)/nxdev/nbboot.py --fwid '$(NB_FWID)'

# The end of a release: the NEX verified again for VERSION and NB_FWID, its .sha256, then the module's checks.
define NB_RELEASE_VERIFY
$(NBPACK) verify $(NB_RELEASE_NEX) --version '$(VERSION)' --fwid '$(NB_FWID)'
cd $(DIST) && $(SHA256SUM) -c $(NB_RELEASE_NAME).nex.sha256
$(NB_RELEASE_CHECKS)
endef

.PHONY: release release-broken

release:
	$(NB_RELEASE_NEEDS)
	@if [ "$(ALLOW_DIRTY)" != 1 ] && [ -n "$$(git status --porcelain --ignore-submodules=none)" ]; then \
	  git status --porcelain --ignore-submodules=none; \
	  echo "make release: the tree is dirty (above): commit first, or ALLOW_DIRTY=1 for a test build"; exit 1; fi
	@if [ -n "$(RELEASE_TAG)" ] && [ "$(RELEASE_TAG)" != "$(VERSION)" ]; then \
	  echo "make release: VERSION $(VERSION) is not RELEASE_TAG $(RELEASE_TAG)"; exit 1; fi
	+$(NB_RELEASE_BUILD)
	@mkdir -p $(DIST)
	rm -f $(NB_RELEASE_NEX) $(NB_RELEASE_NEX).sha256 $(DIST)/nextbox-*-source.tar.gz $(DIST)/SUPPORTED.md
	$(NBPACK) pack $(NB_PACK_ARGS) --version '$(VERSION)' --out $(NB_RELEASE_NEX)
	cd $(DIST) && $(SHA256SUM) $(NB_RELEASE_NAME).nex > $(NB_RELEASE_NAME).nex.sha256
	python3 $(NB_TOOLS)/srcarchive.py $(DIST)/$(NB_SRC_NAME)-source.tar.gz $(NB_SRC_NAME)
	cp $(NB_SUPPORTED) $(DIST)/SUPPORTED.md
	@ls -l $(DIST)
	$(NB_RELEASE_VERIFY)

release-broken:
	$(NB_RELEASE_NEEDS)
	+$(NB_RELEASE_BUILD)
	@mkdir -p $(DIST)-test
	$(NBPACK) pack $(NB_PACK_ARGS) --version '$(VERSION)-broken' --out $(NB_BROKEN_NEX) --corrupt-for-test
	$(NB_RELEASE_CHECKS)
