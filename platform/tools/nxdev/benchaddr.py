#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The breakpoint for `make dzrp-bench`: the address of an app's `frames++` and the IX offset of its counter.

    python3 tools/nxdev/benchaddr.py build/next/spike      ->  0x9DE9 -5

Reads <prefix>.c.lis (z88dk --list --c-code-in-asm) and <prefix>.map. The apps keep a 32-bit `frames` as a local
of main, incremented once per frame; z88dk compiles `frames++` to `inc (ix+d)` (DD 34 d) on its low byte, so the
counter is at IX+d. Section offsets in the listing are relative, so the address is map(_main) - lis(_main) + lis(inc).
"""
import re
import sys

LINE = re.compile(r"^\s*\d+\s+([0-9a-f]{4})\s+([0-9a-f]+)\s")


def find(lis, mapt):
    """(address, ix_offset) of the instruction after the `frames++;` source comment."""
    m = re.search(r"^_main\s+=\s+\$([0-9A-Fa-f]{4})", mapt, re.M)
    if not m:
        raise ValueError("no _main in the map")
    main_addr = int(m.group(1), 16)
    lines = lis.splitlines()
    main_off = inc_off = ix = None
    for i, ln in enumerate(lines):
        if main_off is None and re.match(r"^\s*\d+\s+_main:\s*$", ln):
            for nxt in lines[i + 1:]:
                mm = LINE.match(nxt)
                if mm:
                    main_off = int(mm.group(1), 16)
                    break
        if inc_off is None and ln.rstrip().endswith(": frames++;"):
            for nxt in lines[i + 1:]:
                mm = LINE.match(nxt)
                if mm:
                    code = bytes.fromhex(mm.group(2))
                    if code[:2] != b"\xdd\x34" or len(code) != 3:
                        raise ValueError("frames++ is not inc (ix+d): %s" % mm.group(2))
                    inc_off, ix = int(mm.group(1), 16), code[2] - 256 if code[2] > 127 else code[2]
                    break
    if main_off is None or inc_off is None:
        raise ValueError("no _main or no frames++ in the listing")
    return main_addr - main_off + inc_off, ix


def main(argv):
    prefix = argv[1]
    with open(prefix + ".c.lis") as f:
        lis = f.read()
    with open(prefix + ".map") as f:
        mapt = f.read()
    addr, ix = find(lis, mapt)
    print("0x%04X %d" % (addr, ix))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
