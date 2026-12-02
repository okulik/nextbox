# SPDX-License-Identifier: MIT
"""Check JSON-with-comments files (VS Code style): strip comments and trailing commas, then parse.

Usage: python3 tools/lint/jsonc.py FILE...
"""
import json
import sys


def strip(text: str) -> str:
    """Remove // and /* */ comments and trailing commas; string contents are untouched.

    Newlines are kept so line numbers in parse errors still match the source.
    """
    out = []
    i = 0
    n = len(text)
    in_str = False
    comma = -1  # index in out of a comma not yet followed by a value
    while i < n:
        c = text[i]
        if in_str:
            out.append(c)
            if c == "\\" and i + 1 < n:
                out.append(text[i + 1])
                i += 1
            elif c == '"':
                in_str = False
        elif c == '"':
            in_str = True
            comma = -1
            out.append(c)
        elif c == "/" and text.startswith("//", i):
            while i < n and text[i] != "\n":
                i += 1
            continue
        elif c == "/" and text.startswith("/*", i):
            end = text.find("*/", i + 2)
            end = n if end < 0 else end + 2
            out.extend("\n" for ch in text[i:end] if ch == "\n")
            i = end
            continue
        elif c == ",":
            comma = len(out)
            out.append(c)
        elif c in "]}":
            if comma >= 0:
                out[comma] = " "
            comma = -1
            out.append(c)
        else:
            if not c.isspace():
                comma = -1
            out.append(c)
        i += 1
    return "".join(out)


def main(argv) -> int:
    rc = 0
    for path in argv:
        try:
            with open(path, encoding="utf-8") as f:
                json.loads(strip(f.read()))
        except json.JSONDecodeError as e:
            print("%s:%d: %s" % (path, e.lineno, e.msg), file=sys.stderr)
            rc = 1
        except OSError as e:
            print("%s:1: %s" % (path, e), file=sys.stderr)
            rc = 1
    return rc


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
