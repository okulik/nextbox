#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Copy a release's manual and files into the site's fetched/ folder.

The manual goes into content/ and static/, which the site mounts; the release's files into release/, which it does
not: the site reads their sizes and the SHA-256 there and links them to the release on GitHub."""
import argparse
import glob
import hashlib
import os
import re
import shutil
import sys

DOWNLOADS = ["nextbox-installer.nex", "nextbox-installer.nex.sha256",
             "nextbox-manual.pdf", "SUPPORTED.md"]
SUPPORTED_HEAD = b'---\ntitle: "What is supported"\nurl: /supported/\n---\n'
WHATS_NEW_HEAD = b'---\ntitle: "What\'s new"\nurl: /whats-new/\n---\n'


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        h.update(f.read())
    return h.hexdigest()


def copy(src, dst):
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    shutil.copyfile(src, dst)


def whats_new(text, version, preview):
    """The changelog (CHANGELOG.md, platform/tools/changelog.py) as the site shows it: its title and intro, then the
    release's own section and the older ones, so Unreleased and any newer section stay off the site; all of it in
    a preview. None when the changelog has no section for the version."""
    if preview:
        return text
    mine = re.search(rb"(?m)^## %s \(" % re.escape(version.encode()), text)
    if not mine:
        return None
    first = re.search(rb"(?m)^## ", text)
    return text[:first.start()] + text[mine.start():]


def fetch(src, assets, version, preview, out):
    problems = []
    if os.path.isdir(out):
        shutil.rmtree(out)
    os.makedirs(out)

    manual = os.path.join(src, "docs", "manual")
    seen = {}
    for path in sorted(glob.glob(os.path.join(manual, "*.md"))):
        base = os.path.basename(path)
        name = "_index.md" if base == "00-index.md" else re.sub(r"^\d\d-", "", base)
        if name in seen:
            problems.append("manual: %s twice" % name)
            continue
        seen[name] = path
        copy(path, os.path.join(out, "content", "manual", name))
    images = glob.glob(os.path.join(manual, "images", "*.png")) + glob.glob(os.path.join(manual, "images", "*.svg"))
    for path in sorted(images):
        copy(path, os.path.join(out, "static", "manual", "images", os.path.basename(path)))
    logo = os.path.join(src, "docs", "logo", "nextbox.svg")
    if os.path.isfile(logo):
        copy(logo, os.path.join(out, "static", "logo", "nextbox.svg"))
    else:
        problems.append("manual: docs/logo/nextbox.svg missing")
    hero = os.path.join(src, "docs", "images", "nextbox-hero.jpg")
    if os.path.isfile(hero):  # the header image; a release from before it has none
        copy(hero, os.path.join(out, "static", "images", "nextbox-hero.jpg"))

    dl = os.path.join(out, "release")
    os.makedirs(dl)
    for name in DOWNLOADS:
        path = os.path.join(assets, name)
        if os.path.isfile(path):
            copy(path, os.path.join(dl, name))
        elif not preview:
            problems.append("assets: %s missing" % name)

    archives = sorted(glob.glob(os.path.join(assets, "nextbox-*-source.tar.gz")))
    if len(archives) == 1:
        name = os.path.basename(archives[0])
        want = "nextbox-%s-source.tar.gz" % version
        if name != want and not preview:
            problems.append("assets: %s should be %s" % (name, want))
        else:
            copy(archives[0], os.path.join(dl, name))
    elif len(archives) == 0 and preview:
        pass
    else:
        problems.append("assets: %d source archives" % len(archives))

    nex = os.path.join(assets, "nextbox-installer.nex")
    sha = os.path.join(assets, "nextbox-installer.nex.sha256")
    if os.path.isfile(nex) and os.path.isfile(sha):
        with open(sha, encoding="utf-8", errors="replace") as f:
            fields = f.read().split()
        if not fields or fields[0].lower() != sha256(nex):
            problems.append("nextbox-installer.nex: SHA-256 does not match")

    changelog = os.path.join(src, "CHANGELOG.md")
    if os.path.isfile(changelog):  # a release from before it has none, and an older tag no section for itself
        with open(changelog, "rb") as f:
            page = whats_new(f.read(), version, preview)
        if page is not None:
            os.makedirs(os.path.join(out, "content"), exist_ok=True)
            with open(os.path.join(out, "content", "whats-new.md"), "wb") as f:
                f.write(WHATS_NEW_HEAD + page)

    supported = os.path.join(assets, "SUPPORTED.md")
    if os.path.isfile(supported):
        with open(supported, "rb") as f:
            body = f.read()
        page = os.path.join(out, "content", "supported.md")
        os.makedirs(os.path.dirname(page), exist_ok=True)
        with open(page, "wb") as f:
            f.write(SUPPORTED_HEAD + body)
    return problems


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--src", required=True)
    ap.add_argument("--assets", required=True)
    ap.add_argument("--version", required=True)
    ap.add_argument("--preview", action="store_true")
    ap.add_argument("--out", default=os.path.join(here, "..", "fetched"))
    a = ap.parse_args()
    problems = fetch(a.src, a.assets, a.version, a.preview, os.path.normpath(a.out))
    for p in problems:
        print(p, file=sys.stderr)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
