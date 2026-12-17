#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Check a built site's internal links, anchors, forbidden texts and links to release files.

sitecheck.py SITE [--base URL] [--forbid TEXT]... [--release-url URL --release-files DIR]
A link into a GitHub release's files (github.com/OWNER/REPO/releases/download/... or .../releases/latest/download/...,
with any scheme, or none, and any case of the host) must be URL followed by the name of a file in DIR."""
import argparse
import os
import re
import sys
from html.parser import HTMLParser
from urllib.parse import unquote, urljoin, urlsplit

REFS = {"a": "href", "link": "href", "img": "src", "script": "src", "source": "src"}
RELEASE_FILES = re.compile(r"/[^/]+/[^/]+/releases/(latest/)?download/", re.I)


def release_file_link(ref):
    """Whether REF points into a GitHub release's files, in whatever spelling."""
    u = urlsplit(ref.strip())
    return (u.scheme.lower() in ("", "http", "https") and u.hostname in ("github.com", "www.github.com")
            and RELEASE_FILES.match(u.path) is not None)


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
    ap.add_argument("--release-url")
    ap.add_argument("--release-files")
    args = ap.parse_args(argv)
    if (args.release_url is None) != (args.release_files is None):
        ap.error("--release-url and --release-files go together")
    release_files = set()
    if args.release_files is not None:
        if not os.path.isdir(args.release_files):
            ap.error("--release-files: %s is no folder" % args.release_files)
        release_files = {f for f in os.listdir(args.release_files)
                         if os.path.isfile(os.path.join(args.release_files, f))}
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
            if release_file_link(ref):
                rest = ref[len(args.release_url):] if args.release_url and ref.startswith(args.release_url) else None
                if rest not in release_files:
                    problems.append("%s: %s: not a release file" % (rel, ref))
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
