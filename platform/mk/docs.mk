# SPDX-License-Identifier: MIT
# Documents with Pandoc (platform/docker/pandoc.Dockerfile): a module makes a PDF and a one-file HTML from Markdown
# with $(call nb_pandoc,...), under its own goal. The tools run in PANDOC_IMAGE, which carries Pandoc, Typst and the
# fonts, so the host needs only Docker and make. The image's tag is the Dockerfile's hash (as PI_IMAGE's is), so an
# edited Dockerfile is a new image. The top dir is mounted at /src.
PANDOC_DOCKERFILE := $(abspath $(NB_PLATFORM)/docker/pandoc.Dockerfile)
PANDOC_IMAGE      := nextbox/pandoc:$(shell git hash-object $(PANDOC_DOCKERFILE) | cut -c1-12)

.PHONY: pandoc-image

pandoc-image:
	@docker image inspect $(PANDOC_IMAGE) >/dev/null 2>&1 || \
	  docker build -t $(PANDOC_IMAGE) -f $(PANDOC_DOCKERFILE) $(dir $(PANDOC_DOCKERFILE))

# $(call nb_pandoc,<dir>,<arguments>): pandoc run in <dir> (a path under the top dir, relative to it), as the caller;
# its arguments name files relative to <dir> or under /src. $(call nb_typst,<dir>,<arguments>): typst, the same way.
# A PDF is two steps, pandoc -s -t typst-smart then typst compile: Pandoc's own --pdf-engine=typst first converts each
# SVG image with rsvg-convert, which the image does not carry (Typst reads SVG itself), and warns for each. -smart
# keeps the curly quotes of the Markdown's smart typography: with it, Pandoc writes plain ' and Typst would set a
# prime after a digit (FM-1's).
nb_docs_run = docker run --rm --user $$(id -u):$$(id -g) -e HOME=/tmp -v $(NB_MOUNT):/src -w /src/$(1) $(PANDOC_IMAGE)
nb_pandoc = $(call nb_docs_run,$(1)) pandoc $(2)
nb_typst  = $(call nb_docs_run,$(1)) typst $(2)
