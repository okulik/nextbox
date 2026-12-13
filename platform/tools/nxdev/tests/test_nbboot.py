# SPDX-License-Identifier: MIT
"""Tests of the Pi loader nbboot.py and the payload format nbpl.h.

In process: a FakeSpi over FakeNext, with a Next model (NextModel, on FakeNext.on_sram_write) that feeds the ring as
the app does; tmp and proc are temp folders (proc/<pid>/exe symlinks); popen, kill and the clock are fakes.
Through the stage-1 line: sh runs NBB_LINE_A + address + NBB_LINE_B with a fake spidev module that serves a pickled
FakeNext (stage1_env, run_line). Helpers here are reused by test_nbpack (T3).
"""
import ast
import contextlib
import fcntl
import hashlib
import lzma
import os
import pickle
import random
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import unittest
import zlib
from unittest import mock

import nbboot
from fakenext import FakeNext
from pidbg import page_phys

HERE = os.path.dirname(os.path.abspath(__file__))
NXDEV = os.path.dirname(HERE)
NBPL_H = os.path.join(NXDEV, "..", "..", "proto", "nbpl.h")
NBBOOT_PY = os.path.join(NXDEV, "nbboot.py")
FWID = "testfw"
VER = "v1.2.3-4-gabc.d_e"
BASE = page_phys(100)
RING = [101, 102, 103, 104]
XZ_FILTERS = [{"id": lzma.FILTER_LZMA2, "preset": 9 | lzma.PRESET_EXTREME, "dict_size": 1 << 20}]

# The Global Constraints, verbatim: every constant nbpl.h must define, with its value.
EXPECTED = {
    "NBPL_MAGIC": "NBPL", "NBPL_H_FMT": 4, "NBPL_FMT": 1, "NBPL_H_COMP": 5, "NBPL_COMP_XZ": 1, "NBPL_COMP_GZ": 2,
    "NBPL_H_FWID": 8, "NBPL_H_VER": 16, "NBPL_VER_LEN": 32, "NBPL_H_S2LEN": 48, "NBPL_S2_MAX": 4000,
    "NBPL_H_ZLEN": 52, "NBPL_H_BINLEN": 56, "NBPL_H_SHA": 64, "NBPL_HDR": 128,
    "NBB_MAGIC": "NBBT", "NBB_S2": 4, "NBB_S1_READ": 4005, "NBB_HDR": 0x1000, "NBB_RING_N": 0x1080,
    "NBB_RING": 0x1081, "NBB_RING_MAX": 8, "NBB_RING_WANT": 4, "NBB_FILLED": 0x1090, "NBB_CHUNKS": 0x1091,
    "NBB_TAKEN": 0x10A0, "NBB_STATE": 0x10A1, "NBB_ERR": 0x10A2, "NBB_CHUNK": 8192, "NBB_PAGE0": 0x040000,
    "NBB_ST_RUN": 1, "NBB_ST_NEED": 2, "NBB_ST_HAVE": 3, "NBB_ST_UNPACK": 4, "NBB_ST_START": 5, "NBB_ST_DONE": 6,
    "NBB_E_PY": 1, "NBB_E_NOLZMA": 2, "NBB_E_OLD": 3, "NBB_E_SPI": 4, "NBB_E_STALL": 5, "NBB_E_DAMAGED": 6,
    "NBB_E_START": 7, "NBB_E_TMP": 8, "NBB_E_FORMAT": 9, "NBB_E_SHELL": 127,
    "NBB_E_NOUART": 101, "NBB_E_SPIOFF": 102, "NBB_E_NOMEM": 103, "NBB_E_FILE": 104, "NBB_E_NOREPLY": 105,
    "NBB_E_NOATTACH": 106, "NBB_E_NSTALL": 107,
    "NBB_T_PROMPT_S": 2, "NBB_T_RETRY_S": 2, "NBB_T_SILENT_S": 60, "NBB_T_REPLY_S": 90, "NBB_T_ATTACH_S": 10,
    "NBB_T_NSTALL_S": 15, "NBB_T_PSTALL_S": 10, "NBB_T_ALIVE_S": 1, "NBB_T_KILL_S": 3,
    "NBB_SPI_HZ": 2000000, "NBB_XFER_MAX": 4096,
    "NBB_NEXTSPI": "/opt/nextpi/bin/nextspi", "NBB_SPI_LOCK": "/run/nextspi.lock",
    "NBB_DEV_EXE": "/opt/nextbox/nextboxd", "NBB_DAEMON_LOCK": "/run/nextboxd.lock",
}

# nbboot.py's module constants and the nbpl.h names they equal.
PY_NAMES = {
    "HDR": "NBB_HDR", "RING_N": "NBB_RING_N", "RING": "NBB_RING", "FILLED": "NBB_FILLED", "CHUNKS": "NBB_CHUNKS",
    "TAKEN": "NBB_TAKEN", "STATE": "NBB_STATE", "ERR": "NBB_ERR", "CHUNK": "NBB_CHUNK", "S2_MAX": "NBPL_S2_MAX",
    "ST_RUN": "NBB_ST_RUN", "ST_NEED": "NBB_ST_NEED", "ST_HAVE": "NBB_ST_HAVE", "ST_UNPACK": "NBB_ST_UNPACK",
    "ST_START": "NBB_ST_START", "ST_DONE": "NBB_ST_DONE",
    "E_PY": "NBB_E_PY", "E_NOLZMA": "NBB_E_NOLZMA", "E_OLD": "NBB_E_OLD", "E_SPI": "NBB_E_SPI",
    "E_STALL": "NBB_E_STALL", "E_DAMAGED": "NBB_E_DAMAGED", "E_START": "NBB_E_START", "E_TMP": "NBB_E_TMP",
    "E_FORMAT": "NBB_E_FORMAT",
}

# The line of the Global Constraints, as the shell receives it.
LINE = ('(test -x /opt/nextpi/bin/nextspi||exit 3;exec python3 -c "import spidev,fcntl;s=spidev.SpiDev();'
        's.open(0,0);s.mode=0;B=<ADDR>;l=open(\\"/run/nextspi.lock\\",\\"w\\");fcntl.flock(l,2);'
        'd=bytes(s.xfer2([167,B>>16,B>>8&255,B&255,15,165]+[0]*4006,2000000))[7:];fcntl.flock(l,8);'
        'd[:4]==b\\"NBBT\\" or exit(4);exec(d[4:d.index(0,4)],dict(B=B,s=s,__name__=\\"__main__\\"))");echo NB-E$?')


def nbpl():
    """nbpl.h's #defines: {name: int or str}; string macros (also split over continued lines) are C-unescaped."""
    with open(NBPL_H) as f:
        text = f.read().replace("\\\n", " ")
    out = {}
    for m in re.finditer(r"^#define\s+(\w+)\s+(.*)$", text, re.M):
        name, val = m.group(1), re.sub(r"/\*.*?\*/", "", m.group(2)).strip()
        if val.startswith('"'):
            parts = re.findall(r'"((?:[^"\\]|\\.)*)"', val)
            out[name] = "".join(parts).encode().decode("unicode_escape")
        elif val:
            out[name] = int(re.sub(r"[UL]+$", "", val), 0)
    return out


def make_payload(binary, fwid=FWID, ver=VER, comp=1, fmt=1, sha=None, loader=b"", z=None):
    """(header, compressed): a payload header made from nbpl.h's offsets, and the compressed binary."""
    c = nbpl()
    if z is None:
        if comp == 2:
            o = zlib.compressobj(9, zlib.DEFLATED, 31)
            z = o.compress(binary) + o.flush()
        else:
            z = lzma.compress(binary, format=lzma.FORMAT_XZ, check=lzma.CHECK_CRC32, filters=XZ_FILTERS)
    h = bytearray(c["NBPL_HDR"])
    h[0:4] = c["NBPL_MAGIC"].encode()
    h[c["NBPL_H_FMT"]] = fmt
    h[c["NBPL_H_COMP"]] = comp
    fw = fwid.encode() if isinstance(fwid, str) else fwid
    h[c["NBPL_H_FWID"]:c["NBPL_H_FWID"] + len(fw)] = fw
    v = ver.encode() if isinstance(ver, str) else ver
    h[c["NBPL_H_VER"]:c["NBPL_H_VER"] + len(v)] = v
    h[c["NBPL_H_S2LEN"]:c["NBPL_H_S2LEN"] + 2] = len(loader).to_bytes(2, "little")
    h[c["NBPL_H_ZLEN"]:c["NBPL_H_ZLEN"] + 4] = len(z).to_bytes(4, "little")
    h[c["NBPL_H_BINLEN"]:c["NBPL_H_BINLEN"] + 4] = len(binary).to_bytes(4, "little")
    h[c["NBPL_H_SHA"]:c["NBPL_H_SHA"] + 32] = sha or hashlib.sha256(binary).digest()
    return bytes(h), z


def test_binary(n=45000, seed=1):
    """Hard to compress, so the xz stream takes 6 chunks: the ring of 4 wraps."""
    return random.Random(seed).randbytes(n)


test_binary.__test__ = False


class NextModel:
    """The app's side of the boot page: stages it (the header copy, the ring, CHUNKS, the loader, NBBT last), then
    puts chunk i into ring page i mod N while FILLED - TAKEN < N, once STATE says 2 and each time TAKEN moves.
    `stop`: no chunk after that many. Records every STATE value written. Picklable (stage1_env)."""

    def __init__(self, fake, hdr, z, loader=b"", base=BASE, ring=RING, stop=None, magic=b"NBBT"):
        self.fake, self.base, self.z, self.ring, self.stop = fake, base, z, list(ring), stop
        self.chunks = -(-len(z) // 8192)
        self.filled = 0
        self.states = []
        self.ring_reads = 0
        s, b = fake.sram, base
        s[b:b + 0x2000] = bytes(0x2000)
        s[b + 4:b + 4 + len(loader) + 1] = loader + b"\0"
        s[b + 0x1000:b + 0x1080] = hdr
        s[b + 0x1080] = len(self.ring)
        s[b + 0x1081:b + 0x1081 + len(self.ring)] = bytes(self.ring)
        s[b + 0x1091:b + 0x1093] = self.chunks.to_bytes(2, "little")
        s[b:b + 4] = magic
        fake.on_sram_write = self

    def __call__(self, addr, data):
        if addr == self.base + 0x10A1:
            self.states.append(data[0])
        if (addr == self.base + 0x10A1 and data[0] == 2) or addr == self.base + 0x10A0:
            self.feed()

    def feed(self):
        s, n = self.fake.sram, len(self.ring)
        if 2 not in self.states:
            return
        while (self.filled < self.chunks and (self.filled - s[self.base + 0x10A0]) % 256 < n
               and (self.stop is None or self.filled < self.stop)):
            a = page_phys(self.ring[self.filled % n])
            c = self.z[self.filled * 8192:(self.filled + 1) * 8192]
            s[a:a + 8192] = c + bytes(8192 - len(c))
            self.filled += 1
            s[self.base + 0x1090] = self.filled & 255


class FakeSpi:
    """spidev over FakeNext: records each transfer's length, speed and whether `lock` was held at the time."""

    def __init__(self, fake, lock):
        self.fake, self.lock, self.log = fake, lock, []

    def xfer2(self, tx, speed):
        with open(self.lock, "a") as f:
            try:
                fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
                held = False
                fcntl.flock(f, fcntl.LOCK_UN)
            except BlockingIOError:
                held = True
        self.log.append((len(tx), speed, held, bytes(tx[:6])))
        return list(self.fake(bytes(tx)))


class FakeClock:
    def __init__(self):
        self.t = 1000.0

    def __call__(self):
        return self.t

    def sleep(self, d):
        self.t += d


class FakeProc:
    """Popen stand-in: poll() gives `rc` (None: still running)."""

    def __init__(self, rc):
        self.rc = rc

    def poll(self):
        return self.rc


class LoaderCase(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.dir, True)
        self.tmp = os.path.join(self.dir, "tmp")
        self.proc = os.path.join(self.dir, "proc")
        os.mkdir(self.tmp)
        os.mkdir(self.proc)
        os.mkdir(os.path.join(self.proc, "sys"))                # not a pid
        self.lock = os.path.join(self.dir, "nextspi.lock")
        self.dev = os.path.join(self.dir, "opt", "nextboxd")
        self.fake = FakeNext()
        self.fake.frames = None
        self.spi = FakeSpi(self.fake, self.lock)
        self.clock = FakeClock()
        self.popens = []
        self.kills = []
        self.stubborn = set()
        self.rc = None
        self.bin = test_binary()
        self.path = os.path.join(self.tmp, "nextboxd-%s-%s" % (FWID, VER))

    def stage(self, fwid=FWID, ver=VER, comp=1, fmt=1, sha=None, z=None, **kw):
        hdr, self.z = make_payload(self.bin, fwid, ver, comp, fmt, sha, z=z)
        self.model = NextModel(self.fake, hdr, self.z, **kw)
        return self.model

    def popen(self, args, **kw):
        self.popens.append((args, kw))
        return FakeProc(self.rc)

    def kill(self, pid, sig):
        self.kills.append((pid, sig, self.clock()))
        if sig == signal.SIGKILL or pid not in self.stubborn:
            shutil.rmtree(os.path.join(self.proc, str(pid)), True)

    def running(self, pid, exe):
        os.mkdir(os.path.join(self.proc, str(pid)))
        os.symlink(exe, os.path.join(self.proc, str(pid), "exe"))

    def run_loader(self, **kw):
        args = dict(tmp=self.tmp, proc=self.proc, dev_exe=self.dev, lock=self.lock, popen=self.popen,
                    clock=self.clock, sleep=self.clock.sleep, kill=self.kill)
        args.update(kw)
        return nbboot.run(self.spi, BASE, **args)

    def sram(self, off):
        return self.fake.sram[BASE + off]

    def ring_reads(self):
        lo, hi = page_phys(min(RING)), page_phys(max(RING)) + 0x2000
        return [t for t in self.spi.log if t[3][0] == 0xA7 and lo <= int.from_bytes(t[3][1:4]) < hi]

    def assert_started(self):
        self.assertEqual(len(self.popens), 1)
        args, kw = self.popens[0]
        self.assertEqual(args, [self.path])
        self.assertTrue(kw["start_new_session"])
        self.assertTrue(kw["close_fds"])
        self.assertEqual(kw["stdin"], subprocess.DEVNULL)
        self.assertEqual(kw["stderr"], subprocess.STDOUT)
        self.assertEqual(kw["stdout"].name, os.path.join(self.tmp, "nextboxd-%s.log" % FWID))

    def left_in_tmp(self):
        return sorted(os.listdir(self.tmp))


class TestFormat(unittest.TestCase):
    def test_constants_match_nbpl_h(self):
        c = nbpl()
        for name, want in EXPECTED.items():
            self.assertEqual(c.get(name), want, name)
        for py, cname in PY_NAMES.items():
            self.assertEqual(getattr(nbboot, py), c[cname], py)
        self.assertEqual(c["NBPL_H_FWID"] + 8, c["NBPL_H_VER"])          # SLNX_FWID_LEN
        self.assertEqual(c["NBB_S2"] + c["NBPL_S2_MAX"] + 1, c["NBB_S1_READ"])
        self.assertLessEqual(c["NBB_S1_READ"] + 7, c["NBB_XFER_MAX"])
        self.assertEqual(nbboot.run.__defaults__[:4],
                         ("/tmp", "/proc", c["NBB_DEV_EXE"], c["NBB_SPI_LOCK"]))

    def test_nbpl_h_has_no_apostrophe(self):
        with open(NBPL_H, "rb") as f:
            self.assertNotIn(b"'", f.read())

    def test_line_is_the_global_constraints_line(self):
        c = nbpl()
        self.assertEqual(c["NBB_LINE_A"] + "<ADDR>" + c["NBB_LINE_B"], LINE)
        s1 = c["NBB_S1_READ"]
        self.assertIn("15,165]+[0]*%d," % (s1 + 1), LINE)
        self.assertEqual(s1, 15 << 8 | 165)
        self.assertEqual(LINE.count(c["NBB_NEXTSPI"]), 1)
        self.assertEqual(LINE.count(c["NBB_SPI_LOCK"]), 1)


class TestLoader(LoaderCase):
    def test_fresh_transfer_writes_binary_and_starts(self):
        m = self.stage()
        self.assertGreater(m.chunks, len(RING))                    # the ring wraps
        self.assertEqual(self.run_loader(), 0)
        with open(self.path, "rb") as f:
            self.assertEqual(f.read(), self.bin)
        self.assertEqual(os.stat(self.path).st_mode & 0o777, 0o755)
        self.assertEqual(m.states, [1, 2, 4, 5, 6])
        self.assertEqual(self.sram(0x10A1), 6)
        self.assertEqual(self.sram(0x10A2), 0)
        self.assertEqual(self.sram(0x10A0), m.chunks)
        self.assert_started()
        self.assertEqual(self.left_in_tmp(), sorted([os.path.basename(self.path), "nextboxd-%s.log" % FWID]))

    def test_gzip_payload(self):
        self.stage(comp=2)
        self.assertEqual(self.run_loader(), 0)
        with open(self.path, "rb") as f:
            self.assertEqual(f.read(), self.bin)

    def test_ring_of_one(self):
        m = self.stage(ring=[101])
        self.assertEqual(self.run_loader(), 0)
        self.assertEqual(m.filled, m.chunks)
        with open(self.path, "rb") as f:
            self.assertEqual(f.read(), self.bin)

    def test_skip_when_binary_matches(self):
        with open(self.path, "wb") as f:
            f.write(self.bin)
        os.chmod(self.path, 0o755)
        m = self.stage()
        self.assertEqual(self.run_loader(), 0)
        self.assertEqual(self.ring_reads(), [])
        self.assertEqual(m.filled, 0)
        self.assertEqual(m.states, [1, 3, 5, 6])
        self.assert_started()

    def test_present_with_wrong_hash_is_replaced(self):
        with open(self.path, "wb") as f:
            f.write(b"stale")
        m = self.stage()
        self.assertEqual(self.run_loader(), 0)
        self.assertIn(2, m.states)
        with open(self.path, "rb") as f:
            self.assertEqual(f.read(), self.bin)

    def test_hash_mismatch_exit_6_and_no_binary(self):
        self.stage(sha=bytes(32))
        self.assertEqual(self.run_loader(), 6)
        self.assertEqual(self.left_in_tmp(), [])
        self.assertEqual(self.sram(0x10A2), 6)
        self.assertEqual(self.popens, [])

    def test_lzma_error_exit_6(self):
        _, z = make_payload(self.bin)
        bad = bytearray(z)
        bad[len(bad) // 2] ^= 0x55
        self.stage(z=bytes(bad))
        self.assertEqual(self.run_loader(), 6)
        self.assertEqual(self.left_in_tmp(), [])
        self.assertEqual(self.popens, [])

    def test_truncated_stream_exit_6(self):
        _, z = make_payload(self.bin)
        self.stage(z=z[:-100])
        self.assertEqual(self.run_loader(), 6)
        self.assertEqual(self.left_in_tmp(), [])

    def test_partial_never_renamed(self):
        self.stage(stop=3)
        t0 = self.clock()
        self.assertEqual(self.run_loader(), 5)
        self.assertFalse(os.path.exists(self.path))
        self.assertEqual(self.left_in_tmp(), [])
        self.assertGreaterEqual(self.clock() - t0, 10)

    def test_stall_exit_5(self):
        m = self.stage(stop=3)
        self.assertEqual(self.run_loader(), 5)
        self.assertEqual(self.sram(0x10A0), 3)
        self.assertEqual(self.sram(0x10A2), 5)
        self.assertEqual(m.states, [1, 2])
        self.assertEqual(self.popens, [])

    def test_ours_running_by_hash_only(self):
        with open(self.path, "wb") as f:
            f.write(self.bin)
        os.chmod(self.path, 0o755)
        self.running(77, self.path)
        m = self.stage()
        self.assertEqual(self.run_loader(), 0)                  # this path, this hash: left running
        self.assertEqual(self.popens, [])
        self.assertEqual(self.kills, [])
        self.assertEqual(self.ring_reads(), [])
        self.assertEqual(m.states, [1, 6])
        with open(self.path, "wb") as f:                        # the same path, another hash
            f.write(b"another build")
        m = self.stage()
        self.assertEqual(self.run_loader(), 0)
        self.assertEqual([k[:2] for k in self.kills], [(77, signal.SIGTERM)])
        self.assertEqual(m.states, [1, 2, 4, 5, 6])
        with open(self.path, "rb") as f:
            self.assertEqual(f.read(), self.bin)
        self.assert_started()

    def test_dev_service_left_alone(self):
        self.running(55, self.dev)
        m = self.stage()
        self.assertEqual(self.run_loader(), 0)
        self.assertEqual(self.kills, [])
        self.assertEqual(self.popens, [])
        self.assertEqual(self.ring_reads(), [])
        self.assertEqual(m.states, [1, 6])
        self.assertEqual(self.sram(0x10A1), 6)

    def test_older_release_killed_and_removed(self):
        old = os.path.join(self.tmp, "nextboxd-%s-old" % FWID)
        other = os.path.join(self.tmp, "nextboxd-otherfw-9")
        for p in (old, other):
            with open(p, "wb") as f:
                f.write(b"old")
        self.running(88, old)
        self.running(89, other)
        self.running(90, "/usr/bin/python3")
        self.stubborn.add(88)
        self.stage()
        self.assertEqual(self.run_loader(), 0)
        sigs = [(p, s) for p, s, _ in self.kills]
        self.assertEqual(sorted(sigs), sorted([(88, signal.SIGTERM), (89, signal.SIGTERM), (88, signal.SIGKILL)]))
        t_term = [t for p, s, t in self.kills if p == 88 and s == signal.SIGTERM][0]
        t_kill = [t for p, s, t in self.kills if p == 88 and s == signal.SIGKILL][0]
        self.assertGreaterEqual(t_kill - t_term, 3)
        self.assertLess(t_kill - t_term, 3.5)
        self.assertFalse(os.path.exists(old))
        self.assertFalse(os.path.exists(other))
        self.assertTrue(os.path.isdir(os.path.join(self.proc, "90")))
        self.assert_started()

    def test_old_binaries_of_this_fwid_removed(self):
        keep = os.path.join(self.tmp, "nextboxd-otherfw-1")
        gone = [os.path.join(self.tmp, "nextboxd-%s-%s" % (FWID, v)) for v in ("v0.1", "v0.2.part")]
        for p in gone + [keep]:
            with open(p, "wb") as f:
                f.write(b"x")
        self.stage()
        self.assertEqual(self.run_loader(), 0)
        self.assertEqual(self.left_in_tmp(), sorted([os.path.basename(self.path), os.path.basename(keep),
                                                     "nextboxd-%s.log" % FWID]))

    def test_start_failure_exit_7(self):
        self.rc = 1
        m = self.stage()
        self.assertEqual(self.run_loader(), 7)
        self.assertEqual(m.states[-1], 5)
        self.assertEqual(self.sram(0x10A2), 7)

    def test_start_oserror_exit_7_and_noexec_exit_8(self):
        for exc, code in ((OSError(8, "Exec format error"), 7), (PermissionError(13, "noexec"), 8)):
            with self.subTest(code=code):
                self.stage()

                def popen(*a, exc=exc, **kw):
                    raise exc
                self.assertEqual(self.run_loader(popen=popen), code)

    def test_tmp_unwritable_exit_8(self):
        self.stage()
        self.assertEqual(self.run_loader(tmp=os.path.join(self.dir, "missing")), 8)
        self.assertEqual(self.popens, [])

    def test_unknown_format_exit_9(self):
        cases = {"fmt": dict(fmt=2), "comp": dict(comp=3), "fwid": dict(fwid="../x"), "fwid dash": dict(fwid="a-b"),
                 "empty fwid": dict(fwid=""), "version": dict(ver="1/2"), "empty version": dict(ver="")}
        for name, kw in cases.items():
            with self.subTest(name):
                m = self.stage(**kw)
                self.assertEqual(self.run_loader(), 9)
                self.assertEqual(m.states, [1])
                self.assertEqual(self.sram(0x10A2), 9)
        with self.subTest("magic"):
            self.stage()
            self.fake.sram[BASE + 0x1000] = ord("X")
            self.assertEqual(self.run_loader(), 9)
        with self.subTest("ring"):
            self.stage()
            self.fake.sram[BASE + 0x1080] = 0
            self.assertEqual(self.run_loader(), 9)
        self.assertEqual(self.popens, [])

    def test_no_lzma_exit_2(self):
        self.running(88, os.path.join(self.tmp, "nextboxd-%s-old" % FWID))
        self.stage()
        with mock.patch.dict(sys.modules, {"lzma": None}):
            self.assertEqual(self.run_loader(), 2)
        self.assertEqual(self.kills, [])                       # nothing stopped when nothing can replace it

    def test_unmapped_exception_exit_1(self):
        self.stage()
        real = self.spi.xfer2

        def xfer2(tx, speed):                                  # the second ring read fails, once
            if tx[0] == 0xA7 and len(self.ring_reads()) == 1 and not hasattr(self, "failed"):
                self.failed = True
                raise RuntimeError("SPI gone")
            return real(tx, speed)
        self.spi.xfer2 = xfer2
        self.assertEqual(self.run_loader(), 1)
        self.assertEqual(self.left_in_tmp(), [])               # the .part removed
        self.assertEqual(self.sram(0x10A2), 1)
        self.assertEqual(self.popens, [])

    def test_every_transaction_locked_at_2mhz(self):
        self.stage()
        self.assertEqual(self.run_loader(), 0)
        self.assertTrue(self.spi.log)
        for _n, speed, held, _ in self.spi.log:
            self.assertEqual(speed, 2000000)
            self.assertTrue(held)
        with open(self.lock, "a") as f:
            fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)        # released at the end

    def test_transfers_at_most_4096(self):
        self.stage()
        self.assertEqual(self.run_loader(), 0)
        self.assertLessEqual(max(n for n, *_ in self.spi.log), 4096)
        sizes = [min(8192, len(self.z) - i * 8192) for i in range(self.model.chunks)]
        self.assertEqual(len(self.ring_reads()), sum(-(-m // 4089) for m in sizes))   # 4,089 data bytes a read


# --- the stage-1 line, run by sh with a fake spidev module ---

FAKE_SPIDEV = '''\
import atexit, os, pickle
class SpiDev:
    mode = None
    def open(self, bus, dev):
        assert (bus, dev) == (0, 0)
        self.path = os.environ["FAKE_NEXT"]
        with open(self.path, "rb") as f:
            self.fake = pickle.load(f)
        atexit.register(self.save)
    def save(self):
        with open(self.path, "wb") as f:
            pickle.dump(self.fake, f)
    def xfer2(self, tx, speed):
        assert len(tx) <= 4096 and speed == 2000000 and self.mode == 0
        return list(self.fake(bytes(tx)))
'''


def stage1_env(d):
    """An environment for run_line in folder d: a fake spidev module and a python3 shim first on PATH."""
    os.makedirs(os.path.join(d, "py"), exist_ok=True)
    os.makedirs(os.path.join(d, "bin"), exist_ok=True)
    with open(os.path.join(d, "py", "spidev.py"), "w") as f:
        f.write(FAKE_SPIDEV)
    shim = os.path.join(d, "bin", "python3")
    with open(shim, "w") as f:
        f.write('#!/bin/sh\nexec "%s" "$@"\n' % sys.executable)
    os.chmod(shim, 0o755)
    env = dict(os.environ)
    env["PATH"] = os.path.join(d, "bin") + os.pathsep + env.get("PATH", "")
    env["PYTHONPATH"] = os.pathsep.join([os.path.join(d, "py"), NXDEV, HERE])
    env["FAKE_NEXT"] = os.path.join(d, "next.pickle")
    return env


def run_line(d, fake, nextspi=None, lock=None, base=BASE):
    """Run the stage-1 line of nbpl.h with sh in folder d against `fake` (saved and reloaded around the run).
    nextspi / lock: replace the line's paths (each must occur exactly once). Returns (the CompletedProcess, the
    FakeNext after)."""
    c = nbpl()
    line = c["NBB_LINE_A"] + str(base) + c["NBB_LINE_B"]
    for old, new in ((c["NBB_NEXTSPI"], nextspi), (c["NBB_SPI_LOCK"], lock)):
        if new is not None:
            assert line.count(old) == 1, old
            line = line.replace(old, new)
    env = stage1_env(d)
    with open(env["FAKE_NEXT"], "wb") as f:
        pickle.dump(fake, f)
    r = subprocess.run(["/bin/sh", "-c", line], env=env, cwd=d, capture_output=True, text=True, timeout=120)
    with open(env["FAKE_NEXT"], "rb") as f:
        return r, pickle.load(f)


def loader_for_line(src, tmp, proc, lock):
    """The loader text with run()'s default tmp, proc and lock replaced (each found exactly once, in either quote)."""
    for old, new in (("/tmp", tmp), ("/proc", proc), ("/run/nextspi.lock", lock)):
        n = 0
        for q in "\"'":
            n += src.count(q + old + q)
            src = src.replace(q + old + q, q + new + q)
        assert n == 1, old
    return src


def quick_minify(src):
    """Docstrings dropped, then ast.unparse: what T3's nbpack.minify does (comments go with the parse)."""
    t = ast.parse(src)
    for node in ast.walk(t):
        body = getattr(node, "body", None)
        if (isinstance(body, list) and body and isinstance(body[0], ast.Expr)
                and isinstance(body[0].value, ast.Constant) and isinstance(body[0].value.value, str)):
            node.body = body[1:] or [ast.Pass()]
    return ast.unparse(t)


def fresh_via_line(test, src):
    """test_nbboot's fresh transfer through the stage-1 line, the loader given as minified text (at most 4,000
    bytes). The binary is a shell script that writes its pid and sleeps, so the start check passes; it is
    stopped after. Returns the CompletedProcess."""
    d = tempfile.mkdtemp(dir="/tmp" if os.path.isdir("/tmp") else None)
    test.addCleanup(shutil.rmtree, d, True)
    tmp, proc, lock = (os.path.join(d, x) for x in ("tmp", "proc", "l"))
    os.mkdir(tmp)
    os.mkdir(proc)
    pidf = os.path.join(d, "pid")
    binary = ("#!/bin/sh\necho $$ >%s\nexec sleep 5\n#%s\n" % (pidf, test_binary(20000).hex())).encode()
    loader = loader_for_line(src, tmp, proc, lock).encode()
    test.assertLessEqual(len(loader), 4000)
    fake = FakeNext()
    fake.frames = None
    hdr, z = make_payload(binary, loader=loader)
    m = NextModel(fake, hdr, z, loader=loader)
    r, after = run_line(d, fake, nextspi="/bin/sh", lock=lock)
    if os.path.exists(pidf):
        with open(pidf) as f, contextlib.suppress(OSError, ValueError):
            os.kill(int(f.read()), signal.SIGTERM)
    test.assertTrue(r.stdout.endswith("NB-E0\n"), r.stdout + r.stderr)
    with open(os.path.join(tmp, "nextboxd-%s-%s" % (FWID, VER)), "rb") as f:
        test.assertEqual(f.read(), binary)
    test.assertGreater(m.chunks, 1)
    test.assertEqual(after.sram[BASE + 0x10A1], 6)
    test.assertEqual(after.on_sram_write.states, [1, 2, 4, 5, 6])
    test.assertEqual(after.on_sram_write.filled, m.chunks)
    return r


class TestStage1(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.dir, True)
        self.lock = os.path.join(self.dir, "nextspi.lock")

    def boot(self, loader, magic=b"NBBT"):
        fake = FakeNext()
        fake.frames = None
        NextModel(fake, bytes(128), b"", loader=loader, magic=magic)
        return fake

    def test_stage1_line_runs_loader(self):
        marker = os.path.join(self.dir, "marker")
        loader = ('open(%r,"w").write("%%d %%s %%s" %% (B, type(s).__name__, __name__))' % marker).encode()
        r, _ = run_line(self.dir, self.boot(loader), nextspi="/bin/sh", lock=self.lock)
        self.assertTrue(r.stdout.endswith("NB-E0\n"), r.stdout + r.stderr)
        with open(marker) as f:
            self.assertEqual(f.read(), "%d SpiDev __main__" % BASE)

    def test_stage1_loader_exit_code_reaches_the_reply(self):
        r, _ = run_line(self.dir, self.boot(b"raise SystemExit(7)"), nextspi="/bin/sh", lock=self.lock)
        self.assertTrue(r.stdout.endswith("NB-E7\n"), r.stdout + r.stderr)

    @unittest.skipIf(os.path.exists("/opt/nextpi/bin/nextspi"), "this host has nextspi")
    def test_stage1_line_exit_3_without_nextspi(self):
        r, _ = run_line(self.dir, self.boot(b"pass"), lock=self.lock)
        self.assertTrue(r.stdout.endswith("NB-E3\n"), r.stdout + r.stderr)

    def test_stage1_bad_magic_exit_4(self):
        r, _ = run_line(self.dir, self.boot(b"pass", magic=b"NBBX"), nextspi="/bin/sh", lock=self.lock)
        self.assertTrue(r.stdout.endswith("NB-E4\n"), r.stdout + r.stderr)

    def test_minified_loader_fits(self):
        with open(NBBOOT_PY) as f:
            self.assertLessEqual(len(quick_minify(f.read()).encode()), nbpl()["NBPL_S2_MAX"])

    def test_stage1_line_runs_nbboot(self):
        with open(NBBOOT_PY) as f:
            fresh_via_line(self, quick_minify(f.read()))

if __name__ == "__main__":
    unittest.main()
