#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Checks a host copy of main.c's functions against main.c.

  maincopy.py MAIN COPY

The copy (tools/shots/shot_draw.c) names what it copies in its comments, one directive a line:

  * maincopy: NAME NAME ...          the definitions copied as main.c has them (a function, or a table as SCREEN_KL)
  * maincopy: COPYNAME=main:for      the body of COPYNAME is the body of the for (;;) loop of main.c's main
  * maincopy-not: NAME NAME ...      main.c's functions that are not copied
  * maincopy-main NAME: TEXT         TEXT is in main.c's NAME and not in the copy (an intended difference)
  * maincopy-copy NAME: TEXT         TEXT is in the copy's NAME and not in main.c's

Each definition is compared with its comments, preprocessor lines and white space removed, once each listed TEXT is
taken out of its side (once; a TEXT that is not there fails too, so the list stays true). Every function main.c
defines must be named, copied or not: a new one fails until the copy is looked at. Exit 1 with a line for each
difference."""
import re
import sys


def strip(text):
    """The text with its comments and preprocessor lines gone, strings and characters kept"""
    out, i, n = [], 0, len(text)
    while i < n:
        c = text[i]
        if text.startswith("/*", i):
            j = text.find("*/", i + 2)
            i = n if j < 0 else j + 2
            out.append(" ")
        elif text.startswith("//", i):
            j = text.find("\n", i)
            i = n if j < 0 else j
        elif c in "\"'":
            j = i + 1
            while j < n and text[j] != c:
                j += 2 if text[j] == "\\" else 1
            out.append(text[i:j + 1])
            i = j + 1
        else:
            out.append(c)
            i += 1
    return "\n".join(line for line in "".join(out).split("\n") if not line.lstrip().startswith("#"))


def squeeze(text):
    return re.sub(r"\s+", "", text)


def close(text, i):
    """The index after the brace block that opens at text[i]"""
    depth = 0
    while i < len(text):
        c = text[i]
        if c in "\"'":
            j = i + 1
            while j < len(text) and text[j] != c:
                j += 2 if text[j] == "\\" else 1
            i = j
        elif c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return i + 1
        i += 1
    raise ValueError("a brace is not closed")


def definitions(text):
    """name -> (kind, the definition): the top-level brace blocks of stripped text, functions and initialised tables"""
    defs, start, i = {}, 0, 0
    while i < len(text):
        c = text[i]
        if c in ";}":
            start = i + 1
        elif c == "{":
            end = close(text, i)
            head = text[start:i]
            if "=" in head:
                name = re.findall(r"(\w+)\s*(?:\[[^\]]*\]\s*)*=", head)
                kind = "table"
                if end < len(text) and text[end:].lstrip().startswith(";"):
                    end = text.index(";", end) + 1
            else:
                name = re.findall(r"(\w+)\s*\(", head)
                kind = "function"
            if name:
                defs[name[0] if kind == "function" else name[-1]] = (kind, text[start:end].strip())
            start = i = end
            continue
        i += 1
    return defs


def body(definition):
    return definition[definition.index("{") + 1:definition.rindex("}")]


def loop_body(definition):
    s = squeeze(definition)
    at = s.find("for(;;){")
    if at < 0:
        raise ValueError("no for (;;) loop")
    at += len("for(;;)")
    return s[at + 1:close(s, at) - 1]


def directives(raw):
    copied, pairs, nots, diffs = [], {}, set(), {}
    for m in re.finditer(r"^\s*\*\s*maincopy(-main|-copy|-not)?(?: (\w+))?: (.*)$", raw, re.M):
        kind, name, rest = m.group(1), m.group(2), m.group(3).strip()
        if rest.endswith("*/"):           # the last line of the comment
            rest = rest[:-2].strip()
        if kind == "-not":
            nots.update(rest.split())
        elif kind:
            diffs.setdefault((kind[1:], name), []).append(rest)
        else:
            for w in rest.split():
                if "=" in w:
                    cname, src = w.split("=", 1)
                    pairs[cname] = src
                else:
                    copied.append(w)
    return copied, pairs, nots, diffs


def take_out(s, snippets, side, name, errors):
    for t in snippets:
        q = squeeze(t)
        if q not in s:
            errors.append(f"{name}: the listed difference is not in {side}: {t}")
        else:
            s = s.replace(q, "", 1)
    return s


def first_difference(a, b):
    i = 0
    while i < min(len(a), len(b)) and a[i] == b[i]:
        i += 1
    return f"main.c ...{a[max(0, i - 30):i + 40]}... the copy ...{b[max(0, i - 30):i + 40]}..."


def check(main_raw, copy_raw):
    errors = []
    mdefs, cdefs = definitions(strip(main_raw)), definitions(strip(copy_raw))
    copied, pairs, nots, diffs = directives(copy_raw)
    if not copied and not pairs:
        return ["the copy names nothing it copies (maincopy:)"]
    sources = set(copied) | {src.split(":")[0] for src in pairs.values()}
    for name, (kind, _) in sorted(mdefs.items()):
        if kind == "function" and name not in sources and name not in nots:
            errors.append(f"{name}: a function of main.c neither copied nor named as not copied (maincopy-not)")
    for _, name in diffs:
        if name not in copied and name not in pairs:
            errors.append(f"{name}: a difference listed for a name not copied")
    for name in copied + sorted(pairs):
        src = pairs.get(name, name)
        mname = src.split(":")[0]
        if mname not in mdefs:
            errors.append(f"{name}: main.c has no {mname}")
            continue
        if name not in cdefs:
            errors.append(f"{name}: the copy has no {name}")
            continue
        try:
            m = loop_body(mdefs[mname][1]) if name in pairs else squeeze(mdefs[mname][1])
        except ValueError as e:
            errors.append(f"{name}: main.c {mname}: {e}")
            continue
        c = squeeze(body(cdefs[name][1])) if name in pairs else squeeze(cdefs[name][1])
        m = take_out(m, diffs.get(("main", name), []), "main.c", name, errors)
        c = take_out(c, diffs.get(("copy", name), []), "the copy", name, errors)
        if m != c:
            errors.append(f"{name}: the copy differs from main.c: {first_difference(m, c)}")
    return errors


def main(argv):
    if len(argv) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    with open(argv[0]) as f:
        main_raw = f.read()
    with open(argv[1]) as f:
        copy_raw = f.read()
    errors = check(main_raw, copy_raw)
    for e in errors:
        print(f"maincopy: {e}")
    if errors:
        print(f"maincopy: {argv[1]} is not the copy of {argv[0]} it says (its maincopy lines)")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
