#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The changelog (CHANGELOG.md): a title, then one `## ` section per release, newest first, headed
`vX.Y.Z (YYYY-MM-DD)`, with an `## Unreleased` section on top while changes wait for a release.

  changelog.py check FILE VERSION   exits 1 unless VERSION is the newest release section, dated and not empty, with
                                    nothing left under Unreleased (make release, with RELEASE_TAG)
  changelog.py notes FILE VERSION   prints the body of VERSION's section (the release's notes)
  changelog.py released FILE        prints the changelog without its Unreleased section (the site's page)
"""
import re
import sys

UNRELEASED = "Unreleased"
VERSION_HEAD = re.compile(r"^(v\d+\.\d+\.\d+)(?: \((\d{4}-\d{2}-\d{2})\))?$")


def sections(text):
    """The `## ` sections in order: (heading, body), the body without the blank lines around it, plus a newline"""
    out = []
    for part in re.split(r"(?m)^## ", text)[1:]:
        head, _, body = part.partition("\n")
        body = body.strip("\n")
        out.append((head.strip(), body + "\n" if body else ""))
    return out


def version_of(head):
    m = VERSION_HEAD.match(head)
    return m.group(1) if m else None


def notes(text, version):
    for head, body in sections(text):
        if version_of(head) == version:
            return body
    return None


def check(text, version):
    """None when VERSION is ready to release, else what is wrong"""
    s = [(h, b) for h, b in sections(text) if not (h == UNRELEASED and not b)]
    if not s:
        return "no section for %s" % version
    head, body = s[0]
    if head == UNRELEASED:
        return "the changes under Unreleased need the heading ## %s (YYYY-MM-DD)" % version
    m = VERSION_HEAD.match(head)
    if not m or m.group(1) != version:
        return "the newest section is ## %s, not ## %s (YYYY-MM-DD)" % (head, version)
    if not m.group(2):
        return "## %s has no date: ## %s (YYYY-MM-DD)" % (head, version)
    if not body:
        return "## %s is empty" % head
    return None


def released(text):
    """The text without the Unreleased section"""
    return re.sub(r"(?ms)^## %s\n.*?(?=^## |\Z)" % UNRELEASED, "", text)


def main(argv):
    if len(argv) < 2 or argv[0] not in ("check", "notes", "released") or len(argv) != (2 if argv[0] == "released" else 3):
        sys.stderr.write(__doc__)
        return 2
    with open(argv[1], encoding="utf-8") as f:
        text = f.read()
    if argv[0] == "released":
        sys.stdout.write(released(text))
        return 0
    if argv[0] == "notes":
        body = notes(text, argv[2])
        if body is None:
            sys.stderr.write("changelog: %s has no section %s\n" % (argv[1], argv[2]))
            return 1
        sys.stdout.write(body)
        return 0
    problem = check(text, argv[2])
    if problem:
        sys.stderr.write("changelog: %s: %s\n" % (argv[1], problem))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
