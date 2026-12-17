#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Build the site for a published release, as the Pages workflow deploys it:
#   site/release-build.sh [--allow-draft] [--latest] [--no-search] [--out DIR] TAG
# Run inside a clone that has TAG, with gh logged in or GH_TOKEN (and GH_REPO) set. The site's code is this folder's
# (a hand run takes it from the branch checked out); the manual is TAG's, from git archive, and must equal the copy
# in the release's source archive; the release's files come from GitHub. The output defaults to the clone's
# site/public. Refused: a TAG that is not vX.Y.Z (exit 2), a draft (unless --allow-draft: the rehearsal before
# publishing, which skips the check that the release's URLs answer), a prerelease, with --latest a release that is
# not the latest, a manual that differs from the source archive's, a failed build, a release URL that does not
# answer. Each refusal is one "release-build: ..." line on stderr and exit 1.
set -euo pipefail

site=$(cd "$(dirname "$0")" && pwd)
releases=https://github.com/okulik/nextbox/releases/download/

usage() {
  sed -n '4p' "$0" | sed 's/^# *//' >&2
  exit 2
}

fail() {
  echo "release-build: $*" >&2
  exit 1
}

allow_draft=false
latest=false
search=()
out=""
tag=""
while [ $# -gt 0 ]; do
  case $1 in
    --allow-draft) allow_draft=true; shift ;;
    --latest) latest=true; shift ;;
    --no-search) search=(--no-search); shift ;;
    --out)
      [ $# -ge 2 ] || usage
      out=$2
      shift 2
      ;;
    -*) usage ;;
    *)
      [ -z "$tag" ] || usage
      tag=$1
      shift
      ;;
  esac
done
[ -n "$tag" ] || usage
if ! [[ $tag =~ ^v[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
  echo "release-build: TAG must be vX.Y.Z" >&2
  exit 2
fi

top=$(git rev-parse --show-toplevel 2> /dev/null) || fail "not inside a git clone"
[ -n "$out" ] || out=$top/site/public
mkdir -p "$out"
out=$(cd "$out" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

gh_() { # gh_ ARGS...: gh's output; stops with gh's first error line
  if ! gh "$@" 2> "$tmp/gh.err"; then
    fail "gh $1 $2 failed: $(head -1 "$tmp/gh.err")"
  fi
}

# The release's state: published, and not a prerelease
state=$(gh_ release view "$tag" --json isDraft,isPrerelease --jq '"\(.isDraft) \(.isPrerelease)"')
if [ "${state% *}" = true ] && ! $allow_draft; then
  fail "$tag is a draft"
fi
if [ "${state#* }" = true ]; then
  fail "$tag is a prerelease"
fi
if [ "$state" != "false false" ] && [ "$state" != "true false" ]; then
  fail "gh release view $tag: unexpected answer '$state'"
fi

# A release event deploys only the latest release: an older one published after a newer one is built by hand
if $latest; then
  newest=$(gh_ release view --json tagName --jq .tagName)
  if [ "$newest" != "$tag" ]; then
    fail "$tag is not the latest release ($newest); run the Pages workflow by hand to deploy it"
  fi
fi

# The release's files
gh_ release download "$tag" -D "$tmp/assets" -p nextbox-installer.nex -p nextbox-installer.nex.sha256 \
  -p nextbox-manual.pdf -p 'nextbox-*-source.tar.gz' -p SUPPORTED.md
archive=$tmp/assets/nextbox-$tag-source.tar.gz
[ -f "$archive" ] || fail "the release $tag has no nextbox-$tag-source.tar.gz"

# The manual: the tag's, and the same as the release's source archive's
git -C "$top" rev-parse -q --verify "refs/tags/$tag^{commit}" > /dev/null || fail "no tag $tag in $top"
mkdir -p "$tmp/src" "$tmp/archived"
docs=(docs/manual docs/logo)
# the header image (docs/images), from the release after v0.6.3 on
if git -C "$top" cat-file -e "$tag:docs/images" 2> /dev/null; then docs+=(docs/images); fi
git -C "$top" archive "$tag" "${docs[@]}" | tar -x -C "$tmp/src" || fail "git archive $tag failed"
tar -xzf "$archive" -C "$tmp/archived" "${docs[@]/#/nextbox-$tag/}" 2> /dev/null ||
  fail "nextbox-$tag-source.tar.gz has no nextbox-$tag/${docs[*]}"
if ! diff -rq "$tmp/src/docs" "$tmp/archived/nextbox-$tag/docs" > "$tmp/diff"; then
  first=$(head -1 "$tmp/diff" | sed -e "s|$tmp/src/||g" -e "s|$tmp/archived/||g")
  fail "the manual at $tag differs from the release's source archive: $first"
fi

bash "$site/build.sh" --src "$tmp/src" --assets "$tmp/assets" --version "$tag" --out "$out" \
  ${search[@]+"${search[@]}"} || fail "the site build failed (above)"

# Every link to the release's files answers (a draft's do not, until it is published)
if ! $allow_draft; then
  urls=$(grep -rhoE --include='*.html' "${releases//./\\.}[^\"' <>]+" "$out" | sort -u) || true
  [ -n "$urls" ] || fail "no link to the release's files in $out"
  while read -r url; do
    if ! curl -sSfIL -o /dev/null "$url" 2> "$tmp/curl.err"; then
      fail "$url does not answer: $(head -1 "$tmp/curl.err")"
    fi
  done <<< "$urls"
fi
echo "release-build: $tag built in $out"
