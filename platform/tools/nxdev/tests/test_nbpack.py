# SPDX-License-Identifier: MIT
"""Tests of the packer nbpack.py: the payload against nbpl.h, the checks pack and verify make, the CLI, and the
version order (nbpack.vercmp on proto/nbver_cases.txt, the table next/tests/test_nbver.c reads too)."""
import contextlib
import io
import lzma
import os
import random
import shlex
import tempfile
import unittest
import zlib

import nbpack
import nexfile
from tests.test_nbboot import (
    FWID,
    NBBOOT_PY,
    VER,
    XZ_FILTERS,
    fresh_via_line,
    make_payload,
    nbpl,
    test_binary,
)
from tests.test_nexfile import make_nex

HERE = os.path.dirname(os.path.abspath(__file__))
PROTO = os.path.join(HERE, "..", "..", "..", "proto")
CASES = os.path.join(PROTO, "nbver_cases.txt")
BANKS = [5, 2, 0, 1, 30]


def daemon(ver=VER, n=45000):
    """A stand-in for nextboxd: hard to compress, with the version string inside as the build puts it."""
    b = test_binary(n)
    return b[:n // 2] + ver.encode() + b"\0" + b[n // 2:]


def loader_src():
    with open(NBBOOT_PY) as f:
        return f.read()


def parts(data):
    """(the payload offset, the header, the loader, the compressed binary) of a packed file."""
    off = nexfile.NexFile.parse(data).payload_offset
    h = data[off:off + 128]
    s2 = int.from_bytes(h[48:50], "little")
    z = int.from_bytes(h[52:56], "little")
    return off, h, data[off + 128:off + 128 + s2], data[off + 128 + s2:off + 128 + s2 + z]


def read_cases():
    """[(download, installed, answer)] from nbver_cases.txt; "" is the empty version."""
    out = []
    with open(CASES) as f:
        for line in f:
            if line.strip() and not line.startswith("#"):
                a, b, r = shlex.split(line)
                out.append((a, b, r))
    return out


class PackCase(unittest.TestCase):
    def setUp(self):
        self.nex = make_nex(BANKS, handle=0x8123)
        self.bin = daemon()
        self.src = loader_src()

    def packed(self, **kw):
        args = dict(fwid=FWID, version=VER)
        args.update(kw)
        return nbpack.pack(self.nex, self.bin, self.src, **args)

    def cli(self, *args):
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            rc = nbpack.main(list(args))
        return rc, out.getvalue() + err.getvalue()


class TestPayload(PackCase):
    def test_header_offsets_match_nbpl_h(self):
        c = nbpl()
        for name, val in (("NBPL_MAGIC", nbpack.MAGIC.decode()), ("NBPL_H_FMT", nbpack.H_FMT),
                          ("NBPL_FMT", nbpack.FMT), ("NBPL_H_COMP", nbpack.H_COMP), ("NBPL_COMP_XZ", nbpack.COMP_XZ),
                          ("NBPL_COMP_GZ", nbpack.COMP_GZ), ("NBPL_H_FWID", nbpack.H_FWID),
                          ("NBPL_H_VER", nbpack.H_VER), ("NBPL_VER_LEN", nbpack.VER_LEN),
                          ("NBPL_H_S2LEN", nbpack.H_S2LEN), ("NBPL_S2_MAX", nbpack.S2_MAX),
                          ("NBPL_H_ZLEN", nbpack.H_ZLEN), ("NBPL_H_BINLEN", nbpack.H_BINLEN),
                          ("NBPL_H_APPCRC", nbpack.H_APPCRC), ("NBPL_H_SHA", nbpack.H_SHA),
                          ("NBPL_HDR", nbpack.HDR)):
            with self.subTest(name=name):
                self.assertEqual(c[name], val)
        loader = nbpack.loader_blob(self.src)
        for comp in (1, 2):
            with self.subTest(comp=comp):
                hdr, z = make_payload(self.bin, loader=loader, comp=comp, appcrc=0x12345678)
                self.assertEqual(nbpack.build_payload(self.bin, loader, FWID, VER, 0x12345678, comp), hdr + loader + z)

    def test_payload_right_after_banks(self):
        out = self.packed()
        self.assertEqual(out[:len(self.nex)], self.nex)
        self.assertEqual(nexfile.NexFile.parse(out).payload_offset, len(self.nex))
        off, h, loader, z = parts(out)
        self.assertEqual(off, len(self.nex))
        self.assertEqual(h[:4], b"NBPL")
        self.assertEqual(loader, nbpack.loader_blob(self.src))
        self.assertEqual(len(out), len(self.nex) + 128 + len(loader) + len(z))   # the file ends there
        self.assertEqual(out[len(self.nex):], nbpack.build_payload(self.bin, loader, FWID, VER, zlib.crc32(self.nex)))

    def test_appcrc_is_crc32_of_nex(self):
        self.assertEqual(zlib.crc32(b"123456789"), 0xCBF43926)   # proto/crc32.c check value (test_crc32.c)
        _, h, _, _ = parts(self.packed())
        self.assertEqual(int.from_bytes(h[60:64], "little"), zlib.crc32(self.nex))
        other = make_nex(BANKS, handle=0x8124)
        _, h2, _, _ = parts(nbpack.pack(other, self.bin, self.src, FWID, VER))
        self.assertNotEqual(h[60:64], h2[60:64])
        self.assertEqual(h[:60] + h[64:], h2[:60] + h2[64:])

    def test_xz_settings(self):
        _, h, _, z = parts(self.packed())
        self.assertEqual(h[5], 1)
        self.assertEqual(z[:6], b"\xFD7zXZ\x00")
        self.assertEqual(z[6:8], b"\x00\x01")                     # stream flags: the CRC32 check
        self.assertEqual(z, lzma.compress(self.bin, format=lzma.FORMAT_XZ, check=lzma.CHECK_CRC32,
                                          filters=XZ_FILTERS))     # LZMA2 9e, 1 MiB dictionary, no BCJ
        d = lzma.LZMADecompressor(format=lzma.FORMAT_XZ, memlimit=2 << 20)
        self.assertEqual(d.decompress(z), self.bin)
        self.assertTrue(d.eof)

    def test_gz_payload(self):
        out = self.packed(comp=2)
        _, h, _, z = parts(out)
        self.assertEqual(h[5], 2)
        self.assertEqual(zlib.decompress(z, wbits=31), self.bin)
        self.assertEqual(nbpack.verify(out)["comp"], "gz")

    def test_verify_good_file(self):
        out = self.packed()
        info = nbpack.verify(out, version=VER, fwid=FWID)
        self.assertEqual(info["version"], VER)
        self.assertEqual(info["fwid"], FWID)
        self.assertEqual(info["binlen"], len(self.bin))
        self.assertEqual(info["payload_offset"], len(self.nex))
        self.assertEqual(info["comp"], "xz")
        with self.assertRaisesRegex(ValueError, "version"):
            nbpack.verify(out, version="v9.9.9")
        with self.assertRaisesRegex(ValueError, "firmware id"):
            nbpack.verify(out, fwid="other")


class TestLoader(PackCase):
    def test_minify_drops_docstrings_and_comments(self):
        src = '"""mod"""\n# note\ndef f():\n    """doc"""\n    return 1  # one\nclass C:\n    """only"""\n'
        m = nbpack.minify(src)
        self.assertNotIn("mod", m)
        self.assertNotIn("doc", m)
        self.assertNotIn("note", m)
        self.assertNotIn("one", m)
        ns = {}
        exec(compile(m, "m", "exec"), ns)
        self.assertEqual(ns["f"](), 1)

    def test_loader_compressed_fits(self):
        blob = nbpack.loader_blob(self.src)
        self.assertEqual(blob, zlib.compress(nbpack.minify(self.src).encode(), 9))
        self.assertLessEqual(len(blob), nbpl()["NBPL_S2_MAX"])
        self.assertNotIn('"""', nbpack.minify(self.src))

    def test_loader_blob_runs_through_stage1(self):
        fresh_via_line(self, self.src, nbpack.loader_blob)

    def test_loader_too_big_refused(self):
        big = "x = 1\n" + "".join("y%d = %r\n" % (i, random.Random(i).randbytes(16).hex()) for i in range(400))
        self.assertGreater(len(zlib.compress(nbpack.minify(big).encode(), 9)), 4000)
        with self.assertRaisesRegex(ValueError, "4000|4,000"):
            nbpack.loader_blob(big)
        with self.assertRaisesRegex(ValueError, "loader"):
            nbpack.build_payload(self.bin, bytes(4001), FWID, VER, 0)
        with self.assertRaisesRegex(ValueError, "4000|4,000"):
            nbpack.pack(self.nex, self.bin, big, FWID, VER)


class TestChecks(PackCase):
    def test_version_must_be_in_binary(self):
        other = test_binary(45000)
        out = nbpack.pack(self.nex, other, self.src, FWID, VER)     # pack itself does not unpack the binary
        with self.assertRaisesRegex(ValueError, "version"):
            nbpack.verify(out)
        with tempfile.TemporaryDirectory() as d:
            paths = {}
            for name, data in (("nex", self.nex), ("bin", other), ("loader", self.src.encode())):
                paths[name] = os.path.join(d, name)
                with open(paths[name], "wb") as f:
                    f.write(data)
            dest = os.path.join(d, "out.nex")
            rc, text = self.cli("pack", "--nex", paths["nex"], "--bin", paths["bin"], "--loader", paths["loader"],
                                "--fwid", FWID, "--version", VER, "--out", dest)
            self.assertNotEqual(rc, 0)
            self.assertIn("version", text)
            self.assertFalse(os.path.exists(dest))

    def test_version_charset(self):
        for bad in ("", "x" * 33, "v1 2", "v1/2", "v1.2.3+x", "v0..6", "..", "v\u00e9", "v1\n"):
            with self.subTest(bad=bad):
                with self.assertRaisesRegex(ValueError, "version"):
                    self.packed(version=bad)
                with self.assertRaisesRegex(ValueError, "version"):
                    nbpack.build_payload(self.bin, b"", FWID, bad, 0)
        ok = "v" + "1" * 31
        self.bin = daemon(ok)
        self.assertEqual(nbpack.verify(self.packed(version=ok))["version"], ok)
        self.bin = daemon("a._-Z9")
        self.assertEqual(nbpack.verify(self.packed(version="a._-Z9"))["version"], "a._-Z9")

    def test_fwid_charset(self):
        for bad in ("", "123456789", "sl-oop", "sl.oop", "sl oop", "sl\u00f3op", "a/b"):
            with self.subTest(bad=bad):
                with self.assertRaisesRegex(ValueError, "firmware id"):
                    self.packed(fwid=bad)
                with self.assertRaisesRegex(ValueError, "firmware id"):
                    nbpack.build_payload(self.bin, b"", bad, VER, 0)
        self.assertEqual(nbpack.verify(self.packed(fwid="Ab_12345"))["fwid"], "Ab_12345")

    def test_refuses_packed_nex(self):
        out = self.packed()
        with self.assertRaisesRegex(ValueError, "after its banks"):
            nbpack.pack(out, self.bin, self.src, FWID, VER)
        with self.assertRaisesRegex(ValueError, "after its banks"):
            nbpack.pack(self.nex + b"\0", self.bin, self.src, FWID, VER)

    def test_refuses_nex_with_palette(self):
        for flags, extra in ((0x01, dict(palette=bytes(512), screen_len=49152)), (0x02, dict(screen_len=6912)),
                             (0x80 | 0x02, dict(screen_len=6912))):
            with self.subTest(flags=flags):
                with self.assertRaisesRegex(ValueError, "flags"):
                    nbpack.pack(make_nex(BANKS, flags=flags, **extra), self.bin, self.src, FWID, VER)

    def test_verify_catches_flipped_byte(self):
        out = self.packed()
        off, h, loader, z = parts(out)
        nbpack.verify(out)
        spots = {"app banks": 600, "header magic": off, "header fwid": off + 8, "header version": off + 16,
                 "header lengths": off + 53, "header appcrc": off + 61, "header sha": off + 70,
                 "header reserved": off + 100, "loader": off + 128 + len(loader) // 2,
                 "xz start": off + 128 + len(loader) + 10, "xz middle": off + 128 + len(loader) + len(z) // 2,
                 "last byte": len(out) - 1}
        for what, i in spots.items():
            with self.subTest(what=what):
                bad = bytearray(out)
                bad[i] ^= 0x55
                with self.assertRaises(ValueError):
                    nbpack.verify(bytes(bad))
        with self.assertRaisesRegex(ValueError, "length|end"):
            nbpack.verify(out[:-1])
        with self.assertRaisesRegex(ValueError, "length|end"):
            nbpack.verify(out + b"\0")
        with self.assertRaisesRegex(ValueError, "payload"):
            nbpack.verify(self.nex)

    def test_corrupt_for_test_keeps_header(self):
        with tempfile.TemporaryDirectory() as d:
            paths = {}
            for name, data in (("nex", self.nex), ("bin", self.bin), ("loader", self.src.encode())):
                paths[name] = os.path.join(d, name)
                with open(paths[name], "wb") as f:
                    f.write(data)
            common = ["--nex", paths["nex"], "--bin", paths["bin"], "--loader", paths["loader"], "--fwid", FWID,
                      "--version", VER]
            good, bad = os.path.join(d, "good.nex"), os.path.join(d, "bad.nex")
            self.assertEqual(self.cli("pack", *common, "--out", good)[0], 0)
            self.assertEqual(self.cli("pack", *common, "--out", bad, "--corrupt-for-test")[0], 0)
            with open(good, "rb") as f:
                g = f.read()
            with open(bad, "rb") as f:
                b = f.read()
            self.assertEqual(self.cli("verify", good, "--version", VER, "--fwid", FWID)[0], 0)
            rc, text = self.cli("verify", bad, "--version", VER, "--fwid", FWID)
            self.assertEqual(rc, 1)
            self.assertRegex(text, "xz|SHA-256")
        off, h, loader, z = parts(g)
        self.assertEqual(len(b), len(g))
        diff = [i for i in range(len(g)) if g[i] != b[i]]
        self.assertEqual(len(diff), 1)
        zoff = off + 128 + len(loader)
        self.assertTrue(zoff + len(z) // 4 < diff[0] < zoff + 3 * len(z) // 4)   # in the middle of the xz stream
        self.assertEqual(parts(b)[1], h)                                          # the header as made
        with self.assertRaisesRegex(ValueError, "xz|SHA-256"):
            nbpack.verify(b)

    def test_cli_pack_and_verify(self):
        with tempfile.TemporaryDirectory() as d:
            paths = {}
            for name, data in (("nex", self.nex), ("bin", self.bin), ("loader", self.src.encode())):
                paths[name] = os.path.join(d, name)
                with open(paths[name], "wb") as f:
                    f.write(data)
            dest = os.path.join(d, "out.nex")
            rc, text = self.cli("pack", "--nex", paths["nex"], "--bin", paths["bin"], "--loader", paths["loader"],
                                "--fwid", FWID, "--version", VER, "--out", dest, "--comp", "gz")
            self.assertEqual(rc, 0, text)
            with open(dest, "rb") as f:
                self.assertEqual(f.read(), self.packed(comp=2))
            rc, text = self.cli("verify", dest, "--version", "v0.0.1")
            self.assertEqual(rc, 1)
            self.assertIn("version", text)


class TestVercmp(unittest.TestCase):
    REQUIRED = [
        ("v0.6.0", "v0.6.0", "same"), ("v0.6.1", "v0.6.0", "higher"), ("v0.6.0", "v0.6.1", "lower"),
        ("v0.6.0-3-gabc1234", "v0.6.0", "higher"), ("v0.6.0", "v0.6.0-3-gabc1234", "lower"),
        ("v0.6.0-dirty", "v0.6.0", "same"), ("v0.6.0-3-gabc1234-dirty", "v0.6.0-2-gdef5678", "higher"),
        ("v0.10.0", "v0.9.9", "higher"), ("40818b8", "v0.6.0", "unknown"), ("v0.6.0", "40818b8-dirty", "unknown"),
        ("v0.6", "v0.6.0", "unknown"), ("", "v0.6.0", "unknown"),
    ]

    def test_vercmp_table(self):
        cases = read_cases()
        for case in self.REQUIRED:
            self.assertIn(case, cases)
        for a, b, r in cases:
            with self.subTest(download=a, installed=b):
                self.assertIn(r, ("lower", "same", "higher", "unknown"))
                self.assertEqual(nbpack.vercmp(a, b), r)

    def test_vercmp_reads_32_characters(self):
        # as nbv_cmp reads a header field: at most NBPL_VER_LEN characters
        self.assertEqual(nbpack.vercmp("v0.6.0-1-g" + "a" * 22 + "zz", "v0.6.0"), "higher")
        self.assertEqual(nbpack.vercmp("v0.6.0-1-g" + "a" * 21 + "zz", "v0.6.0"), "unknown")

    def test_nbver_has_no_apostrophe(self):
        for name in ("nbver.h", "nbver.c"):
            with open(os.path.join(PROTO, name)) as f:
                self.assertNotIn("'", f.read(), name)


if __name__ == "__main__":
    unittest.main()
