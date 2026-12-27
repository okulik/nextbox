#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Tell search engines which pages of the site changed, by IndexNow (Bing, Yandex, Seznam, Naver and the others that
share its submissions; not Google, which reads the sitemap).

indexnow.py changed SITE --base URL
    prints the address of each page of SITE/sitemap.xml whose built file (SITE/<path>/index.html) is not what the
    live site at URL serves now: a new page, a changed one, or every page when the live site cannot be read. Run it
    on the build, before the deploy replaces the live site.
indexnow.py live --base URL
    prints the address of each page of the live site's sitemap (URL/sitemap.xml): with submit, every page, once
    (make site-indexnow), since a deploy submits only what it changes.
indexnow.py submit KEYFILE --base URL [ADDRESS]...
    submits the addresses (none: nothing to do) to api.indexnow.org with the key in KEYFILE, which the site serves at
    URL/indexnow.txt (site/static/indexnow.txt), where IndexNow reads it to check that the submission is the site's.
    Exits 1 when IndexNow refuses them.

Python stdlib only.
"""
import json
import os
import sys
import urllib.error
import urllib.request
import xml.etree.ElementTree as ET
from urllib.parse import urlsplit

ENDPOINT = "https://api.indexnow.org/indexnow"
KEY_PATH = "indexnow.txt"
SITEMAP_NS = "{http://www.sitemaps.org/schemas/sitemap/0.9}"
AGENT = "nextbox-site-indexnow"


def fetch(url):
    """The bytes URL serves, or None when it serves none (an error, a missing page, no network)"""
    req = urllib.request.Request(url, headers={"User-Agent": AGENT})
    try:
        with urllib.request.urlopen(req, timeout=20) as r:
            return r.read()
    except (urllib.error.URLError, OSError, ValueError):
        return None


def addresses(root, base):
    """The addresses of a sitemap (its parsed root), in its order; an address off base is an error"""
    out = []
    for loc in root.iter(SITEMAP_NS + "loc"):
        url = loc.text.strip()
        if not url.startswith(base):
            raise ValueError("sitemap: %s is not under %s" % (url, base))
        out.append(url)
    return out


def live(base, get=fetch):
    data = get(base + "sitemap.xml")
    if data is None:
        raise OSError("%ssitemap.xml: not served" % base)
    return addresses(ET.fromstring(data), base)


def pages(site, base):
    """(address, built file) of each page of the sitemap, in its order"""
    out = []
    for url in addresses(ET.parse(os.path.join(site, "sitemap.xml")).getroot(), base):
        rel = url[len(base):]
        path = os.path.join(site, rel, "index.html") if rel == "" or rel.endswith("/") else os.path.join(site, rel)
        out.append((url, path))
    return out


def changed(site, base, get=fetch):
    out = []
    for url, path in pages(site, base):
        with open(path, "rb") as f:
            built = f.read()
        if get(url) != built:
            out.append(url)
    return out


def post(body):
    """(HTTP status, reason) of IndexNow's answer to BODY"""
    req = urllib.request.Request(ENDPOINT, data=json.dumps(body).encode(), method="POST",
                                 headers={"Content-Type": "application/json; charset=utf-8", "User-Agent": AGENT})
    try:
        with urllib.request.urlopen(req, timeout=30) as r:
            return r.status, r.reason
    except urllib.error.HTTPError as e:
        return e.code, e.reason
    except (urllib.error.URLError, OSError) as e:
        return 0, str(e)


def submit(key, base, urls, send=post):
    """0 when IndexNow takes URLS (200 or 202) or there are none, else 1; says what happened"""
    if not urls:
        print("indexnow: no page changed, nothing to submit")
        return 0
    body = {"host": urlsplit(base).hostname, "key": key, "keyLocation": base + KEY_PATH, "urlList": urls}
    status, reason = send(body)
    if status in (200, 202):
        print("indexnow: %d page%s submitted (%d %s)" % (len(urls), "" if len(urls) == 1 else "s", status, reason))
        for u in urls:
            print("  " + u)
        return 0
    print("indexnow: refused, %s %s" % (status or "no answer", reason), file=sys.stderr)
    return 1


def main(argv):
    if len(argv) == 3 and argv[0] == "live" and argv[1] == "--base":
        for url in live(argv[2] if argv[2].endswith("/") else argv[2] + "/"):
            print(url)
        return 0
    if len(argv) >= 4 and argv[0] in ("changed", "submit") and argv[2] == "--base":
        base = argv[3] if argv[3].endswith("/") else argv[3] + "/"
        if argv[0] == "changed" and len(argv) == 4:
            for url in changed(argv[1], base):
                print(url)
            return 0
        if argv[0] == "submit":
            with open(argv[1]) as f:
                key = f.read().strip()
            return submit(key, base, argv[4:])
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
