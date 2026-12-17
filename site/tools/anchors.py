#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""GitHub's heading IDs, and a check that the site's headings carry them."""
import glob
import os
import re
import sys
from html.parser import HTMLParser


def gh_slug(text, seen):
    """GitHub's heading ID; seen counts repeats across all levels."""
    base = "".join(c for c in text.lower() if c.isalnum() or c in "_- ").replace(" ", "-")
    n = seen.get(base, 0)
    seen[base] = n + 1
    slug = base if n == 0 else "%s-%d" % (base, n)
    while n and slug in seen:
        n += 1
        slug = "%s-%d" % (base, n)
    if n:
        seen[slug] = 1
    return slug


def rendered(text):
    # Handles links, images, backticks and *; not _emph_, inline HTML or entities (no manual heading uses them).
    text = re.sub(r"!?\[([^\]]*)\]\([^)]*\)", r"\1", text)
    text = text.replace("`", "").replace("*", "")
    return text.strip()


def headings(markdown):
    """(level, text as rendered) for each ATX heading outside front matter and fences."""
    lines = markdown.split("\n")
    out = []
    i = 0
    if lines and lines[0].strip() == "---":
        for j in range(1, len(lines)):
            if lines[j].strip() == "---":
                i = j + 1
                break
    fence = None
    for line in lines[i:]:
        m = re.match(r" {0,3}(`{3,}|~{3,})", line)
        if m:
            if fence is None:
                fence = m.group(1)[0]
            elif m.group(1)[0] == fence:
                fence = None
            continue
        if fence:
            continue
        m = re.match(r" {0,3}(#{1,6})[ \t]+(.*?)(?:[ \t]+#+)?[ \t]*$", line)
        if m:
            out.append((len(m.group(1)), rendered(m.group(2))))
    return out


class HeadingIds(HTMLParser):
    def __init__(self):
        super().__init__()
        self.ids = []

    def handle_starttag(self, tag, attrs):
        if re.fullmatch(r"h[2-6]", tag):
            self.ids.append(dict(attrs).get("id"))


def main(argv):
    manual, site = argv[1], argv[2]
    bad = 0
    total = 0
    for path in sorted(glob.glob(os.path.join(manual, "*.md"))):
        name = os.path.splitext(os.path.basename(path))[0]
        if name == "_index":
            page = os.path.join(site, "manual", "index.html")
        else:
            page = os.path.join(site, "manual", name, "index.html")
        # repeats are counted over all levels; only levels 2-6 are compared
        with open(path, encoding="utf-8") as f:
            seen = {}
            slugs = []
            for lvl, t in headings(f.read()):
                s = gh_slug(t, seen)
                if lvl >= 2:
                    slugs.append(s)
        p = HeadingIds()
        if os.path.isfile(page):
            with open(page, encoding="utf-8") as f:
                p.feed(f.read())
        else:
            print("%s: no page %s" % (name, page))
            bad += 1
            continue
        total += len(slugs)
        for k in range(max(len(slugs), len(p.ids))):
            g = slugs[k] if k < len(slugs) else None
            s = p.ids[k] if k < len(p.ids) else None
            if g != s:
                print("%s: GitHub %s, site %s" % (name, g, s))
                bad += 1
    if bad:
        return 1
    print("anchors: %d headings, OK" % total)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
