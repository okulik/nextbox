#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Build the site for a published release, as the Pages workflow deploys it:
#   site/release-build.sh [--allow-draft] [--latest] [--manual REF] [--no-search] [--out DIR] TAG
# Run inside a clone that has TAG, with gh logged in or GH_TOKEN (and GH_REPO) set. The site's code is this folder's
# (a hand run takes it from the branch checked out); the release's files come from GitHub. TAG's manual, from git
# archive, must equal the copy in the release's source archive. The site's manual (docs/manual, docs/logo and
# docs/images) is TAG's, or with --manual REF that commit's: a docs fix published without a release. REF must
# contain TAG, and its manual is then newer than the release's PDF. The output defaults to the clone's site/public.
# Refused: a TAG that is not vX.Y.Z (exit 2), a draft (unless --allow-draft: the rehearsal before publishing, which
# skips the check that the release's URLs answer), a prerelease, with --latest a release that is not the latest, a
# manual that differs from the source archive's, a REF that is no commit or does not contain TAG, a failed build, a
# release URL that does not answer. Each refusal is one "release-build: ..." line on stderr and exit 1.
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
manual=""
search=()
out=""
tag=""
while [ $# -gt 0 ]; do
  case $1 in
    --allow-draft) allow_draft=true; shift ;;
    --latest) latest=true; shift ;;
    --no-search) search=(--no-search); shift ;;
    --out | --manual)
      [ $# -ge 2 ] || usage
      case $1 in
        --out) out=$2 ;;
        --manual) manual=$2 ;;
      esac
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
if [[ $manual == -* ]]; then
  echo "release-build: --manual REF must not start with -" >&2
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

docs_of() { # docs_of REV: the manual's folders at REV; the header image (docs/images) from the release after v0.6.3 on,
  # the changelog (CHANGELOG.md, the site's What's new) from the release after v0.6.6 on
  docs=(docs/manual docs/logo)
  if git -C "$top" cat-file -e "$1:docs/images" 2> /dev/null; then docs+=(docs/images); fi
  if git -C "$top" cat-file -e "$1:CHANGELOG.md" 2> /dev/null; then docs+=(CHANGELOG.md); fi
}

# The manual and the changelog: the tag's, and the same as the release's source archive's
git -C "$top" rev-parse -q --verify "refs/tags/$tag^{commit}" > /dev/null || fail "no tag $tag in $top"
mkdir -p "$tmp/tagged" "$tmp/archived"
docs_of "$tag"
git -C "$top" archive "$tag" "${docs[@]}" | tar -x -C "$tmp/tagged" || fail "git archive $tag failed"
tar -xzf "$archive" -C "$tmp/archived" "${docs[@]/#/nextbox-$tag/}" 2> /dev/null ||
  fail "nextbox-$tag-source.tar.gz has no nextbox-$tag/${docs[*]}"
if ! diff -rq "$tmp/tagged" "$tmp/archived/nextbox-$tag" > "$tmp/diff"; then
  first=$(head -1 "$tmp/diff" | sed -e "s|$tmp/tagged/||g" -e "s|$tmp/archived/||g")
  fail "the manual at $tag differs from the release's source archive: $first"
fi

# The site's manual: the tag's, or with --manual that commit's, which must contain the tag (a branch name may be
# only a remote one, as in a fresh clone)
src=$tmp/tagged
from=""
if [ -n "$manual" ]; then
  rev=$(git -C "$top" rev-parse -q --verify "$manual^{commit}" 2> /dev/null ||
    git -C "$top" rev-parse -q --verify "origin/$manual^{commit}" 2> /dev/null) ||
    fail "--manual $manual is no commit in $top"
  git -C "$top" merge-base --is-ancestor "$tag" "$rev" || fail "--manual $manual does not contain $tag"
  src=$tmp/src
  mkdir -p "$src"
  docs_of "$rev"
  git -C "$top" archive "$rev" "${docs[@]}" | tar -x -C "$src" || fail "git archive $manual failed"
  from=", the manual from $manual (${rev:0:7})"
fi

bash "$site/build.sh" --src "$src" --assets "$tmp/assets" --version "$tag" --out "$out" \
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
echo "release-build: $tag built in $out$from"
