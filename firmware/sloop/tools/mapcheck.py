#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Check the memory budget of the SLOOP Next app from its z88dk map (docs/next-memory.md).

    mapcheck.py MAP [--limit BANK=BYTES] [--picture]
    mapcheck.py --symbols MAP

- Resident (code, rodata, data, BSS from 0x8000): __BSS_END_tail must not be over 0xBF00, which keeps 256 bytes
  of margin below the screen window at 0xC000.
- The screen banks BANK_24..BANK_27 and BANK_29..BANK_36 (MMU slots 6-7; bank 28 is the shared page): each section
  at most 16,384 bytes, but BANK_31, BANK_32 and BANK_35 at most 8,192 (code, rodata and their variables): MMU slot 7
  is their data window (the file area, the list page, the boot and ring pages of the launch), so only slot 6 holds
  them; BANK_36 (the install screen and the texts of the launch) at most 8,192 too; BANK_33 at most 13,568, up to
  the buffers of the page screens at 0xF500 in its second page (pages_ram.asm); and BANK_34 at most 15,360, up to the
  buffers of HOME at 0xFC00 in its second page (home_ram.asm): pg_fetch maps the second bulk page into slot 6 for its
  copy, so slot 7 stays the bank while the screen runs (plan 5b tasks 5 and 6); BANK_25 (the SAVE pages and the
  files step of the launch) at most 15,872, up to the buffer of the files step at 0xFE00 in its second page
  (lfiles_ram.asm). --limit BANK=BYTES sets another limit for one of those seven, up to 16,384.
- The banks of the header picture, BANK_37..BANK_39 (lpic_data.asm, 16,384 bytes each), hold bytes in a build with
  the picture only (next/app.mk PICTURE): all three or none, and each exactly 16,384 when there; with --picture (the
  build has the picture: app.mk passes it) all three, a map without them fails. Banks 9 to 11 are
  the install buffer (Layer 2, lpic.c lpic_copy), which the app fills at run time: a byte in one of them fails. z88dk
  lists every bank in the map, the empty ones at 0 bytes.
- __z_fd_nex (main.c _z_fd_nex) is in the map: appmake writes its address into the NEX header (bytes 140-141) only
  then, and the NEX loader writes the handle of the open file there (spec row 208).
- The shared page PAGE_56 (MMU slot 0): org 0x0000, and its code and rodata end at 0x1000 at the latest, where the
  pattern copies start (shared.h PAT).
- The stack: __register_sp is 0x6000, under the tile definitions in bank 5 (REGISTER_SP in zpragma.inc, which the
  link reads: a `#pragma output` in a source compiled on its own is lost).

--symbols MAP prints one line per symbol, "name VALUE kind scope def section" sorted, without the module and file
columns (they name build paths), to compare the layout of two builds with diff.

It prints the free bytes of each and exits 1 if any limit is broken, or a symbol is missing from the map.
"""
import re
import sys

RESIDENT_START = 0x8000
RESIDENT_END = 0xBF00
BANKS = (24, 25, 26, 27, 29, 30, 31, 32, 33, 34, 35, 36)
BANK_SIZE = 16384
PIC_BANKS = (37, 38, 39)        # bytes in a build with the picture only
L2_BANKS = (9, 10, 11)          # the install buffer: never a byte in the NEX
LIMITS = {25: 0xFE00 - 0xC000, 31: 8192, 32: 8192, 33: 0xF500 - 0xC000, 34: 0xFC00 - 0xC000, 35: 8192,
          36: 8192}   # the others BANK_SIZE
PAGE = 56
PAGE_END = 0x1000
STACK_TOP = 0x6000
# "__BSS_END_tail                  = $B6A0 ; const, public, def, , CODE,"
LINE = re.compile(r"^(\S+)\s*=\s*\$([0-9A-Fa-f]+)\s*;")


def parse(text):
    """The symbols of the map, name to value (the first definition of a name)."""
    syms = {}
    for line in text.splitlines():
        m = LINE.match(line)
        if m and m.group(1) not in syms:
            syms[m.group(1)] = int(m.group(2), 16)
    return syms


def symbols(text):
    """The sorted symbol lines of the map: name, value, kind, scope, def, section (no module, no file)."""
    out = []
    for line in text.splitlines():
        m = LINE.match(line)
        if m:
            f = [x.strip() for x in line.split(";", 1)[1].split(",")] + [""] * 5
            out.append(f"{m.group(1)} {m.group(2).upper()} {f[0]} {f[1]} {f[2]} {f[4]}")
    return sorted(out)


def check(syms, limits=None, picture=False):
    """Return (report lines, error lines). limits: {bank: bytes} over LIMITS; picture: banks 37 to 39 must be there."""
    out, err = [], []

    def need(name):
        if name not in syms:
            err.append(f"{name} is not in the map")
            return None
        return syms[name]

    end = need("__BSS_END_tail")
    if end is not None:
        out.append(f"resident 0x{RESIDENT_START:04X}-0x{end:04X}: {RESIDENT_END - end} bytes free "
                   f"(limit 0x{RESIDENT_END:04X})")
        if end > RESIDENT_END:
            err.append(f"resident: __BSS_END_tail 0x{end:04X} is over 0x{RESIDENT_END:04X}")
    for b in BANKS:
        size = need(f"__BANK_{b}_size")
        if size is None:
            continue
        limit = (limits or {}).get(b, LIMITS.get(b, BANK_SIZE))
        out.append(f"BANK_{b}: {size} bytes, {limit - size} free")
        if size > limit:
            err.append(f"BANK_{b}: {size} bytes is over {limit}")
    pic = [syms.get(f"__BANK_{b}_size", 0) for b in PIC_BANKS]
    if picture or any(pic):
        for b, size in zip(PIC_BANKS, pic, strict=True):
            out.append(f"BANK_{b}: {size} bytes, {BANK_SIZE - size} free (the picture)")
            if size != BANK_SIZE:
                err.append(f"BANK_{b}: {size} bytes, not {BANK_SIZE} (the picture: banks 37 to 39, all or none)")
    for b in L2_BANKS:
        if syms.get(f"__BANK_{b}_size", 0):
            err.append(f"BANK_{b}: the install buffer (banks 9 to 11) is in the map")
    fd = need("__z_fd_nex")
    if fd is not None:
        out.append(f"__z_fd_nex at 0x{fd:04X} (the NEX header names it at bytes 140-141)")
    head, tail = need(f"__PAGE_{PAGE}_head"), need(f"__PAGE_{PAGE}_tail")
    if head is not None and tail is not None:
        # the values carry the page in bits 16 and up (0x380A00: page 56, 0x0A00)
        h, t = head & 0xFFFF, tail & 0xFFFF
        out.append(f"PAGE_{PAGE} 0x{h:04X}-0x{t:04X}: {PAGE_END - t} bytes free (the pattern copies at "
                   f"0x{PAGE_END:04X})")
        if h != 0:
            err.append(f"PAGE_{PAGE}: org 0x{h:04X}, not 0x0000 (CRT_ORG_PAGE_{PAGE} in zpragma.inc)")
        elif t > PAGE_END:
            err.append(f"PAGE_{PAGE}: ends at 0x{t:04X}, past 0x{PAGE_END - 1:04X}")
    sp = need("__register_sp")
    if sp is not None and sp != STACK_TOP:
        err.append(f"stack: __register_sp 0x{sp:04X}, not 0x{STACK_TOP:04X} (REGISTER_SP in zpragma.inc)")
    return out, err


def main(argv):
    if len(argv) == 3 and argv[1] == "--symbols":
        with open(argv[2]) as f:
            for line in symbols(f.read()):
                print(line)
        return 0
    limits, picture = {}, False
    args = argv[2:]
    while args:
        if args[0] == "--picture" and not picture:
            picture = True
            args = args[1:]
            continue
        m = re.fullmatch(r"(\d+)=(\d+)", args[1]) if len(args) >= 2 and args[0] == "--limit" else None
        if not m or int(m.group(1)) not in LIMITS or int(m.group(2)) > BANK_SIZE:
            break
        limits[int(m.group(1))] = int(m.group(2))
        args = args[2:]
    if len(argv) < 2 or args:
        print("usage: mapcheck.py MAP [--limit BANK=BYTES] [--picture] | --symbols MAP (BANK one of "
              + ", ".join(map(str, LIMITS)) + f", BYTES up to {BANK_SIZE})", file=sys.stderr)
        return 2
    with open(argv[1]) as f:
        out, err = check(parse(f.read()), limits, picture)
    for line in out:
        print(f"mapcheck: {line}")
    for line in err:
        print(f"mapcheck: FAIL {line}", file=sys.stderr)
    return 1 if err else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
