#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Check a built site's internal links, anchors and forbidden texts."""
import argparse
import os
import sys
from html.parser import HTMLParser
from urllib.parse import unquote, urljoin, urlsplit

REFS = {"a": "href", "link": "href", "img": "src", "script": "src", "source": "src"}


class Page(HTMLParser):
    def __init__(self):
        super().__init__()
        self.refs = []
        self.ids = set()

    def handle_starttag(self, tag, attrs):
        a = dict(attrs)
        if a.get("id"):
            self.ids.add(a["id"])
        if tag == "a" and a.get("name"):
            self.ids.add(a["name"])
        key = REFS.get(tag)
        if key and a.get(key) is not None:
            self.refs.append(a[key])


def main(argv):
    ap = argparse.ArgumentParser()
    ap.add_argument("site")
    ap.add_argument("--base", default="https://nextbox.nisdom.com/")
    ap.add_argument("--forbid", action="append", default=[])
    args = ap.parse_args(argv)
    base = args.base if args.base.endswith("/") else args.base + "/"
    site = args.site

    pages = {}
    for root, _, files in os.walk(site):
        for fn in files:
            if fn.endswith(".html"):
                rel = os.path.relpath(os.path.join(root, fn), site).replace(os.sep, "/")
                p = Page()
                with open(os.path.join(root, fn), encoding="utf-8", errors="replace") as f:
                    p.feed(f.read())
                pages[rel] = p

    problems = []
    nrefs = 0
    for rel in sorted(pages):
        url = base + (rel[:-len("index.html")] if rel.endswith("index.html") else rel)
        for ref in pages[rel].refs:
            nrefs += 1
            if any(t in ref for t in args.forbid):
                problems.append("%s: %s: forbidden" % (rel, ref))
                continue
            u = urlsplit(ref)
            internal = ref.startswith(base) or (not u.scheme and not ref.startswith("//"))
            if not internal:
                continue
            t = urlsplit(urljoin(url, ref))
            path = unquote(t.path)
            if not path.startswith("/"):
                path = "/" + path
            path = path[1:]
            if path == "" or path.endswith("/"):
                path += "index.html"
            if not os.path.isfile(os.path.join(site, path)):
                problems.append("%s: %s: no file" % (rel, ref))
                continue
            frag = unquote(t.fragment)
            if frag and (path not in pages or frag not in pages[path].ids):
                problems.append("%s: %s: no anchor" % (rel, ref))
    for p in problems:
        print(p)
    if problems:
        return 1
    print("sitecheck: %d pages, %d links, OK" % (len(pages), nrefs))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
