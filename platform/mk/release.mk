# SPDX-License-Identifier: MIT
# The release: the installer NEX of a module, packed by tools/nxdev/nbpack.py (rules.mk).
#
# A module names its release in its module.mk:
#   NB_RELEASE_APP        the app target: its NEX is $(NEXTDIR)/<app>.nex
#   NB_RELEASE_NAME       the release file: $(DIST)/<name>.nex
#   NB_FWID               the firmware id in the payload header ([A-Za-z0-9_]{1,8})
#   NB_RELEASE_MAKEFLAGS  variables the app is built with for a release (dev hooks off)
#   NB_INSTALL_NEX        the installed file on the Next card (the app reads it from nb_release.h, below)
#   NB_RELEASE_EXTRA      goals whose outputs a release puts in $(DIST), made after the installer and before the checks
#                         (empty by default: none); each is made with this run's VERSION and DIST
#   NB_RELEASE_CHECKS     extra commands run at the end of release and release-broken (empty by default)
#   NB_RELEASE_FILES      files the payload carries for a folder on the Next card (empty by default: none), as
#                         paths with no spaces; prerequisites of release and release-broken
#   NB_RELEASE_FILE_ARGS  their nbpack arguments, one --file 'NAME=PATH' each, quoted by the module (a NAME may hold
#                         a space); release verifies each again with --expect-file
#   NB_RELEASE_FILES_DIR  the folder on the Next card they are for (nbpl.h: the files part)
#
# make release         refuses a dirty tree (git status --porcelain, submodules included) unless ALLOW_DIRTY=1, and
#                      with RELEASE_TAG set a VERSION that differs, or a changelog (NB_CHANGELOG, when the repo has
#                      one) whose newest section is not RELEASE_TAG with a date (tools/changelog.py check); builds
#                      nextboxd (make pi) and the app with this
#                      run's VERSION, in parallel; writes $(DIST)/<name>.nex (verified as it is packed),
#                      <name>.nex.sha256, nextbox-<version>-source.tar.gz (tools/srcarchive.py: under
#                      nextbox-<version>/) and SUPPORTED.md, then makes the NB_RELEASE_EXTRA goals; then
#                      verifies $(DIST)/<name>.nex for VERSION, NB_FWID and the files, and its .sha256, and runs
#                      NB_RELEASE_CHECKS.
# make release-publish TAG=vX.Y.Z
#                      publishes the draft GitHub release that the release workflow (NB_RELEASE_WORKFLOW) made for
#                      the tag, and makes it the latest, only when the tag is here and on origin on the same commit,
#                      that commit is on origin/main, the workflow's newest run on it succeeded and the draft
#                      carries the installer, its .sha256, the source archive, SUPPORTED.md and the module's
#                      NB_RELEASE_PUBLISH_ASSETS; otherwise it says which does not hold and stops
#                      (tools/release_publish.py). With NB_RELEASE_PUBLISH_WATCH it then follows the run of that
#                      workflow which the publish starts.
# make release-broken  $(DIST)-test/<name>-broken.nex: version <VERSION>-broken, the same files, one byte of the xz
#                      stream flipped after the header is made (the install failure screen: the Pi finds it damaged);
#                      then runs NB_RELEASE_CHECKS. `make release release-broken` runs the two in order, so the
#                      checks of the second see both files.
NB_SUPPORTED ?= SUPPORTED.md
NB_CHANGELOG ?= CHANGELOG.md
NB_RELEASE_WORKFLOW ?= release.yml
NB_RELEASE_PUBLISH_ASSETS ?=
NB_RELEASE_PUBLISH_WATCH ?=
NBPACK       := python3 $(NB_TOOLS)/nxdev/nbpack.py
NB_RELEASE_NEX = $(DIST)/$(NB_RELEASE_NAME).nex
NB_BROKEN_NEX  = $(DIST)-test/$(NB_RELEASE_NAME)-broken.nex
NB_SRC_NAME    = nextbox-$(VERSION)
SHA256SUM    ?= $(if $(shell command -v sha256sum 2>/dev/null),sha256sum,shasum -a 256)

# $(error) in the recipe, so `make -n` refuses too. NB_RELEASE_FILES and NB_RELEASE_FILE_ARGS go together: the
# arguments without the files would pack no files, the files without the arguments name none.
NB_RELEASE_FILES_HALF = $(if $(strip $(NB_RELEASE_FILES)),$(if $(strip $(NB_RELEASE_FILE_ARGS)),,1),$(strip \
  $(NB_RELEASE_FILE_ARGS)))
NB_RELEASE_NEEDS = @$(if $(and $(NB_RELEASE_APP),$(NB_RELEASE_NAME),$(NB_FWID)),,$(error no module names a release: \
  NB_RELEASE_APP, NB_RELEASE_NAME and NB_FWID are set by a module.mk (use the root Makefile)))$(if \
  $(NB_RELEASE_FILES_HALF),$(error NB_RELEASE_FILES and NB_RELEASE_FILE_ARGS go together (module.mk): one is set \
  without the other))true

# nextboxd and the app with this run's VERSION (the payload gets the same one): one sub-make, so the two build in
# parallel. It joins this make's jobserver; when this make runs its goals in order (`make release release-broken`)
# there is none, and the sub-make gets its own -j.
NB_RELEASE_JOBS  = $(if $(findstring jobserver,$(MAKEFLAGS)),,-j$(NB_JOBS))
NB_RELEASE_BUILD = $(MAKE) --no-print-directory $(NB_RELEASE_JOBS) pi $(NB_RELEASE_APP) VERSION='$(VERSION)' \
  $(NB_RELEASE_MAKEFLAGS)
NB_PACK_ARGS = --nex $(NEXTDIR)/$(NB_RELEASE_APP).nex --bin $(NB_PI_DAEMON).stripped \
  --loader $(NB_TOOLS)/nxdev/nbboot.py --fwid '$(NB_FWID)'$(NB_PACK_FILES)
# The files part, only when a module sets NB_RELEASE_FILES; verify expects the same files.
NB_PACK_FILES   = $(if $(NB_RELEASE_FILES), --files-dir '$(NB_RELEASE_FILES_DIR)' $(NB_RELEASE_FILE_ARGS))
NB_EXPECT_FILES = $(if $(NB_RELEASE_FILES), $(subst --file ,--expect-file ,$(NB_RELEASE_FILE_ARGS)))

# The end of a release: the NEX verified again for VERSION, NB_FWID and the files, its .sha256, then the module's
# checks.
define NB_RELEASE_VERIFY
$(NBPACK) verify $(NB_RELEASE_NEX) --version '$(VERSION)' --fwid '$(NB_FWID)'$(NB_EXPECT_FILES)
cd $(DIST) && $(SHA256SUM) -c $(NB_RELEASE_NAME).nex.sha256
$(NB_RELEASE_CHECKS)
endef

.PHONY: release release-broken release-publish nb-release-h-force

# The release header of the Next app (NB_RELEASE_H): the version (VERSION, the one this make run also gives nextboxd
# and the payload), in capitals for the screen, the installed file and the firmware id the module names (empty when
# no module sets them). Rewritten only when its text changes, so the app builds again only then.
# $(call nb_release_h,V): the shell command that prints the text of a release header of version V (a module may make
# one of its own with another version, as for its screenshots).
nb_hash := \#
nb_release_h = { echo '/* Generated by the build (platform/mk/release.mk): the release version, the installed file, the firmware id. */'; \
  echo '$(nb_hash)define NB_VERSION "$(1)"'; \
  echo '$(nb_hash)define NB_VERSION_UC "$(shell echo '$(1)' | tr a-z A-Z)"'; \
  echo '$(nb_hash)define NB_INSTALL_NEX "$(NB_INSTALL_NEX)"'; echo '$(nb_hash)define NB_FWID "$(NB_FWID)"'; }
$(NB_RELEASE_H): nb-release-h-force
	@mkdir -p $(@D)
	@$(call nb_release_h,$(VERSION)) > $@.tmp
	@if cmp -s $@.tmp $@; then rm -f $@.tmp; else mv -f $@.tmp $@; echo "$@: $(VERSION)"; fi

release: $(NB_RELEASE_FILES)
	$(NB_RELEASE_NEEDS)
	@if [ "$(ALLOW_DIRTY)" != 1 ] && [ -n "$$(git status --porcelain --ignore-submodules=none)" ]; then \
	  git status --porcelain --ignore-submodules=none; \
	  echo "make release: the tree is dirty (above): commit first, or ALLOW_DIRTY=1 for a test build"; exit 1; fi
	@if [ -n "$(RELEASE_TAG)" ] && [ "$(RELEASE_TAG)" != "$(VERSION)" ]; then \
	  echo "make release: VERSION $(VERSION) is not RELEASE_TAG $(RELEASE_TAG)"; exit 1; fi
	@if [ -n "$(RELEASE_TAG)" ] && [ -f "$(NB_CHANGELOG)" ]; then \
	  python3 $(NB_TOOLS)/changelog.py check $(NB_CHANGELOG) $(RELEASE_TAG) || \
	  { echo "make release: head the changes ## $(RELEASE_TAG) (YYYY-MM-DD) in $(NB_CHANGELOG), tag again"; exit 1; }; fi
	+$(NB_RELEASE_BUILD)
	@mkdir -p $(DIST)
	rm -f $(NB_RELEASE_NEX) $(NB_RELEASE_NEX).sha256 $(DIST)/nextbox-*-source.tar.gz $(DIST)/SUPPORTED.md
	$(NBPACK) pack $(NB_PACK_ARGS) --version '$(VERSION)' --out $(NB_RELEASE_NEX)
	cd $(DIST) && $(SHA256SUM) $(NB_RELEASE_NAME).nex > $(NB_RELEASE_NAME).nex.sha256
	python3 $(NB_TOOLS)/srcarchive.py $(DIST)/$(NB_SRC_NAME)-source.tar.gz $(NB_SRC_NAME)
	cp $(NB_SUPPORTED) $(DIST)/SUPPORTED.md
	$(if $(strip $(NB_RELEASE_EXTRA)),+$(MAKE) --no-print-directory $(NB_RELEASE_EXTRA) VERSION='$(VERSION)')
	@ls -l $(DIST)
	$(NB_RELEASE_VERIFY)

release-publish:
	@python3 $(NB_TOOLS)/release_publish.py '$(TAG)' --workflow $(NB_RELEASE_WORKFLOW) \
	  --watch '$(NB_RELEASE_PUBLISH_WATCH)' --asset $(NB_RELEASE_NAME).nex --asset $(NB_RELEASE_NAME).nex.sha256 \
	  --asset 'nextbox-$(TAG)-source.tar.gz' --asset SUPPORTED.md $(addprefix --asset ,$(NB_RELEASE_PUBLISH_ASSETS))

release-broken: $(NB_RELEASE_FILES)
	$(NB_RELEASE_NEEDS)
	+$(NB_RELEASE_BUILD)
	@mkdir -p $(DIST)-test
	$(NBPACK) pack $(NB_PACK_ARGS) --version '$(VERSION)-broken' --out $(NB_BROKEN_NEX) --corrupt-for-test
	$(NB_RELEASE_CHECKS)
