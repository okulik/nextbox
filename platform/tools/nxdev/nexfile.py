# SPDX-License-Identifier: MIT
"""Parser for ZX Spectrum Next .nex files (format V1.1 to V1.3, 512-byte header).

Header layout (offsets), per z88dk's `struct nex_hdr` in src/appmake/zx-util.c
(also in the pinned z88dk image, /opt/z88dk/src/appmake/zx-util.c):
  0 "Next", 4 version, 8 RAM required, 9 num banks, 10 loading screen flags,
  11 border, 12 SP, 14 PC, 16 num extra files, 18..129 bank presence (112),
  130 load bar, 131 bar colour, 132 load delay, 133 start delay,
  134 don't reset NextRegs, 135..137 core major/minor/sub, 138 hires colour,
  139 entry bank (V1.2), 140..141 file handle addr (V1.2), 142 exp bus (V1.3).

Only the fields nxdev needs are exposed. Palette and loading-screen blocks are
skipped correctly so the bank offsets are right. Bytes after the last bank (a
payload the NEX loader does not read) are ignored; payload_offset is where they
start.
"""

BANK_SIZE = 16384
HEADER_SIZE = 512
# Order in which the NEX loader stores banks in the file.
BANK_FILE_ORDER = [5, 2, 0, 1, 3, 4] + list(range(6, 112))

# Loading screen flags (header byte 10): bit -> screen data size in bytes, in file order.
_SCREEN_SIZES = [
    (0x01, 49152),   # Layer 2 256x192
    (0x02, 6912),    # ULA
    (0x04, 12288),   # LoRes 128x96 (two 6144-byte halves)
    (0x08, 12288),   # Timex HiRes
    (0x10, 12288),   # Timex HiColour
    (0x20, 81920),   # Layer 2 320x256
    (0x40, 81920),   # Layer 2 640x256
]
_NO_PALETTE = 0x80
_PALETTE_SCREENS = 0x01 | 0x04 | 0x20 | 0x40  # screens that carry a 512-byte palette
PALETTE_SIZE = 512


class NexFile:
    def __init__(self):
        self.header = b""        # the raw 512-byte header
        self.version = ""
        self.ram_required = 0
        self.banks = []          # [(bank number, 16384 bytes)] in file order
        self.border = 0
        self.sp = 0
        self.pc = 0
        self.entry_bank = 0
        self.palette = None
        self.core_min = (0, 0, 0)
        self.flags = 0             # loading screen flags (byte 10)
        self.file_handle_addr = 0  # where the loader writes the open file handle (bytes 140-141), 0 = closed
        self.payload_offset = 0    # the end of the last bank: where the NEX loader stops reading

    @classmethod
    def parse(cls, data):
        data = bytes(data)
        if len(data) < HEADER_SIZE or data[0:4] != b"Next":
            raise ValueError("not a NEX file")
        ver = data[4:8].decode("ascii", "replace")
        if not (ver.startswith("V1.") and ver[3:].isdigit()):
            raise ValueError("unsupported NEX version %r" % ver)
        n = cls()
        n.header = data[:HEADER_SIZE]
        n.version = ver
        n.ram_required = data[8]
        flags = n.flags = data[10]
        n.border = data[11]
        n.sp = int.from_bytes(data[12:14], "little")
        n.pc = int.from_bytes(data[14:16], "little")
        present = [b for b in range(112) if data[18 + b]]
        n.core_min = (data[135], data[136], data[137])
        n.entry_bank = data[139]
        n.file_handle_addr = int.from_bytes(data[140:142], "little")

        off = HEADER_SIZE
        if flags:
            if not flags & _NO_PALETTE and flags & _PALETTE_SCREENS:
                n.palette = data[off:off + PALETTE_SIZE]
                off += PALETTE_SIZE
            for bit, size in _SCREEN_SIZES:
                if flags & bit:
                    off += size
        for b in BANK_FILE_ORDER:
            if b in present:
                chunk = data[off:off + BANK_SIZE]
                if len(chunk) != BANK_SIZE:
                    raise ValueError("NEX file truncated in bank %d" % b)
                n.banks.append((b, chunk))
                off += BANK_SIZE
        n.payload_offset = off
        return n


def main(argv=None):
    """Print the fields of each NEX file named: python3 nexfile.py <file.nex>..."""
    import sys
    paths = sys.argv[1:] if argv is None else argv
    if not paths:
        print("usage: nexfile.py <file.nex>...", file=sys.stderr)
        return 2
    for path in paths:
        with open(path, "rb") as f:
            data = f.read()
        n = NexFile.parse(data)
        print("%s: version %s, banks %s, pc 0x%04X, sp 0x%04X, entry bank %d, flags 0x%02X, "
              "file_handle_addr 0x%04X, payload_offset %d, size %d"
              % (path, n.version, " ".join(str(b) for b, _ in n.banks), n.pc, n.sp, n.entry_bank, n.flags,
                 n.file_handle_addr, n.payload_offset, len(data)))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
