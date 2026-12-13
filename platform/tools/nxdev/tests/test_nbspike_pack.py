# SPDX-License-Identifier: MIT
import contextlib
import io
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "spikes"))
import nbspike_pack  # noqa: E402
import nexfile  # noqa: E402
from tests.test_nexfile import make_nex  # noqa: E402


class TestNbspikePack(unittest.TestCase):
    def test_pattern(self):
        p = nbspike_pack.pattern()
        self.assertEqual(len(p), 65536)
        self.assertEqual(p[:4], bytes((0, 1, 2, 3)))
        self.assertEqual(p[0x0100], 1)              # 0x0100 ^ 0x01
        self.assertEqual(p[0x1234], 0x34 ^ 0x12)
        self.assertEqual(p[0xFFFF], 0)

    def test_pack_appends_after_the_banks(self):
        raw = make_nex([5, 2, 0, 30], handle=0x8123)
        n, out = nbspike_pack.pack(raw)
        self.assertEqual(n.payload_offset, len(raw))
        self.assertEqual(out[:len(raw)], raw)
        self.assertEqual(out[len(raw):len(raw) + 16], b"NBSPIKE-PAYLOAD-")
        self.assertEqual(out[len(raw) + 16:], nbspike_pack.pattern())
        again = nexfile.NexFile.parse(out)
        self.assertEqual([b for b, _ in again.banks], [5, 2, 0, 30])
        self.assertEqual(again.payload_offset, len(raw))

    def test_refuses_a_nex_without_a_handle_or_with_a_payload(self):
        with self.assertRaises(ValueError):
            nbspike_pack.pack(make_nex([5, 2], handle=0))
        with self.assertRaises(ValueError):
            nbspike_pack.pack(make_nex([5, 2], handle=0x8123) + b"x")

    def test_main_prints_the_offset(self):
        raw = make_nex([5, 2, 0, 30], handle=0x8123)
        with tempfile.TemporaryDirectory() as d:
            src, dst = os.path.join(d, "a.nex"), os.path.join(d, "b.nex")
            with open(src, "wb") as f:
                f.write(raw)
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                self.assertEqual(nbspike_pack.main([src, dst]), 0)
            self.assertEqual(os.path.getsize(dst), len(raw) + 16 + 65536)
        self.assertIn("payload offset %d" % len(raw), out.getvalue())


if __name__ == "__main__":
    unittest.main()
