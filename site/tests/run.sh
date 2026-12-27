#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# The site's build cases: bash site/tests/run.sh [--no-search] SRC ASSETS VERSION
# Each case builds a copy of SRC (docs/manual, docs/logo) with the release files in ASSETS as release VERSION and
# prints "ok <case>" or "FAIL <case>". --no-search skips the search case (it needs npx and the network).
set -u

search=true
if [ "${1-}" = --no-search ]; then
  search=false
  shift
fi
if [ $# -ne 3 ]; then
  echo "usage: run.sh [--no-search] SRC ASSETS VERSION" >&2
  exit 2
fi
here=$(cd "$(dirname "$0")" && pwd)
build="$here/../build.sh"
src=$(cd "$1" && pwd)
assets=$(cd "$2" && pwd)
version=$3
release=https://github.com/okulik/nextbox/releases/download/$version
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

verdict() { # verdict CASE: ok when $why is empty, else FAIL with $why
  if [ -z "$why" ]; then
    result "$1" 0
  else
    result "$1" 1 "$why"
  fi
}

prepare() { # prepare CASE: a fresh copy of SRC in $tmp/CASE/src
  rm -rf "${tmp:?}/$1"
  mkdir -p "$tmp/$1"
  cp -R "$src" "$tmp/$1/src"
}

build_case() { # build_case CASE [build.sh flags]: sets $code; the output in $tmp/CASE/log
  local c=$1
  shift
  code=0
  bash "$build" --src "$tmp/$c/src" --assets "$assets" --version "$version" --no-search --out "$tmp/$c/out" \
    "$@" > "$tmp/$c/log" 2>&1 || code=$?
}

append() { # append CASE CHAPTER TEXT
  printf '\n%s\n' "$3" >> "$tmp/$1/src/docs/manual/$2"
}

expect_failure() { # expect_failure CASE TEXT: exit 1, TEXT in the output
  if [ "$code" -ne 1 ]; then
    result "$1" 1 "exit $code, not 1"
  elif ! grep -qF -- "$2" "$tmp/$1/log"; then
    result "$1" 1 "no '$2' in the output"
  else
    result "$1" 0
  fi
}

# good: the real manual builds; one H1, chapter links with anchors, figures, the key reference's div
prepare good
build_case good
good=$code
out=$tmp/good/out
why=""
if [ "$code" -ne 0 ]; then
  why="exit $code"
elif [ "$(grep -o '<h1' "$out/manual/first-steps/index.html" | wc -l | tr -d ' ')" != 1 ]; then
  why="first-steps: not exactly one <h1"
elif ! grep -Eq 'href="?/manual/synthesis-basics/#' "$out/manual/first-steps/index.html"; then
  why="first-steps: no /manual/synthesis-basics/# link"
elif ! grep -Eq '<figure class="?shot"?>' "$out/manual/sounds/index.html"; then
  why="sounds: no figure class=shot"
elif ! grep -q '<figcaption>' "$out/manual/sounds/index.html"; then
  why="sounds: no figcaption"
elif ! grep -Eq 'class="?keyref' "$out/manual/key-reference/index.html"; then
  why="key-reference: no class=keyref"
elif ! grep -Eq '^anchors: [0-9]+ headings, OK$' "$tmp/good/log"; then
  why="no anchors check"
elif ! grep -Eq '^sitecheck: [0-9]+ pages, [0-9]+ links, OK$' "$tmp/good/log"; then
  why="no sitecheck"
fi
if [ -z "$why" ]; then
  result good 0
else
  cat "$tmp/good/log"
  result good 1 "$why"
fi

part() { # part FILE CLASS: the first <nav> of class CLASS in FILE
  perl -0777 -ne 'print $1 if /(<nav[^>]*class="?\Q'"$2"'\E[" >].*?<\/nav>)/s' "$1"
}

groups_toml() { # the [[params.manual.groups]] tables of hugo.toml, wherever they are in the file
  awk '/^\[\[params\.manual\.groups\]\][ \t]*$/ { g = 1; print; next } /^[ \t]*\[/ { g = 0 } g' "$here/../hugo.toml"
}
groups=$(groups_toml | sed -n 's/^title *= *"\(.*\)".*/\1/p')

# nav (on the good build): the sidebar's labels, the page in view opened to its H2s; previous and next; the H1's ID;
# tables in a table-scroll div; the PDF, the release's, on every page
why=""
nav=$(part "$out/manual/recording/index.html" manual-nav)
n=$(printf '%s' "$nav" | grep -Eo 'href="?#' | wc -l | tr -d ' ')
pager=$(part "$out/manual/first-steps/index.html" pager)
if [ "$good" -ne 0 ]; then
  why="no good build"
elif [ "$n" != 11 ]; then
  why="recording: $n sidebar H2 links, not 11"
elif [ "$(printf '%s' "$nav" | perl -ne 'print "$1\n" while /<p class="?group"?[^>]*>([^<]*)</g')" != "$groups" ]; then
  why="recording: the sidebar's groups are not params.manual.groups' titles in order"
elif ! printf '%s' "$nav" | grep -q '>1 What Nextbox is<'; then
  why="recording: no '1 What Nextbox is' in the sidebar"
elif ! printf '%s' "$nav" | grep -q '>A Synthesis basics<'; then
  why="recording: no 'A Synthesis basics' in the sidebar"
elif ! printf '%s' "$nav" | grep -Eq 'aria-current="?page"?'; then
  why="recording: no aria-current=page in the sidebar"
elif ! printf '%s' "$pager" | grep -Eq 'href="?/manual/installing/"? rel="?prev'; then
  why="first-steps: the pager has no previous /manual/installing/"
elif ! printf '%s' "$pager" | grep -Eq 'href="?/manual/keys/"? rel="?next'; then
  why="first-steps: the pager has no next /manual/keys/"
elif ! part "$out/manual/index.html" pager | grep -Eq 'rel="?next'; then
  why="/manual/: the pager has no next"
elif part "$out/manual/index.html" pager | grep -Eq 'rel="?prev'; then
  why="/manual/: the pager has a previous"
elif part "$out/manual/credits/index.html" pager | grep -Eq 'rel="?next'; then
  why="credits: the pager has a next"
elif ! grep -Eq '<h1 id="?appendix-a-synthesis-basics"?>' "$out/manual/synthesis-basics/index.html"; then
  why="synthesis-basics: the H1 has not GitHub's ID"
elif ! grep -Eq 'class="?keyref"?><div class="?table-scroll"?[^>]*><table>' "$out/manual/key-reference/index.html"; then
  why="key-reference: the table is not in a table-scroll div"
else
  for page in "$out"/manual/index.html "$out"/manual/*/index.html; do
    if ! part "$page" manual-nav | grep -Eq "href=\"?$release/nextbox-manual\\.pdf\"?>PDF<"; then
      why="${page#"$out"}: no link to $release/nextbox-manual.pdf in the sidebar"
      break
    fi
  done
fi
verdict nav

# orphan-chapter: a chapter in no group of params.manual.groups
prepare orphan-chapter
printf -- '---\ntitle: Extra\nweight: 12\n---\n\n# Extra\n\nText.\n' > "$tmp/orphan-chapter/src/docs/manual/12-extra.md"
build_case orphan-chapter
expect_failure orphan-chapter 'manual: extra is not in params.manual.groups'

# group-no-page: a group names a page that does not exist
prepare group-no-page
{ groups_toml
  printf '\n[[params.manual.groups]]\ntitle = "More"\npages = ["no-such-page"]\n'; } > "$tmp/group-no-page/extra.toml"
build_case group-no-page --config "$tmp/group-no-page/extra.toml"
if grep -q 'is not in params.manual.groups' "$tmp/group-no-page/log"; then
  result group-no-page 1 "a page outside the groups too: the case's groups are not the site's"
else
  expect_failure group-no-page 'manual: no-such-page in params.manual.groups names no page'
fi

# a11y (on the good build): the skip link first in every page, its target; the sidebar's groups name their lists;
# a table's scroll box takes the focus and has a name
case_a11y() {
  local why page n m nav title
  why=""
  if [ "$good" -ne 0 ]; then
    why="no good build"
  else
    for page in "$out"/index.html "$out"/download/index.html "$out"/supported/index.html "$out"/manual/index.html \
      "$out"/manual/*/index.html; do
      if ! grep -Eq '<body[^>]*><a class="?skip"? href="?#text"?>Skip to the text</a>' "$page"; then
        why="${page#"$out"}: the skip link is not first in the body"
      elif ! grep -Eq ' id="?text"?[ >]' "$page"; then
        why="${page#"$out"}: no id=text"
      fi
      [ -z "$why" ] || break
    done
  fi
  if [ -z "$why" ]; then
    nav=$(part "$out/manual/keys/index.html" manual-nav)
    n=$(printf '%s\n' "$groups" | grep -c .)
    m=$(printf '%s' "$nav" | perl -ne '
      $n++ while /<p class="?group"? id="?([\w-]+)"?>[^<]*<\/p><ul aria-labelledby="?\1"?>/g;
      END { print $n + 0 }')
    if [ "$m" != "$n" ]; then
      why="keys: $m of $n sidebar groups name their list (id, aria-labelledby)"
    elif ! grep -Eq '<div class="?table-scroll"? tabindex="?0"? role="?region"? aria-label=("[^"]+"|[^ >"]+)>' \
      "$out/manual/playing-live/index.html"; then
      why="playing-live: a table-scroll without tabindex=0, role=region and an aria-label"
    fi
  fi
  verdict a11y
}
case_a11y

# shot-table: in a table of screenshots a row whose cells equal the shots' alt texts above is dropped (the figures
# carry them); every other text row stays
case_shot_table() {
  local why page n m nav title
  prepare shot-table
  append shot-table 03-first-steps.md '| | |
|:--|:--|
| ![Shot one](images/tracks.png) | ![Shot two](images/steps.png) |
| Shot one | Shot two |
| Kept one | Kept two |
| ![Shot three](images/song.png) | ![Shot four](images/punch.png) |
| Shot three | Kept four |'
  build_case shot-table
  page=$tmp/shot-table/out/manual/first-steps/index.html
  if [ "$code" -ne 0 ]; then
    result shot-table 1 "exit $code"
  elif grep -Eq '<td[^>]*>Shot (one|two)</td>' "$page"; then
    result shot-table 1 "first-steps: the caption row is still there"
  elif ! grep -Eq '<td[^>]*>Kept one</td><td[^>]*>Kept two</td>' "$page"; then
    result shot-table 1 "first-steps: the row Kept one, Kept two is lost"
  elif ! grep -Eq '<td[^>]*>Shot three</td><td[^>]*>Kept four</td>' "$page"; then
    result shot-table 1 "first-steps: the row Shot three, Kept four is lost"
  elif grep -Eq '<td[^>]*>HOME with COLOR' "$out/manual/settings/index.html"; then
    result shot-table 1 "settings: chapter 9's caption rows are still there"
  elif [ "$(grep -Eo '<figure class="?shot' "$out/manual/settings/index.html" | wc -l | tr -d ' ')" -lt 4 ]; then
    result shot-table 1 "settings: chapter 9's four colour shots are lost"
  else
    result shot-table 0
  fi
}
case_shot_table

# home (on the good build): the hero's download button, the installer's SHA-256, the four blocks and five shots; the
# download page, its sizes in bytes under 1000 and in kB (SI) above; What is supported; the installer linked to the
# release on / and /download/, and no release file served by the site
case_home() {
  local why page n m nav title shots want
  hash=$(cut -d' ' -f1 "$assets/nextbox-installer.nex.sha256")
  why=""
  if [ "$good" -ne 0 ]; then
    why="no good build"
  elif ! grep -qF "Download $version" "$out/index.html"; then
    why="/: no 'Download $version'"
  elif ! grep -qF "$hash" "$out/index.html"; then
    why="/: no SHA-256 $hash"
  elif shots=$(grep -Eo '<figure class="?shot' "$out/index.html" | wc -l | tr -d ' ') \
    && want=5 && { [ ! -f "$src/docs/images/nextbox-hero.jpg" ] || want=4; } && [ "$shots" != "$want" ]; then
    why="/: $shots figure class=shot, not $want (the four blocks, and TRACKS without the header image)"
  elif [ ! -f "$out/download/index.html" ]; then
    why="no /download/index.html"
  elif ! grep -qF "$hash" "$out/download/index.html"; then
    why="/download/: no SHA-256 $hash"
  elif n=$(wc -c < "$assets/nextbox-installer.nex.sha256" | tr -d ' ') \
    && ! grep -Eq "nextbox-installer\.nex\.sha256</a> <span class=\"?size\"?>$n bytes<" "$out/download/index.html"; then
    why="/download/: the .sha256's size is not '$n bytes'"
  elif grep -Eq '[0-9] KB<' "$out/download/index.html"; then
    why="/download/: a size in KB, not kB"
  elif ! grep -Eq 'class="?button kofi"? href="?https://ko-fi\.com/orestk"?>' "$out/download/index.html" \
    || ! grep -qF 'Support me on Ko-fi</a>' "$out/download/index.html"; then
    why="/download/: no Ko-fi button"
  elif ! grep -Eq 'href="?https://ko-fi\.com/orestk"?>Support on Ko-fi<' "$out/manual/keys/index.html"; then
    why="/manual/keys/: no 'Support on Ko-fi' in the footer"
  elif ! grep -qF 'What this release is tested on' "$out/supported/index.html"; then
    why="/supported/: no 'What this release is tested on'"
  elif ! grep -Eq "href=\"?$release/nextbox-installer\\.nex\"?>" "$out/index.html"; then
    why="/: no link to $release/nextbox-installer.nex"
  elif ! grep -Eq "href=\"?$release/nextbox-installer\\.nex\"?>" "$out/download/index.html"; then
    why="/download/: no link to $release/nextbox-installer.nex"
  elif [ -n "$(find "$out" -name '*.nex' -o -name '*.pdf' -o -name '*.tar.gz')" ]; then
    why="the site serves a release file: $(find "$out" -name '*.nex' -o -name '*.pdf' -o -name '*.tar.gz' | head -1)"
  else
    for title in 'Play live' 'Record' 'Shape sounds' 'Make songs'; do
      if ! grep -Eq "<h2[^>]*>$title</h2>" "$out/index.html"; then
        why="/: no block '$title'"
        break
      fi
    done
  fi
  verdict home
}
case_home

# sizes: a file of 999,500 bytes or more shows in MB, not as 1000 kB; one of 999,499 bytes in kB
case_sizes() {
  local page
  rm -rf "${tmp:?}/sizes"
  mkdir -p "$tmp/sizes/assets"
  cp -R "$src" "$tmp/sizes/src"
  cp "$assets"/* "$tmp/sizes/assets/"
  head -c 999500 /dev/zero > "$tmp/sizes/assets/nextbox-manual.pdf"
  head -c 999499 /dev/zero > "$tmp/sizes/assets/nextbox-$version-source.tar.gz"
  build_case sizes --assets "$tmp/sizes/assets"
  page=$tmp/sizes/out/download/index.html
  if [ "$code" -ne 0 ]; then
    result sizes 1 "exit $code"
  elif ! grep -Eq 'nextbox-manual\.pdf</a> <span class="?size"?>1\.0 MB<' "$page"; then
    result sizes 1 "/download/: the PDF of 999,500 bytes is not '1.0 MB'"
  elif ! grep -Eq "nextbox-$version-source\\.tar\\.gz</a> <span class=\"?size\"?>999 kB<" "$page"; then
    result sizes 1 "/download/: the source of 999,499 bytes is not '999 kB'"
  else
    result sizes 0
  fi
}
case_sizes

# crawl (on the good build): robots.txt lets every page be crawled and names the sitemap at the site's address; the
# sitemap lists the manual's pages; a page has its canonical address and a description from its first words, without
# its heading. A preview's robots.txt lets nothing be crawled, and its pages are noindex.
case_crawl() {
  local why page
  why=""
  page=$out/manual/first-steps/index.html
  if [ "$good" -ne 0 ]; then
    why="no good build"
  elif [ "$(cat "$out/robots.txt" 2>/dev/null)" != "$(printf 'User-agent: *\nAllow: /\n\nSitemap: https://nextbox.nisdom.com/sitemap.xml')" ]; then
    why="robots.txt: not Allow: / with the sitemap"
  elif ! grep -qF '<loc>https://nextbox.nisdom.com/manual/synthesis-basics/</loc>' "$out/sitemap.xml"; then
    why="sitemap.xml: no /manual/synthesis-basics/"
  elif ! grep -Eq '<link rel="?canonical"? href="?https://nextbox.nisdom.com/manual/first-steps/"?>' "$page"; then
    why="first-steps: no canonical link"
  elif ! grep -Eq '<meta name="?description"? content="?This chapter starts Nextbox' "$page"; then
    why="first-steps: the description is not its first words"
  elif grep -q 'noindex' "$page"; then
    why="first-steps: noindex in a release build"
  else
    prepare crawl
    build_case crawl --preview
    if [ "$code" -ne 0 ]; then
      why="--preview: exit $code"
    elif ! grep -qx 'Disallow: /' "$tmp/crawl/out/robots.txt"; then
      why="--preview: robots.txt does not disallow every page"
    elif ! grep -q 'noindex' "$tmp/crawl/out/manual/first-steps/index.html"; then
      why="--preview: first-steps is not noindex"
    fi
  fi
  verdict crawl
}
case_crawl

# hero: the home page shows the header image when the source has docs/images/nextbox-hero.jpg, the logo without it
case_hero() {
  local page
  prepare hero
  mkdir -p "$tmp/hero/src/docs/images"
  cp "$here/../../docs/images/nextbox-hero.jpg" "$tmp/hero/src/docs/images/"
  build_case hero
  page=$tmp/hero/out/index.html
  if [ "$code" -ne 0 ]; then
    result hero 1 "exit $code"
  elif ! grep -Eq '<img[^>]* src="?/images/nextbox-hero\.jpg' "$page"; then
    result hero 1 "/: no header image"
  elif grep -qF '/manual/images/tracks.png' "$page"; then
    result hero 1 "/: the large TRACKS shot is there beside the header image"
  else
    rm -rf "$tmp/hero/src/docs/images"
    build_case hero
    if [ "$code" -ne 0 ]; then
      result hero 1 "without docs/images: exit $code"
    elif grep -qF 'nextbox-hero.jpg' "$tmp/hero/out/index.html"; then
      result hero 1 "without docs/images: / still names the header image"
    elif ! grep -Eq '<img[^>]* src="?/logo/nextbox\.svg' "$tmp/hero/out/index.html"; then
      result hero 1 "without docs/images: / has no logo"
    elif ! grep -qF '/manual/images/tracks.png' "$tmp/hero/out/index.html"; then
      result hero 1 "without docs/images: / has no large TRACKS shot"
    else
      result hero 0
    fi
  fi
}
case_hero

# missing-asset: a release without its PDF stops the build; a preview builds and says so
case_missing_asset() {
  local why page n m nav title
  rm -rf "${tmp:?}/missing-asset"
  mkdir -p "$tmp/missing-asset/assets"
  cp -R "$src" "$tmp/missing-asset/src"
  cp "$assets"/* "$tmp/missing-asset/assets/"
  rm "$tmp/missing-asset/assets/nextbox-manual.pdf"
  build_case missing-asset --assets "$tmp/missing-asset/assets"
  if [ "$code" -ne 1 ]; then
    result missing-asset 1 "exit $code, not 1"
  elif ! grep -qF 'assets: nextbox-manual.pdf missing' "$tmp/missing-asset/log"; then
    result missing-asset 1 "no 'assets: nextbox-manual.pdf missing' in the output"
  else
    build_case missing-asset --assets "$tmp/missing-asset/assets" --preview
    if [ "$code" -ne 0 ]; then
      cat "$tmp/missing-asset/log"
      result missing-asset 1 "--preview: exit $code, not 0"
    elif ! grep -qF 'not in this preview' "$tmp/missing-asset/out/download/index.html"; then
      result missing-asset 1 "--preview: /download/ has no 'not in this preview'"
    else
      result missing-asset 0
    fi
  fi
}
case_missing_asset

# index-link: a link to 00-index.md goes to /manual/
prepare index-link
append index-link 03-first-steps.md '[x](00-index.md#contents)'
build_case index-link
if [ "$code" -ne 0 ]; then
  result index-link 1 "exit $code"
elif ! grep -Eq 'href="?/manual/#contents' "$tmp/index-link/out/manual/first-steps/index.html"; then
  result index-link 1 "first-steps: no /manual/#contents link"
else
  result index-link 0
fi

# bad-anchor: a link to a heading that does not exist
prepare bad-anchor
append bad-anchor 03-first-steps.md '[x](synthesis-basics.md#no-such-heading)'
build_case bad-anchor
expect_failure bad-anchor '/manual/synthesis-basics/#no-such-heading: no anchor'

# bad-chapter: a link to a chapter that does not exist
prepare bad-chapter
append bad-chapter 03-first-steps.md '[x](99-missing.md)'
build_case bad-chapter
expect_failure bad-chapter 'manual link "99-missing.md": no page'

# bad-image: an image that does not exist
prepare bad-image
append bad-image 03-first-steps.md '![x](images/missing.png)'
build_case bad-image
expect_failure bad-image 'images/missing.png'

# blog-link: a link to the blog is refused
prepare blog-link
append blog-link 03-first-steps.md '[x](https://nisdom.com/)'
build_case blog-link
expect_failure blog-link 'https://nisdom.com/: forbidden'

# repo-link: a link to the repo is allowed
prepare repo-link
append repo-link 03-first-steps.md '[x](https://github.com/okulik/nextbox)'
build_case repo-link
if [ "$code" -ne 0 ]; then
  cat "$tmp/repo-link/log"
fi
result repo-link "$code" "exit $code"

# bad-release-link: a link into another release's files
prepare bad-release-link
append bad-release-link 03-first-steps.md \
  '[x](https://github.com/okulik/nextbox/releases/download/v0.0.1/nextbox-installer.nex)'
build_case bad-release-link
expect_failure bad-release-link 'nextbox-installer.nex: not a release file'

# search: a build with the index; Pagefind indexes the 14 manual pages and /supported/ and serves its UI from the site
case_search() {
  local why
  prepare search
  code=0
  bash "$build" --src "$tmp/search/src" --assets "$assets" --version "$version" --out "$tmp/search/out" \
    > "$tmp/search/log" 2>&1 || code=$?
  why=""
  if [ "$code" -ne 0 ]; then
    why="exit $code"
  elif ! grep -q 'Indexed 15 pages' "$tmp/search/log"; then
    why="no 'Indexed 15 pages' in the output"
  elif [ ! -f "$tmp/search/out/pagefind/pagefind-ui.js" ]; then
    why="no pagefind/pagefind-ui.js"
  elif ! grep -q 'pagefind-ui.js' "$tmp/search/out/manual/first-steps/index.html"; then
    why="the top bar does not load pagefind-ui.js"
  fi
  verdict search
}
if $search; then
  case_search
else
  echo "skip search"
fi

exit "$failed"
