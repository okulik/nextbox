#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Build the Nextbox site from a release's manual (SRC: docs/manual, docs/logo) and files (ASSETS), check it, and
# optionally serve it:
#   site/build.sh --src DIR --assets DIR --version TAG [--preview] [--config FILE] [--no-search] [--out DIR]
#                 [--serve]
# The output defaults to site/public. The site links the release's files on GitHub and serves none of them.
# --preview accepts missing release files (a working tree has no release) but still needs SUPPORTED.md: the manual
# links to /supported/. The local preview, from the repo's root:
#   site/build.sh --src . --assets dist --version TAG --preview --serve
# Another Hugo than the site's version warns, and stops the build under CI=true (as CI and the Pages workflow run).
set -euo pipefail

site=$(cd "$(dirname "$0")" && pwd)
hugo_want=v0.172.3
releases=https://github.com/okulik/nextbox/releases/download/

usage() {
  sed -n '5,6p' "$0" | sed 's/^# *//' >&2
  exit 2
}

src=""
assets=""
version=""
preview=false
config=""
search=true
out=""
serve=false
while [ $# -gt 0 ]; do
  case $1 in
    --src | --assets | --version | --config | --out)
      [ $# -ge 2 ] || usage
      case $1 in
        --src) src=$2 ;;
        --assets) assets=$2 ;;
        --version) version=$2 ;;
        --config) config=$2 ;;
        --out) out=$2 ;;
      esac
      shift 2
      ;;
    --preview) preview=true; shift ;;
    --no-search) search=false; shift ;;
    --serve) serve=true; shift ;;
    *) usage ;;
  esac
done
[ -n "$src" ] && [ -n "$assets" ] && [ -n "$version" ] || usage
[ -n "$out" ] || out=$site/public
mkdir -p "$out"
out=$(cd "$out" && pwd)
if [ -n "$config" ]; then
  config=$(cd "$(dirname "$config")" && pwd)/$(basename "$config")
fi

step() { # step NAME COMMAND...: stops the build when the command fails
  local name=$1
  shift
  if ! "$@"; then
    echo "build: $name failed" >&2
    exit 1
  fi
}

have=$(hugo version | awk '{print $2}')
if [ "${have%%[+-]*}" != "$hugo_want" ]; then
  if [ "${CI-}" = true ]; then
    echo "build: hugo $have, the site is built with $hugo_want" >&2
    exit 1
  fi
  echo "build: warning: hugo $have, the site is built with $hugo_want" >&2
fi

fetch_args=(--src "$src" --assets "$assets" --version "$version")
if $preview; then
  fetch_args+=(--preview)
fi
step fetch python3 "$site/tools/fetch.py" "${fetch_args[@]}"

hugo_args=(--source "$site" --minify --cleanDestinationDir --destination "$out")
if [ -n "$config" ]; then
  hugo_args+=(--config "hugo.toml,$config")
fi
step hugo env HUGO_PARAMS_VERSION="$version" HUGO_PARAMS_PREVIEW="$preview" HUGO_PARAMS_SEARCH="$search" \
  HUGO_PARAMS_RELEASES="$releases" hugo "${hugo_args[@]}"

if ! $preview; then
  if command -v sha256sum > /dev/null; then
    sha=(sha256sum -c)
  else
    sha=(shasum -a 256 -c)
  fi
  (cd "$site/fetched/release" && step sha256 "${sha[@]}" nextbox-installer.nex.sha256)
fi

if $search; then
  step pagefind npx -y pagefind@1.6.0 --site "$out"
else
  echo "build: no search index in this build" >&2
fi

step anchors python3 "$site/tools/anchors.py" "$site/fetched/content/manual" "$out"
# Also in a preview: the manual's links to /supported/ need SUPPORTED.md
step sitecheck python3 "$site/tools/sitecheck.py" "$out" --forbid //nisdom.com --forbid //www.nisdom.com \
  --release-url "${releases}${version}/" --release-files "$site/fetched/release"

if $serve; then
  echo "build: serving $out at http://127.0.0.1:1313/"
  exec python3 -m http.server 1313 --bind 127.0.0.1 -d "$out"
fi
