# SPDX-License-Identifier: GPL-3.0-only
import base64
import json
import os
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.join(HERE, "..")
sys.path.insert(0, TOOLS)
from song2nxb import SongError, song_to_nxb  # noqa: E402

HOUSE_ONE = os.path.join(HERE, "..", "..", "songs", "house-one.sloopsong")
SECTION_IDS = (2, 3, 4, 5)


def fnv(data):
    h = 2166136261
    for b in data:
        h = ((h ^ b) * 16777619) & 0xFFFFFFFF
    return h


def proj(seed):
    body = struct.pack("<4sI", b"6NUF", 3816) + bytes((seed * 7 + i * 13) & 0xFF for i in range(3816 - 8 - 4))
    return body + struct.pack("<I", fnv(body))


def b64(b):
    return base64.b64encode(b).decode()


def song(ids):
    objs = []
    for i in ids:
        d = proj(i)
        objs.append({"id": i, "len": len(d), "crc": zlib.crc32(d), "data": b64(d)})
    return {"format": "sloop-song", "version": 1, "name": "T", "order": b64(bytes(range(36))), "objects": objs}


def chunks(img):
    out = []
    out.append((img[:4], img[8:24]))
    off = 24
    while off < len(img):
        n = struct.unpack_from("<I", img, off + 4)[0]
        out.append((img[off:off + 4], img[off + 8:off + 8 + n]))
        off += 8 + n
    return out


class LayoutTest(unittest.TestCase):
    def test_layout(self):
        img = song_to_nxb(song([0, 2, 3, 4, 5]))
        self.assertEqual(len(img), 19200)
        ch = chunks(img)
        self.assertEqual([t for t, _ in ch],
                         [b"NXB1", b"SONG", b"LOOP", b"SECA", b"SECB", b"SECC", b"SECD", b"CRC "])
        self.assertEqual(struct.unpack_from("<I", img, 4)[0], 16)
        self.assertEqual(ch[0][1], bytes([1, 0x0F]) + struct.pack("<H", 0x0400) + b"fm1\0\0\0\0\0" + bytes(4))
        self.assertEqual(ch[1][1], bytes(range(36)))
        self.assertEqual(ch[2][1], proj(0))
        for k, i in enumerate(SECTION_IDS):
            self.assertEqual(ch[3 + k][1], proj(i))
        self.assertEqual(struct.unpack("<I", ch[7][1])[0], zlib.crc32(img[:-12]))

    def test_missing_sections(self):
        img = song_to_nxb(song([0, 2, 4]))
        self.assertEqual(len(img), 19200 - 2 * 3824)
        self.assertEqual(img[9], 0b0101)
        self.assertEqual([t for t, _ in chunks(img)], [b"NXB1", b"SONG", b"LOOP", b"SECA", b"SECC", b"CRC "])


class RefusedTest(unittest.TestCase):
    def refuses(self, s, what):
        with self.assertRaises(SongError) as cm:
            song_to_nxb(s)
        self.assertIn(what, str(cm.exception))

    def bad_obj(self, i, raw, **kw):
        s = song([0])
        s["objects"].append({"id": i, "len": len(raw), "crc": zlib.crc32(raw), "data": b64(raw), **kw})
        return s

    def test_refused(self):
        s = song([0, 2])
        s["format"] = "x"
        self.refuses(s, "format")
        s = song([0, 2])
        s["version"] = 2
        self.refuses(s, "version")
        self.refuses(song([2, 3]), "object 0")
        self.refuses(song([0, 1]), "object id 1")
        self.refuses(song([0, 6]), "object id 6")
        s = song([0, 2])
        s["objects"][1]["len"] = 3815
        self.refuses(s, "len")
        s = song([0, 2])
        s["objects"][1]["crc"] ^= 1
        self.refuses(s, "CRC")
        d = bytearray(proj(2))
        d[0] = ord("X")
        self.refuses(self.bad_obj(2, bytes(d)), "FUN6")
        d = bytearray(proj(2))
        d[100] ^= 1
        self.refuses(self.bad_obj(2, bytes(d)), "FNV")
        s = song([0, 2])
        s["order"] = None
        self.refuses(s, "order")
        s = song([0, 2])
        s["order"] = b64(bytes(35))
        self.refuses(s, "order")

    def test_empty_data(self):
        s = song([0, 2])
        s["objects"].append({"id": 3, "len": 0, "crc": 0, "data": ""})
        self.assertEqual(song_to_nxb(s)[9], 0b0001)
        s["objects"][-1]["len"] = 3816
        self.refuses(s, "len")

    def test_shapes(self):
        for k, v in (("objects", {}), ("objects", None), ("order", 5)):
            s = song([0, 2])
            s[k] = v
            self.refuses(s, k)
        s = song([0, 2])
        s["objects"].append(7)
        self.refuses(s, "not a dict")
        s = song([0, 2])
        s["objects"][1]["data"] = 5
        self.refuses(s, "data")
        self.refuses([], "format")


class CliTest(unittest.TestCase):
    def run_cli(self, src, dst):
        return subprocess.run([sys.executable, os.path.join(TOOLS, "song2nxb.py"), src, dst],
                              capture_output=True, text=True)

    def test_cli(self):
        with tempfile.TemporaryDirectory() as d:
            good, bad, out = (os.path.join(d, n) for n in ("g.sloopsong", "b.sloopsong", "o.nxb"))
            with open(bad, "w") as f:
                json.dump(song([2]), f)
            r = self.run_cli(bad, out)
            self.assertEqual(r.returncode, 1)
            self.assertTrue(r.stderr.startswith(f"song2nxb: {bad}: "))
            self.assertFalse(os.path.exists(out))
            self.assertEqual(os.listdir(d), ["b.sloopsong"])
            with open(good, "w") as f:
                json.dump(song([0, 2, 3, 4, 5]), f)
            shape = os.path.join(d, "s.sloopsong")
            with open(shape, "w") as f:
                json.dump({**song([0]), "objects": 5}, f)
            r = self.run_cli(shape, out)
            self.assertEqual(r.returncode, 1)
            self.assertEqual(r.stderr, f"song2nxb: {shape}: objects is not a list\n")
            self.assertFalse(os.path.exists(out))
            self.assertEqual(self.run_cli(good, out).returncode, 0)
            self.assertEqual(os.path.getsize(out), 19200)


class HouseOneTest(unittest.TestCase):
    def test_house_one(self):
        with open(HOUSE_ONE) as f:
            img = song_to_nxb(json.load(f))
        self.assertEqual(len(img), 19200)
        self.assertEqual(img[9], 0x0F)
        ch = dict(chunks(img))
        self.assertEqual(ch[b"LOOP"], ch[b"SECC"])


if __name__ == "__main__":
    unittest.main()
