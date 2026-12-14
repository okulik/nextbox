#!/bin/sh
# SPDX-License-Identifier: MIT
# Copy the tracked files of platform/ alone to a temp dir and run `make test lint` there. This is the boundary
# check that an include path set from outside cannot fool. The copy gets its own git repo so the targets that use
# `git ls-files` work. Run from anywhere inside the repo.
set -eu
top=$(git rev-parse --show-toplevel)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/nb"
cd "$top"
git ls-files platform | tar -cf - -T - | tar -xf - -C "$tmp/nb"
unset GIT_DIR GIT_INDEX_FILE GIT_WORK_TREE
(cd "$tmp/nb/platform" && git init -q && git add -A)
# A make of its own, with its own jobs (mk/defs.mk; NB_JOBS from the caller), not a sub-make: make 4 gives a script
# started from a recipe no jobserver ("jobserver unavailable: using -j1").
unset MAKEFLAGS MFLAGS MAKELEVEL
make -C "$tmp/nb/platform" test lint
found=$(ls -A "$tmp/nb")
if [ "$found" != platform ]; then
	echo "standalone: the build wrote outside platform/: $found" >&2
	exit 1
fi
echo "standalone OK"
