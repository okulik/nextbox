#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The file of the packaging spike (next/nbspike, docs/spikes/packaging.md).

    python3 tools/spikes/nbspike_pack.py build/next/nbspike.nex build/next/nbspike-sd.nex

Writes a copy of the NEX with NBSPIKE-PAYLOAD- and 65,536 bytes of a known pattern after its last bank, where the
NEX loader stops reading, and prints the payload offset (nexfile's payload_offset). Byte i of the pattern is
(i ^ i >> 8) & 255; nbspike.c checks the same bytes. The NEX must name a file handle address (the app defines
__z_fd_nex) and have nothing after its banks yet.
"""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "nxdev"))
import nexfile  # noqa: E402

MAGIC = b"NBSPIKE-PAYLOAD-"
PATTERN_LEN = 65536


def pattern():
    return bytes((i ^ i >> 8) & 255 for i in range(PATTERN_LEN))


def pack(data):
    """(the parsed NEX, the NEX with the payload after its banks)."""
    n = nexfile.NexFile.parse(data)
    if not n.file_handle_addr:
        raise ValueError("the NEX names no file handle address (bytes 140-141 are 0)")
    if n.payload_offset != len(data):
        raise ValueError("the NEX has %d bytes after its banks already" % (len(data) - n.payload_offset))
    return n, bytes(data) + MAGIC + pattern()


def main(argv=None):
    args = sys.argv[1:] if argv is None else argv
    if len(args) != 2:
        print("usage: nbspike_pack.py <nbspike.nex> <nbspike-sd.nex>", file=sys.stderr)
        return 2
    with open(args[0], "rb") as f:
        n, out = pack(f.read())
    with open(args[1], "wb") as f:
        f.write(out)
    print("%s: payload offset %d (0x%X), file_handle_addr 0x%04X, banks %s, %d bytes"
          % (args[1], n.payload_offset, n.payload_offset, n.file_handle_addr,
             " ".join(str(b) for b, _ in n.banks), len(out)))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
