#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# A stand-in for a release's files, for the site's build cases: bash site/tests/fake-release.sh OUT VERSION SRC
# Writes into OUT the installer (a few KB of filler) and its .sha256, a manual PDF (only its %PDF- header is real),
# the source archive nextbox-VERSION-source.tar.gz (SRC's docs/manual, docs/logo and CHANGELOG.md, when SRC has
# one, under nextbox-VERSION/), and the
# repo's SUPPORTED.md. Any other source archive in OUT goes, so OUT holds one release.
set -euo pipefail

if [ $# -ne 3 ]; then
  echo "usage: fake-release.sh OUT VERSION SRC" >&2
  exit 2
fi
here=$(cd "$(dirname "$0")" && pwd)
out=$1
version=$2
src=$(cd "$3" && pwd)
for d in docs/manual docs/logo; do
  if [ ! -d "$src/$d" ]; then
    echo "fake-release: no $d in $src" >&2
    exit 1
  fi
done
mkdir -p "$out"
out=$(cd "$out" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

rm -f "$out"/nextbox-*-source.tar.gz
for _ in $(seq 64); do
  printf 'NEXTBOX stand-in installer, not a program\n'
done > "$out/nextbox-installer.nex"
if command -v sha256sum > /dev/null; then
  (cd "$out" && sha256sum nextbox-installer.nex > nextbox-installer.nex.sha256)
else
  (cd "$out" && shasum -a 256 nextbox-installer.nex > nextbox-installer.nex.sha256)
fi
printf '%%PDF-1.7\n%% NEXTBOX stand-in manual, not a document\n%%%%EOF\n' > "$out/nextbox-manual.pdf"
mkdir -p "$tmp/nextbox-$version/docs"
cp -R "$src/docs/manual" "$src/docs/logo" "$tmp/nextbox-$version/docs/"
if [ -d "$src/docs/images" ]; then cp -R "$src/docs/images" "$tmp/nextbox-$version/docs/"; fi
if [ -f "$src/CHANGELOG.md" ]; then cp "$src/CHANGELOG.md" "$tmp/nextbox-$version/"; fi
COPYFILE_DISABLE=1 tar -C "$tmp" -czf "$out/nextbox-$version-source.tar.gz" "nextbox-$version"
cp "$here/../../SUPPORTED.md" "$out/SUPPORTED.md"
