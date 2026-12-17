# SPDX-License-Identifier: MIT
# Lint targets (rules.mk). All tools run in the LINT_IMAGE image (defs.mk) so results do not depend on the host; the
# top dir is mounted at /src, so paths are relative to it. Python and JSON: the files git tracks under the top dir.
# C: the platform's sources plus what modules add to LINT_C_SRC and LINT_C_INC (after their NB_ENGINE_DEPS, e.g.
# generated headers, are made).
LINT_DOCKER := $(NB_PLATFORM)/docker/lint.Dockerfile
LINT_DIR    := $(NB_PLATFORM)/tools/lint
# Run as the caller, not root, and without ruff's cache, so the container leaves no root-owned files in the tree
# (which an unprivileged rm -rf, e.g. standalone.sh's trap on a Linux runner, could not remove).
LINT_RUN    := docker run --rm --user $(shell id -u):$(shell id -g) -e RUFF_NO_CACHE=true -v $(CURDIR):/src -w /src $(LINT_IMAGE)

.PHONY: lint lint-image lint-py lint-sh lint-json lint-spdx lint-boundary lint-c lint-docs lint-links lint-gha check-standalone

lint: lint-py lint-sh lint-json lint-spdx lint-boundary lint-c lint-docs lint-links lint-gha

lint-image:
	@docker image inspect $(LINT_IMAGE) >/dev/null 2>&1 || \
	  docker build -t $(LINT_IMAGE) -f $(LINT_DOCKER) $(dir $(LINT_DOCKER))

lint-py: lint-image
	git ls-files '*.py' | xargs $(LINT_RUN) ruff check --config ruff.toml

# Shell scripts (shellcheck): the platform's here; the root and the modules add theirs to LINT_SH_FILES.
lint-sh: lint-image
	$(LINT_RUN) shellcheck $(NB_PLATFORM)/tools/pi/fetch-apks.sh $(LINT_DIR)/standalone.sh
	$(LINT_RUN) shellcheck --shell=sh $(NB_PLATFORM)/pi/init.d/nextboxd
ifneq ($(strip $(LINT_SH_FILES)),)
	$(LINT_RUN) shellcheck $(LINT_SH_FILES)
endif

lint-json: lint-image
	git ls-files '*.json' | xargs $(LINT_RUN) python3 $(LINT_DIR)/jsonc.py

# GitHub Actions workflows (actionlint, which runs shellcheck on the run steps too).
GHA_FILES := $(wildcard .github/workflows/*.yml)

lint-gha: lint-image
ifneq ($(GHA_FILES),)
	$(LINT_RUN) actionlint $(GHA_FILES)
else
	@echo "lint-gha: no .github/workflows here; the repository root checks them"
endif

# SPDX (tools/lint/spdx.py): each tracked source file carries the licence of its area. Standalone, everything is
# MIT. The root Makefile sets SPDX_DEFAULT and SPDX_AREAS (DIR=ID words), and modules add their own areas to
# SPDX_AREAS.
SPDX_DEFAULT ?= MIT

lint-spdx: lint-image
	git ls-files | xargs $(LINT_RUN) python3 $(LINT_DIR)/spdx.py --default $(SPDX_DEFAULT) \
	  $(addprefix --area ,$(SPDX_AREAS))

# Docs (tools/lint/docmeta.py): the guides say how things are, with no plan or task names, no history and no old
# names. The platform's docs here; the root and the modules add theirs to DOCMETA_FILES, and their old names to
# DOCMETA_FORBID (--forbid-re PATTERN words, as BOUNDARY_FORBID).
DOCMETA_FILES += $(NB_PLATFORM)/README.md $(wildcard $(NB_PLATFORM)/docs/*.md)
DOCMETA_FORBID += --forbid-re '\b(bank5test|uartprobe|mbtest|filespike|nbspike|filecheck|dzrp-bench|nxdev-deploy)\b' \
  --forbid-re '\b(nextboxd-host|release-check|debug-pi-batch|nxdev-test|lint-test)\b'

lint-docs: lint-image
	$(LINT_RUN) python3 $(LINT_DIR)/docmeta.py $(DOCMETA_FORBID) $(DOCMETA_FILES)

# Links (tools/lint/linkcheck.py): every relative link and image of the Markdown files in LINKCHECK_FILES resolves from
# its file's folder. Modules add their docs; none here.
lint-links: lint-image
ifneq ($(strip $(LINKCHECK_FILES)),)
	$(LINT_RUN) python3 $(LINT_DIR)/linkcheck.py $(LINKCHECK_FILES)
else
	@echo "lint-links: no files to check here"
endif

# Boundary (tools/lint/boundary.py): the platform must not reach a module. The root Makefile sets
# BOUNDARY_FORBID (--forbid STR and --forbid-re PATTERN words); standalone there is nothing to forbid and check-standalone covers it.
lint-boundary: lint-image
ifdef BOUNDARY_FORBID
	$(LINT_RUN) python3 $(LINT_DIR)/boundary.py $(BOUNDARY_FORBID) $(NB_PLATFORM)
else
	@echo "lint-boundary: nothing to forbid standalone; check-standalone covers it"
endif

# The platform alone, copied to a temp dir (tools/lint/standalone.sh). Separate from lint; CI runs it.
check-standalone:
	NB_JOBS=$(NB_JOBS) $(LINT_DIR)/standalone.sh

# The platform's first, then the modules'.
LINT_C_SRC := $(wildcard $(NB_PLATFORM)/pi/src/*.c $(NB_PLATFORM)/pi/tests/*.c $(NB_PLATFORM)/next/tests/*.c) \
  $(NB_PLATFORM)/next/common/evring.c $(NB_PLATFORM)/next/common/uart.c $(NB_PLATFORM)/next/common/nbboot.c \
  $(LINT_C_SRC)
LINT_C_INC := -I $(NB_PLATFORM)/pi/src -I $(NB_PLATFORM)/proto $(LINT_C_INC)

# exhaustive: at the default level cppcheck 2.18.3 exits 1 on the normalCheckLevelMaxBranches information message.
# -j needs a build dir (the whole-program checks run from the dumps kept there; a re-run rereads only what
# changed). It is under $(BUILD), relative to the mounted top dir, and made here so the caller owns it.
LINT_C_BUILD := $(or $(patsubst $(CURDIR)/%,%,$(filter $(CURDIR)/%,$(BUILD))),build)/cppcheck

lint-c: lint-image $(NB_ENGINE_DEPS)
	mkdir -p $(LINT_C_BUILD)
	$(LINT_RUN) cppcheck -j $(NB_JOBS) --cppcheck-build-dir=$(LINT_C_BUILD) --enable=warning,portability,performance --error-exitcode=1 --inline-suppr --std=c11 --check-level=exhaustive \
	  $(LINT_C_INC) $(LINT_C_SRC)
