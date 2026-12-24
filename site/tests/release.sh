#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# The release build's cases: bash site/tests/release.sh
# A temp git repo holds this tree's docs/manual and docs/logo in a commit tagged v9.9.9, with a stand-in release
# made from it (fake-release.sh), and a commit after the tag that changes a chapter. Stub gh and curl come first on
# PATH and answer as STUB_DRAFT, STUB_PRE (true or false), STUB_LATEST (the latest release's tag), STUB_ASSETS (the
# release's files) and STUB_CURL_FAIL (1: every URL fails) say; both log their calls. Each case runs
# site/release-build.sh --no-search inside the temp repo with the site of this tree, and prints "ok <case>" or
# "FAIL <case>".
set -u

if [ $# -ne 0 ]; then
  echo "usage: release.sh" >&2
  exit 2
fi
here=$(cd "$(dirname "$0")" && pwd)
top=$(cd "$here/../.." && pwd)
rb=$here/../release-build.sh
tag=v9.9.9
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
failed=0

result() { # result CASE STATUS [WHY]
  if [ "$2" -eq 0 ]; then
    echo "ok $1"
  else
    echo "FAIL $1${3:+: $3}"
    failed=1
  fi
}

# The clone: the manual in a commit tagged TAG (a marker sentence in chapter 03), then a commit on top that adds
# another, so HEAD is ahead of the tag as main is on a hand run
repo=$tmp/repo
tag_marker="Tagmarker7f3a is in the tag."
head_marker="Headmarker9c1e is only after the tag."
mkdir -p "$repo/docs"
cp -R "$top/docs/manual" "$top/docs/logo" "$top/docs/images" "$repo/docs/"
chapter=$(cd "$repo" && find docs/manual -name '03-*.md' | head -1)
printf '\n%s\n' "$tag_marker" >> "$repo/$chapter"
log_marker="Logmarker4d2b is in the section of the release."
soon_marker="Soonmarker8e51 is only under Unreleased."
printf "# What's new\n\n## Unreleased\n\n- %s\n\n## %s (2026-01-02)\n\n- %s\n" "$soon_marker" "$tag" "$log_marker" \
  > "$repo/CHANGELOG.md"
commit() { # commit MESSAGE
  git -C "$repo" add docs CHANGELOG.md
  git -C "$repo" -c user.name=test -c user.email=test@example.invalid -c commit.gpgsign=false commit -qm "$1"
}
git -C "$repo" init -q
commit release
git -C "$repo" tag "$tag"

# The release, and one whose source archive has a chapter changed; both from the tag's tree
bash "$here/fake-release.sh" "$tmp/release" "$tag" "$repo"
cp -R "$repo" "$tmp/changed"
printf '\nA sentence the tag does not have.\n' >> "$tmp/changed/$chapter"
bash "$here/fake-release.sh" "$tmp/release-differs" "$tag" "$tmp/changed"
cp -R "$repo" "$tmp/changed-log"
printf -- '- A change the tag does not list.\n' >> "$tmp/changed-log/CHANGELOG.md"
bash "$here/fake-release.sh" "$tmp/release-log-differs" "$tag" "$tmp/changed-log"

printf '\n%s\n' "$head_marker" >> "$repo/$chapter"
commit "after the release"

mkdir -p "$tmp/bin"
cat > "$tmp/bin/gh" << 'EOF'
#!/usr/bin/env bash
# The stand-in gh: release view (one tag's state, or the latest tag) and release download from STUB_ASSETS
echo "gh $*" >> "$STUB_LOG"
if [ "$1 $2" = "release view" ] && [ "$3" = --json ]; then
  echo "${STUB_LATEST:-v9.9.9}"
elif [ "$1 $2" = "release view" ]; then
  if [ "$3" != v9.9.9 ]; then
    echo "release not found" >&2
    exit 1
  fi
  echo "${STUB_DRAFT:-false} ${STUB_PRE:-false}"
elif [ "$1 $2" = "release download" ]; then
  shift 3
  dir=.
  patterns=()
  while [ $# -gt 0 ]; do
    case $1 in
      -D) dir=$2; shift 2 ;;
      -p) patterns+=("$2"); shift 2 ;;
      *) echo "gh stub: $1?" >&2; exit 1 ;;
    esac
  done
  mkdir -p "$dir"
  for f in "$STUB_ASSETS"/*; do
    for p in "${patterns[@]}"; do
      # shellcheck disable=SC2254
      case ${f##*/} in $p) cp "$f" "$dir/" ;; esac
    done
  done
else
  echo "gh stub: $*?" >&2
  exit 1
fi
EOF
cat > "$tmp/bin/curl" << 'EOF'
#!/usr/bin/env bash
echo "curl $*" >> "$STUB_LOG"
if [ "${STUB_CURL_FAIL:-}" = 1 ]; then
  echo "curl: (22) The requested URL returned error: 404" >&2
  exit 22
fi
EOF
mkdir -p "$tmp/hugo-bin"
cat > "$tmp/hugo-bin/hugo" << 'EOF'
#!/usr/bin/env bash
echo "hugo v0.171.0 stand-in"
EOF
chmod +x "$tmp/bin/gh" "$tmp/bin/curl" "$tmp/hugo-bin/hugo"

run() { # run CASE [VAR=VALUE]... -- [release-build.sh args]: sets $code; the output in $tmp/CASE.log
  local c=$1
  shift
  local vars=()
  while [ "$1" != -- ]; do
    vars+=("$1")
    shift
  done
  shift
  rm -rf "${repo:?}/site"
  : > "$tmp/$c.stub"
  code=0
  (cd "$repo" && env PATH="$tmp/bin:$PATH" STUB_LOG="$tmp/$c.stub" STUB_ASSETS="$tmp/release" ${vars[@]+"${vars[@]}"} \
    bash "$rb" --no-search "$@") > "$tmp/$c.log" 2>&1 || code=$?
}

refused() { # refused CASE CODE TEXT: sets $why unless exit CODE and TEXT in a release-build: line
  why=""
  if [ "$code" -ne "$2" ]; then
    why="exit $code, not $2"
  elif ! grep -F -- "$3" "$tmp/$1.log" | grep -q '^release-build: '; then
    why="no 'release-build: ...$3' in the output"
  fi
}

verdict() { # verdict CASE: ok when $why is empty, else the log and FAIL with $why
  if [ -z "$why" ]; then
    result "$1" 0
  else
    cat "$tmp/$1.log"
    result "$1" 1 "$why"
  fi
}

url=https://github.com/okulik/nextbox/releases/download/$tag/nextbox-installer.nex

# good: the hand rebuild's shape: the site from this tree, the output outside the clone, HEAD ahead of the tag; the
# manual is the tag's; every release link is asked
run good -- --out "$tmp/good-out" "$tag"
why=""
if [ "$code" -ne 0 ]; then
  why="exit $code"
elif ! grep -rqF "$tag_marker" "$tmp/good-out"; then
  why="the tag's text '$tag_marker' is not in the site"
elif grep -rqF "$head_marker" "$tmp/good-out"; then
  why="the text after the tag '$head_marker' is in the site: not the tag's manual"
elif ! grep -qF "Download $tag" "$tmp/good-out/index.html"; then
  why="/: no 'Download $tag'"
elif ! grep -qF "$log_marker" "$tmp/good-out/whats-new/index.html"; then
  why="/whats-new/: no '$log_marker' from the tag's changelog"
elif grep -rqF "$soon_marker" "$tmp/good-out"; then
  why="the Unreleased entry '$soon_marker' is on the site"
elif ! grep -qxF "curl -sSfIL -o /dev/null $url" "$tmp/good.stub"; then
  why="no curl for $url"
elif [ -e "$repo/site" ]; then
  why="an output in the clone despite --out"
fi
verdict good

# draft: refused; with --allow-draft built into the clone's site/public, and no URL asked
run draft STUB_DRAFT=true -- "$tag"
refused draft 1 "$tag is a draft"
if [ -z "$why" ]; then
  run draft STUB_DRAFT=true -- --allow-draft "$tag"
  if [ "$code" -ne 0 ]; then
    why="--allow-draft: exit $code"
  elif [ ! -f "$repo/site/public/index.html" ]; then
    why="--allow-draft: no site/public/index.html in the clone"
  elif grep -q '^curl ' "$tmp/draft.stub"; then
    why="--allow-draft: curl was called"
  fi
fi
verdict draft

# prerelease: refused
run prerelease STUB_PRE=true -- "$tag"
refused prerelease 1 "$tag is a prerelease"
verdict prerelease

# not-latest: a release event for an older release is refused; the latest builds
run not-latest STUB_LATEST=v9.9.10 -- --latest "$tag"
refused not-latest 1 "$tag is not the latest release (v9.9.10)"
if [ -z "$why" ]; then
  run not-latest STUB_LATEST="$tag" -- --latest --out "$tmp/latest-out" "$tag"
  [ "$code" -eq 0 ] || why="--latest, $tag the latest: exit $code"
fi
verdict not-latest

# bad-tag: not vX.Y.Z, and gh is not asked
run bad-tag -- 9.9.9
refused bad-tag 2 "TAG must be vX.Y.Z"
if [ -z "$why" ] && [ -s "$tmp/bad-tag.stub" ]; then
  why="gh or curl was called"
fi
verdict bad-tag

# manual-differs: the release's source archive is not the tag's manual
run manual-differs STUB_ASSETS="$tmp/release-differs" -- --out "$tmp/differs-out" "$tag"
refused manual-differs 1 "the manual at $tag differs from the release's source archive"
verdict manual-differs

# changelog-differs: the release's source archive is not the tag's changelog
run changelog-differs STUB_ASSETS="$tmp/release-log-differs" -- --out "$tmp/log-differs-out" "$tag"
refused changelog-differs 1 "differs from the release's source archive: Files CHANGELOG.md"
verdict changelog-differs

# dead-link: a release link that does not answer
run dead-link STUB_CURL_FAIL=1 -- --out "$tmp/dead-out" "$tag"
refused dead-link 1 "$url does not answer"
verdict dead-link

# manual-ref: --manual HEAD takes the manual after the tag (both markers), and says so on its last line
run manual-ref -- --manual HEAD --out "$tmp/manual-out" "$tag"
why=""
if [ "$code" -ne 0 ]; then
  why="exit $code"
elif ! grep -rqF "$head_marker" "$tmp/manual-out"; then
  why="the text after the tag '$head_marker' is not in the site"
elif ! grep -rqF "$tag_marker" "$tmp/manual-out"; then
  why="the tag's text '$tag_marker' is not in the site"
elif ! tail -1 "$tmp/manual-ref.log" | grep -qF "the manual from HEAD"; then
  why="no 'the manual from HEAD' on the last line"
fi
verdict manual-ref

# manual-ref-unknown: a REF that is no commit; one that starts with - is bad usage
run manual-ref-unknown -- --manual nosuchref --out "$tmp/unknown-out" "$tag"
refused manual-ref-unknown 1 "--manual nosuchref is no commit"
if [ -z "$why" ]; then
  run manual-ref-unknown -- --manual --upload-pack=x --out "$tmp/unknown-out" "$tag"
  refused manual-ref-unknown 2 "--manual REF must not start with -"
fi
verdict manual-ref-unknown

# manual-ref-not-after: a commit that does not contain the tag (one with the same tree and no parent)
orphan=$(git -C "$repo" -c user.name=test -c user.email=test@example.invalid commit-tree "HEAD^{tree}" -m orphan)
run manual-ref-not-after -- --manual "$orphan" --out "$tmp/not-after-out" "$tag"
refused manual-ref-not-after 1 "--manual $orphan does not contain $tag"
verdict manual-ref-not-after

# manual-ref-differs: with --manual the tag's manual is still checked against the release's source archive
run manual-ref-differs STUB_ASSETS="$tmp/release-differs" -- --manual HEAD --out "$tmp/ref-differs-out" "$tag"
refused manual-ref-differs 1 "the manual at $tag differs from the release's source archive"
verdict manual-ref-differs

# hugo-version: under CI=true another Hugo stops the build, naming both versions
code=0
CI=true PATH="$tmp/hugo-bin:$PATH" bash "$here/../build.sh" --src "$repo" --assets "$tmp/release" --version "$tag" \
  --no-search --out "$tmp/hugo-out" > "$tmp/hugo-version.log" 2>&1 || code=$?
why=""
if [ "$code" -ne 1 ]; then
  why="exit $code, not 1"
elif ! grep -q '^build: hugo v0\.171\.0.*v0\.172\.3' "$tmp/hugo-version.log"; then
  why="no 'build: hugo v0.171.0 ... v0.172.3' line"
fi
verdict hugo-version

exit "$failed"
