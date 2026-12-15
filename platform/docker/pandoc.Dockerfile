# SPDX-License-Identifier: MIT
# The manual's image (PANDOC_IMAGE, platform/mk/defs.mk; its tag is this file's hash): Pandoc, Typst as its PDF engine
# and the fonts the manual sets in (Inter for the text, DejaVu Sans Mono for code), all installed here, so a build
# reads no font of the host and needs no network. Pandoc writes Typst source and Typst makes the PDF; both read PNG
# and SVG. Pinned by the multi-arch index digest, as pi-cross.Dockerfile is; the packages come from Alpine 3.23.
FROM alpine:3.23@sha256:469c9ea410b9215eaee7976ba6c0639039b444be8e5d638f7abbada189971eb2
RUN apk add --no-cache pandoc-cli~3.8 typst~0.14 font-inter font-dejavu
