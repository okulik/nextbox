# SPDX-License-Identifier: MIT
"""Check that the relative links and images of Markdown files resolve.

Usage: python3 tools/lint/linkcheck.py FILE...
Each inline link [text](target) and image ![alt](target) is looked up from the folder of its file (a #fragment is
cut off first). Prints path:line: target for each one that names no file or folder and exits 1; else exits 0.
Links with a scheme (https:, mailto:) and links to a fragment of the same file (#x) are skipped, as are fenced
code blocks and inline code. This script names no project.
"""
import os
import re
import sys
import urllib.parse

# [text](target "title") or [text](<target with spaces> 'title'); one level of brackets inside the text.
_LINK = re.compile(r"\]\(\s*(<[^>]*>|[^\s)]*)")
_CODE = re.compile(r"`+[^`]*`+")
_FENCE = re.compile(r"^\s*(```|~~~)")
_SCHEME = re.compile(r"^[A-Za-z][A-Za-z0-9+.-]*:")


def links(text: str) -> list:
    """The (line, path) of each link and image in the text that names a file: no fenced code, no inline code, no
    scheme, no same-file fragment; the path has no #fragment or ?query."""
    found = []
    fence = False
    for n, line in enumerate(text.splitlines(), 1):
        if _FENCE.match(line):
            fence = not fence
            continue
        if fence:
            continue
        for m in _LINK.finditer(_CODE.sub("", line)):
            target = m.group(1)
            if target.startswith("<"):
                target = target[1:-1]
            target = re.split(r"[#?]", target, maxsplit=1)[0]
            if target and not _SCHEME.match(target):
                found.append((n, target))
    return found


def main(argv) -> int:
    if not argv or argv[0] in ("-h", "--help"):
        print(__doc__)
        return 2
    rc = 0
    for path in argv:
        try:
            with open(path, encoding="utf-8") as f:
                text = f.read()
        except OSError as e:
            print("%s:1: %s" % (path, e))
            rc = 1
            continue
        base = os.path.dirname(path)
        for n, target in links(text):
            if not os.path.exists(os.path.join(base, urllib.parse.unquote(target))):
                print("%s:%d: %s" % (path, n, target))
                rc = 1
    return rc


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
