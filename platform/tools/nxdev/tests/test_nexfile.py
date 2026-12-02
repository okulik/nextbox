# SPDX-License-Identifier: MIT
import os
import unittest

import nexfile

FIX = os.path.join(os.path.dirname(__file__), "fixtures", "hello.nex")


def make_nex(banks, version=b"V1.2", flags=0, pc=0x8000, sp=0x5AFF, border=3,
             entry=0, palette=None, screen_len=0, core=(3, 1, 5)):
    """Build a NEX image. banks: list of bank numbers present (data = bank number byte)."""
    h = bytearray(512)
    h[0:4] = b"Next"
    h[4:8] = version
    h[8] = 0
    h[9] = len(banks)
    h[10] = flags
    h[11] = border
    h[12:14] = sp.to_bytes(2, "little")
    h[14:16] = pc.to_bytes(2, "little")
    for b in banks:
        h[18 + b] = 1
    # offsets from z88dk src/appmake/zx-util.c struct nex_hdr
    h[135:138] = bytes(core)
    h[138] = 0x77  # hires colour: must not be mistaken for entry/core
    h[139] = entry
    h[140:142] = b"\xAA\xBB"  # file handle address
    out = bytes(h)
    if palette is not None:
        out += palette
    out += b"\xEE" * screen_len
    # file order is fixed: 5, 2, 0, 1, 3, 4, 6, 7, 8...
    order = [5, 2, 0, 1, 3, 4] + list(range(6, 112))
    for b in order:
        if b in banks:
            out += bytes([b]) * 16384
    return out


class TestNexFile(unittest.TestCase):
    def test_parses_hello(self):
        with open(FIX, "rb") as f:
            n = nexfile.NexFile.parse(f.read())
        self.assertNotEqual(n.pc, 0)
        self.assertTrue(n.banks)
        for _num, data in n.banks:
            self.assertEqual(len(data), 16384)

    def test_rejects_non_nex(self):
        with self.assertRaises(ValueError):
            nexfile.NexFile.parse(b"MZ" + bytes(600))
        with self.assertRaises(ValueError):
            nexfile.NexFile.parse(b"Next")

    def test_keeps_raw_header(self):
        raw = make_nex([5, 2, 0])
        self.assertEqual(nexfile.NexFile.parse(raw).header, raw[:512])

    def test_bank_order(self):
        n = nexfile.NexFile.parse(make_nex([0, 2, 5]))
        self.assertEqual([b for b, _ in n.banks], [5, 2, 0])
        for b, d in n.banks:
            self.assertEqual(d, bytes([b]) * 16384)

    def test_high_banks_after_low(self):
        n = nexfile.NexFile.parse(make_nex([9, 8, 7, 1, 5]))
        self.assertEqual([b for b, _ in n.banks], [5, 1, 7, 8, 9])

    def test_header_fields(self):
        n = nexfile.NexFile.parse(make_nex([5], pc=0x6000, sp=0xBFFE, border=5, entry=2))
        self.assertEqual((n.version, n.pc, n.sp, n.border, n.entry_bank),
                         ("V1.2", 0x6000, 0xBFFE, 5, 2))
        self.assertEqual(n.core_min, (3, 1, 5))
        self.assertIsNone(n.palette)

    def test_core_and_entry_offsets(self):
        n = nexfile.NexFile.parse(make_nex([5, 2], entry=7, core=(3, 2, 11)))
        self.assertEqual(n.entry_bank, 7)
        self.assertEqual(n.core_min, (3, 2, 11))

    def test_palette_and_screen_offsets(self):
        pal = bytes(range(256)) * 2
        # Layer 2 256x192 (bit 0): 512-byte palette then 49152-byte screen
        n = nexfile.NexFile.parse(make_nex([5, 2], flags=0x01, palette=pal, screen_len=49152))
        self.assertEqual(n.palette, pal)
        self.assertEqual([b for b, _ in n.banks], [5, 2])
        self.assertEqual(n.banks[0][1], bytes([5]) * 16384)

    def test_no_palette_flag(self):
        n = nexfile.NexFile.parse(make_nex([5], flags=0x82, screen_len=6912))
        self.assertIsNone(n.palette)
        self.assertEqual(n.banks[0][1], bytes([5]) * 16384)

    def test_truncated_banks(self):
        with self.assertRaises(ValueError):
            nexfile.NexFile.parse(make_nex([5, 2])[:-1])


if __name__ == "__main__":
    unittest.main()
