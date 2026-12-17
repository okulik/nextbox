#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# The site's layout checks in headless Chrome, light and dark: bash site/tests/layout.sh OUT (a built site).
# The product page's blocks keep a gap of 48 px or more; the keyboard's focus ring is at least 3:1 on the paper.
# A jump to a heading and "Skip to the text" leave the target below the sticky top bar (375 and 1280 px).
# Prints "ok <check>" or "FAIL <check>"; exit 1 on a FAIL. CHROME names the browser.
set -u
chrome=${CHROME:-/Applications/Google Chrome.app/Contents/MacOS/Google Chrome}
if [ $# -ne 1 ]; then
  echo "usage: layout.sh OUT" >&2
  exit 2
fi
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
pid=""
trap '[ -z "$pid" ] || { kill "$pid"; wait "$pid"; } 2> /dev/null; rm -rf "$tmp"' EXIT
cp -R "$1" "$tmp/site"
cp "$here/layout.html" "$tmp/site/layout.html"
port=$((20000 + RANDOM % 20000))
python3 -m http.server "$port" --bind 127.0.0.1 -d "$tmp/site" > /dev/null 2>&1 &
pid=$!
sleep 1
failed=0
for scheme in light dark; do
  flag=1
  [ "$scheme" = light ] || flag=0
  result=$("$chrome" --headless=new --disable-gpu --no-first-run --user-data-dir="$tmp/profile" --hide-scrollbars \
    --window-size=1600,1000 --blink-settings=preferredColorScheme=$flag --virtual-time-budget=20000 \
    --dump-dom "http://127.0.0.1:$port/layout.html" 2> /dev/null | grep -E '^(ok|FAIL) ')
  if [ -z "$result" ]; then
    echo "FAIL $scheme: no result from $chrome"
    failed=1
    continue
  fi
  printf '%s\n' "$result" | sed "s/^\([a-zA-Z]*\) /\1 $scheme /"
  if printf '%s\n' "$result" | grep -q '^FAIL'; then
    failed=1
  fi
done
# Search (needs the index): the placeholder, the input's name, no overflow at 320 and 375 px with the drawer open
for scheme in light dark; do
  node "$here/search.mjs" "http://127.0.0.1:$port" "$scheme" || failed=1
done
exit "$failed"
