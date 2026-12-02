# Lint targets. All tools run in the nextbox/lint image so results do not depend on the host.
LINT_IMAGE  := nextbox/lint:1
LINT_DOCKER := docker/lint.Dockerfile
LINT_DIR    := tools/lint
LINT_RUN    := docker run --rm -v $(CURDIR):/src -w /src $(LINT_IMAGE)

.PHONY: lint lint-image lint-py lint-sh lint-json

lint: lint-py lint-sh lint-json

lint-image:
	@docker image inspect $(LINT_IMAGE) >/dev/null 2>&1 || \
	  docker build -t $(LINT_IMAGE) -f $(LINT_DOCKER) $(dir $(LINT_DOCKER))

lint-py: lint-image
	git ls-files '*.py' | grep -v '^third_party/' | xargs $(LINT_RUN) ruff check --config ruff.toml

lint-sh: lint-image
	$(LINT_RUN) shellcheck tools/pi/fetch-apks.sh
	$(LINT_RUN) shellcheck --shell=sh pi/init.d/sloopd

lint-json: lint-image
	git ls-files '*.json' | grep -v '^third_party/' | xargs $(LINT_RUN) python3 $(LINT_DIR)/jsonc.py
