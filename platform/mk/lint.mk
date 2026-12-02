# Lint targets. All tools run in the nextbox/lint image so results do not depend on the host. Included by the
# top-level makefiles (root, platform/Makefile); the top dir is mounted at /src, so paths are relative to it.
# Python and JSON: the files git tracks under the top dir. C: the platform's sources plus what modules add to
# LINT_C_SRC and LINT_C_INC (after their NB_ENGINE_DEPS, e.g. generated headers, are made).
LINT_IMAGE  := nextbox/lint:1
LINT_DOCKER := $(NB_PLATFORM)/docker/lint.Dockerfile
LINT_DIR    := $(NB_PLATFORM)/tools/lint
LINT_RUN    := docker run --rm -v $(CURDIR):/src -w /src $(LINT_IMAGE)

.PHONY: lint lint-image lint-py lint-sh lint-json lint-c lint-test

lint: lint-py lint-sh lint-json lint-c

lint-image:
	@docker image inspect $(LINT_IMAGE) >/dev/null 2>&1 || \
	  docker build -t $(LINT_IMAGE) -f $(LINT_DOCKER) $(dir $(LINT_DOCKER))

lint-py: lint-image
	git ls-files '*.py' | grep -v 'third_party/' | xargs $(LINT_RUN) ruff check --config ruff.toml

lint-sh: lint-image
	$(LINT_RUN) shellcheck $(NB_PLATFORM)/tools/pi/fetch-apks.sh
	$(LINT_RUN) shellcheck --shell=sh $(NB_PLATFORM)/pi/init.d/sloopd

lint-json: lint-image
	git ls-files '*.json' | grep -v 'third_party/' | xargs $(LINT_RUN) python3 $(LINT_DIR)/jsonc.py

LINT_C_SRC := $(wildcard $(NB_PLATFORM)/pi/src/*.c $(NB_PLATFORM)/pi/tests/*.c $(NB_PLATFORM)/next/tests/*.c) \
  $(NB_PLATFORM)/next/common/evring.c
LINT_C_INC := -I $(NB_PLATFORM)/pi/src -I $(NB_PLATFORM)/proto

.SECONDEXPANSION:
lint-c: lint-image $$(NB_ENGINE_DEPS)
	$(LINT_RUN) cppcheck --enable=warning,portability,performance --error-exitcode=1 --inline-suppr --std=c11 --check-level=exhaustive \
	  $(LINT_C_INC) $(LINT_C_SRC)

# The lint tools' own tests.
lint-test:
	python3 -m unittest discover -s $(LINT_DIR)/tests -t $(LINT_DIR)
