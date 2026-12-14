# SPDX-License-Identifier: MIT
"""Tests of the Pi loader nbboot.py and the payload format nbpl.h.

In process: a FakeSpi over FakeNext, with a Next model (NextModel, on FakeNext.on_sram_write) that feeds the ring as
the app does; the install folder (home), tmp and proc are temp folders (proc/<pid>/exe symlinks), mounts a temp file;
popen, call (the persist), sync, kill and the clock are fakes.
Through the stage-1 line: sh runs NBB_LINE_A + address + NBB_LINE_B with a fake spidev module that serves a pickled
FakeNext (stage1_env, run_line). Helpers here are reused by test_nbpack; the loader is minified by nbpack.minify.
"""
import contextlib
import fcntl
import hashlib
import inspect
import lzma
import os
import pickle
import random
import re
import shutil
import signal
import stat
import subprocess
import sys
import tempfile
import unittest
import zlib
from unittest import mock

import nbboot
import nbpack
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
    "NBPL_H_ZLEN": 52, "NBPL_H_BINLEN": 56, "NBPL_H_APPCRC": 60, "NBPL_H_SHA": 64, "NBPL_HDR": 128,
    "NBB_MAGIC": "NBBT", "NBB_S2": 4, "NBB_S1_READ": 4005, "NBB_HDR": 0x1000, "NBB_RING_N": 0x1080,
    "NBB_RING": 0x1081, "NBB_RING_MAX": 8, "NBB_RING_WANT": 4, "NBB_FILLED": 0x1090, "NBB_CHUNKS": 0x1091,
    "NBB_TAKEN": 0x10A0, "NBB_STATE": 0x10A1, "NBB_ERR": 0x10A2, "NBB_RO": 0x10A3, "NBB_CHUNK": 8192,
    "NBB_PAGE0": 0x040000,
    "NBB_ST_RUN": 1, "NBB_ST_NEED": 2, "NBB_ST_HAVE": 3, "NBB_ST_UNPACK": 4, "NBB_ST_START": 5, "NBB_ST_DONE": 6,
    "NBB_ST_SAVE": 7,
    "NBB_E_PY": 1, "NBB_E_NOLZMA": 2, "NBB_E_OLD": 3, "NBB_E_SPI": 4, "NBB_E_STALL": 5, "NBB_E_DAMAGED": 6,
    "NBB_E_START": 7, "NBB_E_WRITE": 8, "NBB_E_FORMAT": 9, "NBB_E_PERSIST": 10, "NBB_E_SHELL": 127,
    "NBB_E_NOUART": 101, "NBB_E_SPIOFF": 102, "NBB_E_NOMEM": 103, "NBB_E_FILE": 104, "NBB_E_NOREPLY": 105,
    "NBB_E_NOATTACH": 106, "NBB_E_NSTALL": 107,
    "NBB_T_PROMPT_S": 2, "NBB_T_RETRY_S": 2, "NBB_T_SILENT_S": 120, "NBB_T_REPLY_S": 90, "NBB_T_ATTACH_S": 10,
    "NBB_T_NSTALL_S": 15, "NBB_T_PSTALL_S": 10, "NBB_T_ALIVE_S": 1, "NBB_T_KILL_S": 3,
    "NBB_SPI_HZ": 2000000, "NBB_XFER_MAX": 4096,
    "NBB_RELEASE_DIR": "/opt/nextbox/release", "NBB_PERSIST": "/opt/nextpi/bin/nextpi-admin_persist",
    "NBB_PERSIST_DELETES": "/run/nextpi-persist-deletes",
    "NBB_NEXTSPI": "/opt/nextpi/bin/nextspi", "NBB_SPI_LOCK": "/run/nextspi.lock",
    "NBB_DEV_EXE": "/opt/nextbox/nextboxd", "NBB_DAEMON_LOCK": "/run/nextboxd.lock",
}
# The names nbpl.h must no longer define.
GONE = ("NBB_E_TMP",)

# nbboot.py's module constants and the nbpl.h names they equal.
PY_NAMES = {
    "H_FMT": "NBPL_H_FMT", "H_COMP": "NBPL_H_COMP", "H_FWID": "NBPL_H_FWID", "H_VER": "NBPL_H_VER",
    "H_ZLEN": "NBPL_H_ZLEN", "H_SHA": "NBPL_H_SHA", "COMP_GZ": "NBPL_COMP_GZ", "COMP_XZ": "NBPL_COMP_XZ",
    "FMT": "NBPL_FMT", "HDR_LEN": "NBPL_HDR", "VER_LEN": "NBPL_VER_LEN",
    "HDR": "NBB_HDR", "RING_N": "NBB_RING_N", "RING": "NBB_RING", "RING_MAX": "NBB_RING_MAX", "FILLED": "NBB_FILLED",
    "CHUNKS": "NBB_CHUNKS", "TAKEN": "NBB_TAKEN", "STATE": "NBB_STATE", "ERR": "NBB_ERR", "RO": "NBB_RO",
    "CHUNK": "NBB_CHUNK", "PAGE0": "NBB_PAGE0", "S2_MAX": "NBPL_S2_MAX", "SPI_HZ": "NBB_SPI_HZ",
    "XFER_MAX": "NBB_XFER_MAX", "T_PSTALL": "NBB_T_PSTALL_S", "T_ALIVE": "NBB_T_ALIVE_S", "T_KILL": "NBB_T_KILL_S",
    "ST_RUN": "NBB_ST_RUN", "ST_NEED": "NBB_ST_NEED", "ST_HAVE": "NBB_ST_HAVE", "ST_UNPACK": "NBB_ST_UNPACK",
    "ST_START": "NBB_ST_START", "ST_DONE": "NBB_ST_DONE", "ST_SAVE": "NBB_ST_SAVE",
    "E_PY": "NBB_E_PY", "E_NOLZMA": "NBB_E_NOLZMA", "E_OLD": "NBB_E_OLD", "E_SPI": "NBB_E_SPI",
    "E_STALL": "NBB_E_STALL", "E_DAMAGED": "NBB_E_DAMAGED", "E_START": "NBB_E_START", "E_WRITE": "NBB_E_WRITE",
    "E_FORMAT": "NBB_E_FORMAT", "E_PERSIST": "NBB_E_PERSIST",
}

# The line of the Global Constraints, as the shell receives it.
LINE = ('(test -x /opt/nextpi/bin/nextspi||exit 3;exec python3 -c "import spidev,fcntl,zlib;s=spidev.SpiDev();'
        's.open(0,0);s.mode=0;B=<ADDR>;l=open(\\"/run/nextspi.lock\\",\\"w\\");fcntl.flock(l,2);'
        'd=bytes(s.xfer2([167,B>>16,B>>8&255,B&255,15,165]+[0]*4006,2000000))[7:];fcntl.flock(l,8);'
        'd[:4]==b\\"NBBT\\" or exit(4);exec(zlib.decompress(d[4:]),dict(B=B,s=s,__name__=\\"__main__\\"))");'
        'echo NB-E$?')

# /proc/mounts: the owner's Pi (RW mode), and AlpineNext's RO overlay mode as nextpi-admin_persist tests it.
MOUNTS_RW = """\
proc /proc proc rw,nosuid,nodev,noexec,relatime 0 0
/dev/mmcblk0p2 / ext4 rw,relatime 0 0
tmpfs /run tmpfs rw,nosuid,nodev,size=87620k,nr_inodes=819200,mode=755 0 0
/dev/mmcblk0p1 /boot vfat ro,relatime,fmask=0022,dmask=0022 0 0
tmpfs /tmp tmpfs rw,nosuid,nodev,relatime 0 0
"""
MOUNTS_RO = """\
proc /proc proc rw,nosuid,nodev,noexec,relatime 0 0
/dev/mmcblk0p2 /media/root-ro ext4 ro,relatime 0 0
tmpfs /media/root-rw tmpfs rw,relatime 0 0
overlay / overlay rw,relatime,lowerdir=/media/root-ro,upperdir=/media/root-rw/root,workdir=/media/root-rw/work 0 0
tmpfs /tmp tmpfs rw,nosuid,nodev,relatime 0 0
"""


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


def pack_loader(text):
    """The loader as the payload and the boot page carry it: zlib, level 9, of the (minified) text."""
    return zlib.compress(text.encode() if isinstance(text, str) else text, 9)


def make_payload(binary, fwid=FWID, ver=VER, comp=1, fmt=1, sha=None, loader=b"", z=None, appcrc=0):
    """(header, compressed): a payload header made from nbpl.h's offsets, and the compressed binary. `loader` is the
    compressed loader (pack_loader)."""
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
    h[c["NBPL_H_APPCRC"]:c["NBPL_H_APPCRC"] + 4] = appcrc.to_bytes(4, "little")
    h[c["NBPL_H_SHA"]:c["NBPL_H_SHA"] + 32] = sha or hashlib.sha256(binary).digest()
    return bytes(h), z


def test_binary(n=45000, seed=1):
    """Hard to compress, so the xz stream takes 6 chunks: the ring of 4 wraps."""
    return random.Random(seed).randbytes(n)


test_binary.__test__ = False


def current_line(ver, binary):
    """The `current` file of an install: the version, the SHA-256 in hex, the file name, a newline."""
    return "%s %s nextboxd-%s\n" % (ver, hashlib.sha256(binary).hexdigest(), ver)


class NextModel:
    """The app's side of the boot page: stages it (the compressed loader, the header copy, the ring, CHUNKS, NBBT
    last), then puts chunk i into ring page i mod N while FILLED - TAKEN < N, once STATE says 2 and each time TAKEN
    moves. `stop`: no chunk after that many. Records every STATE value written. Picklable (stage1_env)."""

    def __init__(self, fake, hdr, z, loader=b"", base=BASE, ring=RING, stop=None, magic=b"NBBT"):
        self.fake, self.base, self.z, self.ring, self.stop = fake, base, z, list(ring), stop
        self.chunks = -(-len(z) // 8192)
        self.filled = 0
        self.states = []
        s, b = fake.sram, base
        s[b:b + 0x2000] = bytes(0x2000)
        s[b + 4:b + 4 + len(loader)] = loader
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


PERSIST = ("/fake/nextpi-admin_persist", "--yes")


class LoaderCase(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.dir, True)
        self.home = os.path.join(self.dir, "release")
        self.tmp = os.path.join(self.dir, "tmp")
        self.proc = os.path.join(self.dir, "proc")
        os.mkdir(self.tmp)
        os.mkdir(self.proc)
        os.mkdir(os.path.join(self.proc, "sys"))                # not a pid
        self.mounts = os.path.join(self.dir, "mounts")
        self.set_mounts(MOUNTS_RW)
        self.deletes = os.path.join(self.dir, "persist-deletes")
        self.lock = os.path.join(self.dir, "nextspi.lock")
        self.dev = os.path.join(self.dir, "opt", "nextboxd")
        self.fake = FakeNext()
        self.fake.frames = None
        self.spi = FakeSpi(self.fake, self.lock)
        self.clock = FakeClock()
        self.popens = []
        self.calls = []
        self.syncs = 0
        self.call_rc = 0
        self.kills = []
        self.stubborn = set()
        self.rc = None
        self.bin = test_binary()
        self.name = "nextboxd-%s" % VER
        self.path = os.path.join(self.home, self.name)
        self.current = os.path.join(self.home, "current")

    def set_mounts(self, text):
        with open(self.mounts, "w") as f:
            f.write(text)

    def stage(self, fwid=FWID, ver=VER, comp=1, fmt=1, sha=None, z=None, **kw):
        hdr, self.z = make_payload(self.bin, fwid, ver, comp, fmt, sha, z=z)
        self.model = NextModel(self.fake, hdr, self.z, **kw)
        return self.model

    def install(self, ver=VER, binary=None, line=None):
        """An earlier install in home: the binary and `current` (line: its text, default the right one)."""
        binary = self.bin if binary is None else binary
        os.makedirs(self.home, exist_ok=True)
        path = os.path.join(self.home, "nextboxd-%s" % ver)
        with open(path, "wb") as f:
            f.write(binary)
        os.chmod(path, 0o755)
        with open(self.current, "w") as f:
            f.write(current_line(ver, binary) if line is None else line)
        return path

    def old_folder(self):
        """A folder inside home as the earlier per-firmware layout left it: {path: bytes} of its files."""
        d = os.path.join(self.home, "otherfw")
        os.makedirs(d, exist_ok=True)
        files = {os.path.join(d, "nextboxd-otherfw-v0.5.99"): b"old layout", os.path.join(d, "current"): b"v0.5.99"}
        for p, b in files.items():
            with open(p, "wb") as f:
                f.write(b)
        os.chmod(os.path.join(d, "nextboxd-otherfw-v0.5.99"), 0o755)
        return files

    def assert_files(self, files):
        for p, b in files.items():
            with open(p, "rb") as f:
                self.assertEqual(f.read(), b, p)
        self.assertEqual(sorted(os.listdir(os.path.dirname(next(iter(files))))),
                         sorted(os.path.basename(p) for p in files))

    def popen(self, args, **kw):
        self.popens.append((args, kw))
        return FakeProc(self.rc)

    def call(self, args, **kw):
        self.calls.append((list(args), kw, self.listing(), self.read_current()))
        return self.call_rc

    def sync(self):
        self.syncs += 1

    def kill(self, pid, sig):
        self.kills.append((pid, sig, self.clock()))
        if sig == signal.SIGKILL or pid not in self.stubborn:
            shutil.rmtree(os.path.join(self.proc, str(pid)), True)

    def running(self, pid, exe):
        os.mkdir(os.path.join(self.proc, str(pid)))
        os.symlink(exe, os.path.join(self.proc, str(pid), "exe"))

    def run_loader(self, **kw):
        args = dict(home=self.home, tmp=self.tmp, proc=self.proc, mounts=self.mounts, dev_exe=self.dev,
                    lock=self.lock, persist=PERSIST, deletes=self.deletes, popen=self.popen, call=self.call,
                    sync=self.sync, clock=self.clock, sleep=self.clock.sleep, kill=self.kill)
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
        self.assertEqual(kw["stdout"].name, os.path.join(self.tmp, "nextboxd.log"))

    def assert_installed(self):
        with open(self.path, "rb") as f:
            self.assertEqual(f.read(), self.bin)
        self.assertEqual(os.stat(self.path).st_mode & 0o777, 0o755)
        self.assertEqual(self.read_current(), current_line(VER, self.bin))
        files = [n for n in self.listing() if not os.path.isdir(os.path.join(self.home, n))]
        self.assertEqual(files, sorted(["current", self.name]))           # folders inside home: assert_files

    def listing(self):
        return sorted(os.listdir(self.home)) if os.path.isdir(self.home) else []

    def read_current(self):
        with contextlib.suppress(OSError), open(self.current) as f:
            return f.read()

    def record_fs(self):
        """Records os.fsync (the file's inode, its size, a folder or not) and os.replace (the source's inode, the
        target's name), in order, while the real calls go on."""
        events = []
        real_fsync, real_replace = os.fsync, os.replace

        def fsync(fd):
            st = os.fstat(fd)
            events.append(("fsync", st.st_ino, st.st_size, stat.S_ISDIR(st.st_mode)))
            real_fsync(fd)

        def replace(src, dst, *a, **kw):
            events.append(("replace", os.stat(src).st_ino, os.path.basename(dst)))
            real_replace(src, dst, *a, **kw)
        for name, f in (("fsync", fsync), ("replace", replace)):
            p = mock.patch.object(os, name, f)
            p.start()
            self.addCleanup(p.stop)
        return events


class TestFormat(unittest.TestCase):
    def test_constants_match_nbpl_h(self):
        c = nbpl()
        for name, want in EXPECTED.items():
            self.assertEqual(c.get(name), want, name)
        for name in GONE:
            self.assertNotIn(name, c)
        for py, cname in PY_NAMES.items():
            self.assertEqual(getattr(nbboot, py), c[cname], py)
        self.assertEqual(c["NBPL_H_FWID"] + 8, c["NBPL_H_VER"])          # NBNX_FWID_LEN
        self.assertEqual(c["NBB_S2"] + c["NBPL_S2_MAX"] + 1, c["NBB_S1_READ"])
        self.assertLessEqual(c["NBB_S1_READ"] + 7, c["NBB_XFER_MAX"])
        self.assertEqual(c["NBB_ERR"] + 1, c["NBB_RO"])
        p = {k: v.default for k, v in inspect.signature(nbboot.run).parameters.items()}
        self.assertEqual(p["home"], c["NBB_RELEASE_DIR"])
        self.assertEqual((p["tmp"], p["proc"], p["mounts"]), ("/tmp", "/proc", "/proc/mounts"))
        self.assertEqual(p["dev_exe"], c["NBB_DEV_EXE"])
        self.assertEqual(p["lock"], c["NBB_SPI_LOCK"])
        self.assertEqual(p["persist"], (c["NBB_PERSIST"], "--yes"))
        self.assertEqual(p["deletes"], c["NBB_PERSIST_DELETES"])
        self.assertEqual((p["popen"], p["call"], p["sync"], p["kill"]),
                         (subprocess.Popen, subprocess.call, os.sync, os.kill))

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

    def test_zlib_ignores_the_zeros_after_the_loader(self):
        # stage 1 decompresses d[4:]: the compressed loader, then the rest of the 4,001 bytes, zeros
        text = b"x = 1\n" * 50
        z = pack_loader(text)
        self.assertEqual(zlib.decompress((z + bytes(4001))[:4001]), text)


class TestLoader(LoaderCase):
    def test_fresh_install_writes_binary_and_current(self):
        m = self.stage()
        self.assertGreater(m.chunks, len(RING))                    # the ring wraps
        self.assertEqual(self.run_loader(), 0)
        self.assertEqual(sorted(os.listdir(self.home)), ["current", "nextboxd-" + VER])
        with open(os.path.join(self.home, "current")) as f:
            self.assertEqual(f.read(), "%s %s nextboxd-%s\n" % (VER, hashlib.sha256(self.bin).hexdigest(), VER))
        self.assert_installed()
        self.assertEqual(m.states, [1, 2, 4, 7, 5, 6])
        self.assertEqual(self.sram(0x10A1), 6)
        self.assertEqual(self.sram(0x10A2), 0)
        self.assertEqual(self.sram(0x10A0), m.chunks)
        self.assert_started()

    def test_log_is_tmp_nextboxd_log(self):
        self.stage()
        self.assertEqual(self.run_loader(), 0)
        self.assertEqual(self.popens[0][1]["stdout"].name, os.path.join(self.tmp, "nextboxd.log"))
        self.assertEqual(os.listdir(self.tmp), ["nextboxd.log"])

    def test_gzip_payload(self):
        self.stage(comp=2)
        self.assertEqual(self.run_loader(), 0)
        self.assert_installed()

    def test_ring_of_one(self):
        m = self.stage(ring=[101])
        self.assertEqual(self.run_loader(), 0)
        self.assertEqual(m.filled, m.chunks)
        self.assert_installed()

    def test_installed_and_current_just_starts(self):
        self.install()
        before = {n: os.stat(os.path.join(self.home, n)).st_mtime_ns for n in self.listing()}
        m = self.stage()
        self.assertEqual(self.run_loader(), 0)
        self.assertEqual(self.ring_reads(), [])
        self.assertEqual(m.filled, 0)
        self.assertEqual(m.states, [1, 3, 5, 6])
        self.assertEqual({n: os.stat(os.path.join(self.home, n)).st_mtime_ns for n in self.listing()}, before)
        self.assertEqual((self.syncs, self.calls), (0, []))
        self.assert_started()

    def test_binary_then_current_fsynced(self):
        ev = self.record_fs()
        self.stage()
        self.assertEqual(self.run_loader(), 0)
        replaces = [e for e in ev if e[0] == "replace"]
        self.assertEqual([e[2] for e in replaces], [self.name, "current"])
        for (_, ino, name), size in zip(replaces, (len(self.bin), len(current_line(VER, self.bin))), strict=True):
            i = ev.index(("replace", ino, name))
            self.assertIn(("fsync", ino, size, False), ev[:i], name)         # the whole file, before its rename
            folder = os.stat(self.home).st_ino
            self.assertIn(("fsync", folder, mock.ANY, True), ev[i:], name)    # the folder, after it
        self.assert_installed()

    def test_current_written_last(self):
        ev = self.record_fs()
        self.stage()
        self.assertEqual(self.run_loader(), 0)
        names = [e[2] for e in ev if e[0] == "replace"]
        self.assertEqual(names[-1], "current")
        self.assertLess(names.index(self.name), names.index("current"))

    def test_binary_write_failure_leaves_no_current(self):
        real = os.replace

        def replace(src, dst, *a, **kw):
            if os.path.basename(dst) == self.name:
                raise OSError(28, "No space left on device")
            real(src, dst, *a, **kw)
        self.stage()
        with mock.patch.object(os, "replace", replace):
            self.assertEqual(self.run_loader(), 8)
        self.assertEqual(self.listing(), [])                       # no current, no .part
        self.assertEqual(self.sram(0x10A2), 8)
        self.assertEqual(self.popens, [])

    def test_half_written_never_started(self):
        self.install(binary=self.bin[:20000], line=current_line(VER, self.bin))    # current right, the bytes cut
        m = self.stage()
        self.assertEqual(self.run_loader(), 0)
        self.assertEqual(m.states, [1, 2, 4, 7, 5, 6])                         # sent again
        self.assert_installed()
        self.assert_started()

    def test_current_names_missing_file(self):
        os.makedirs(self.home)
        with open(self.current, "w") as f:
            f.write(current_line(VER, self.bin))
        m = self.stage()
        self.assertEqual(self.run_loader(), 0)
        self.assertEqual(m.states, [1, 2, 4, 7, 5, 6])
        self.assert_installed()
        self.assert_started()

    def test_current_wrong_binary_right_writes_only_current(self):
        # the file hashes right, `current` does not match: no transfer, the binary inode kept, `current` rewritten
        for name, line in (("version", current_line("v0.0.1", self.bin)),
                           ("hash", current_line(VER, b"another build")),
                           ("empty", ""), ("no newline", current_line(VER, self.bin)[:-1]), ("missing", None)):
            with self.subTest(name):
                shutil.rmtree(self.home, True)
                self.spi.log, self.popens, self.syncs = [], [], 0
                self.install(line=line or "")
                if line is None:
                    os.unlink(self.current)
                ino = os.stat(self.path).st_ino
                m = self.stage()
                self.assertEqual(self.run_loader(), 0)
                self.assertEqual(m.states, [1, 7, 5, 6])
                self.assertEqual(self.ring_reads(), [])
                self.assertEqual(os.stat(self.path).st_ino, ino)
                self.assertEqual(self.syncs, 1)
                self.assert_installed()
                self.assert_started()

    def test_current_wrong_binary_right_ro_mode_persists(self):
        self.set_mounts(MOUNTS_RO)
        self.install(line="")
        m = self.stage()
        self.assertEqual(self.run_loader(), 0)
        self.assertEqual(m.states, [1, 7, 5, 6])
        self.assertEqual(self.sram(0x10A3), 1)
        self.assertEqual(len(self.calls), 1)
        self.assertEqual(self.calls[0][3], current_line(VER, self.bin))
        self.assert_installed()

    def test_current_wrong_binary_right_mode_repaired(self):
        self.install(line="")
        os.chmod(self.path, 0o644)
        self.stage()
        self.assertEqual(self.run_loader(), 0)
        self.assert_installed()                                    # mode 755 again
        self.assert_started()

    def test_installed_and_current_removes_leftovers(self):
        for ro in (0, 1):
            with self.subTest(ro=ro):
                shutil.rmtree(self.home, True)
                with contextlib.suppress(FileNotFoundError):
                    os.unlink(self.deletes)
                self.set_mounts(MOUNTS_RO if ro else MOUNTS_RW)
                self.calls, self.syncs, self.popens = [], 0, []
                self.install()
                gone = [self.install("v0.9", b"old"), self.path + ".part"]
                with open(gone[1], "wb") as f:
                    f.write(b"half")
                with open(self.current, "w") as f:                      # install() of v0.9 rewrote it
                    f.write(current_line(VER, self.bin))
                m = self.stage()
                self.assertEqual(self.run_loader(), 0)
                self.assertEqual(m.states, [1, 3, 5, 6])
                self.assert_installed()                                 # only `current` and the file it names
                self.assertEqual((self.calls, self.syncs), ([], 0))     # a start persists nothing
                if ro:
                    with open(self.deletes) as f:
                        self.assertEqual(sorted(f.read().splitlines()), sorted(gone))
                else:
                    self.assertFalse(os.path.exists(self.deletes))
                self.assert_started()

    def test_stray_part_ignored(self):
        self.install()
        for n in (self.name + ".part", "current.part"):
            with open(os.path.join(self.home, n), "wb") as f:
                f.write(b"half")
        m = self.stage()
        self.assertEqual(self.run_loader(), 0)
        self.assertEqual(m.states, [1, 3, 5, 6])
        self.assert_started()
        os.unlink(self.current)                                    # the next install removes them
        self.popens = []
        m = self.stage()
        self.assertEqual(self.run_loader(), 0)
        self.assert_installed()

    def test_upgrade_replaces_and_removes_old(self):
        old = self.install("v1.0.0", b"version A")
        self.running(70, old)
        m = self.stage()
        self.assertEqual(self.run_loader(), 0)
        self.assertEqual([k[:2] for k in self.kills], [(70, signal.SIGTERM)])
        self.assertEqual(m.states, [1, 2, 4, 7, 5, 6])
        self.assertFalse(os.path.exists(old))
        self.assert_installed()
        self.assert_started()

    def test_other_binaries_of_the_folder_removed(self):
        os.makedirs(self.home)
        for n in ("nextboxd-v1", "nextboxd-v2.part", "nextboxd-x"):
            with open(os.path.join(self.home, n), "wb") as f:
                f.write(b"x")
        files = self.old_folder()
        self.stage()
        self.assertEqual(self.run_loader(), 0)
        self.assertEqual(self.listing(), sorted(["current", self.name, "otherfw"]))
        self.assert_files(files)                                     # a folder inside home is left alone

    def test_release_subfolders_left_alone(self):
        files = self.old_folder()
        for step, ver, states in (("install", VER, [1, 2, 4, 7, 5, 6]), ("start", VER, [1, 3, 5, 6]),
                                  ("upgrade", "v9.9.9", [1, 2, 4, 7, 5, 6])):
            with self.subTest(step):
                self.popens = []
                if step == "upgrade":
                    self.bin = test_binary(seed=2)
                m = self.stage(ver=ver)
                self.assertEqual(self.run_loader(), 0)
                self.assertEqual(m.states, states)
                self.assertEqual(self.listing(), sorted(["current", "nextboxd-" + ver, "otherfw"]))
                self.assert_files(files)

    def test_daemon_in_release_subfolder_stopped(self):
        files = self.old_folder()
        exe = os.path.join(self.home, "otherfw", "nextboxd-otherfw-v0.5.99")
        self.running(91, exe)
        self.stage()
        self.assertEqual(self.run_loader(), 0)
        self.assertEqual([k[:2] for k in self.kills], [(91, signal.SIGTERM)])
        self.assert_files(files)                                     # stopped, its file kept
        self.assert_started()

    def test_same_version_other_binary_sent_again(self):
        self.install(binary=b"another build")                       # `current` names VER with its hash
        m = self.stage()
        self.assertEqual(self.run_loader(), 0)
        self.assertEqual(m.states, [1, 2, 4, 7, 5, 6])
        self.assertEqual(m.filled, m.chunks)
        self.assert_installed()
        self.assert_started()

    def test_rw_mode_syncs_without_persist(self):
        self.install("v1.0.0", b"version A")
        self.stage()
        self.assertEqual(self.run_loader(), 0)
        self.assertEqual(self.syncs, 1)
        self.assertEqual(self.calls, [])
        self.assertEqual(self.sram(0x10A3), 0)
        self.assertFalse(os.path.exists(self.deletes))
        self.assert_installed()

    def test_ro_mode_runs_persist_and_stages_deletes(self):
        self.set_mounts(MOUNTS_RO)
        old = self.install("v1.0.0", b"version A")
        files = self.old_folder()
        m = self.stage()
        self.fake.sram[BASE + 0x10A3] = 0
        self.assertEqual(self.run_loader(), 0)
        self.assertEqual(len(self.calls), 1)
        args, kw, listing, cur = self.calls[0]
        self.assertEqual(args, list(PERSIST))
        for k in ("stdin", "stdout", "stderr"):
            self.assertEqual(kw[k], subprocess.DEVNULL, k)               # the console carries only NB-E
        self.assertEqual(listing, sorted(["current", self.name, "otherfw"]))  # persisted after the install, removal
        self.assertEqual(cur, current_line(VER, self.bin))
        with open(self.deletes) as f:
            self.assertEqual(f.read(), old + "\n")                       # the flat file only, not the folder
        self.assert_files(files)
        self.assertEqual(self.syncs, 0)
        self.assertEqual(self.sram(0x10A3), 1)
        self.assertEqual(m.states, [1, 2, 4, 7, 5, 6])
        self.assert_installed()
        self.assert_started()

    def test_ro_mode_appends_to_existing_deletes(self):
        self.set_mounts(MOUNTS_RO)
        with open(self.deletes, "w") as f:
            f.write("/usr/lib/other\n")
        old = self.install("v1.0.0", b"version A")
        self.stage()
        self.assertEqual(self.run_loader(), 0)
        with open(self.deletes) as f:
            self.assertEqual(f.read(), "/usr/lib/other\n" + old + "\n")

    def test_ro_mode_detection(self):
        cases = {
            "overlay without root-ro": (MOUNTS_RO.replace("/media/root-ro ext4", "/media/other ext4"), 0),
            "root-ro with an ext4 root": (MOUNTS_RW + "/dev/mmcblk0p2 /media/root-ro ext4 ro 0 0\n", 0),
            "first / mount decides": ("rootfs / rootfs rw 0 0\n" + MOUNTS_RO, 0),
            "ro": (MOUNTS_RO, 1),
        }
        for name, (text, ro) in cases.items():
            with self.subTest(name):
                shutil.rmtree(self.home, True)
                self.calls, self.syncs = [], 0
                self.set_mounts(text)
                self.stage()
                self.assertEqual(self.run_loader(), 0)
                self.assertEqual(self.sram(0x10A3), ro)
                self.assertEqual((len(self.calls), self.syncs), (ro, 1 - ro))
        with self.subTest("no mounts file"):
            shutil.rmtree(self.home, True)
            self.calls, self.syncs = [], 0
            self.stage()
            self.assertEqual(self.run_loader(mounts=os.path.join(self.dir, "missing")), 0)
            self.assertEqual((self.sram(0x10A3), len(self.calls), self.syncs), (0, 0, 1))

    def test_persist_failure_returns_10_and_starts(self):
        self.set_mounts(MOUNTS_RO)
        self.call_rc = 1
        m = self.stage()
        self.assertEqual(self.run_loader(), 10)
        self.assertEqual(self.sram(0x10A2), 10)
        self.assertEqual(m.states, [1, 2, 4, 7, 5, 6])
        self.assertEqual(self.sram(0x10A1), 6)
        self.assert_installed()
        self.assert_started()

    def test_persist_missing_returns_10(self):
        self.set_mounts(MOUNTS_RO)

        def call(*a, **kw):
            raise FileNotFoundError(2, "No such file or directory")
        self.stage()
        self.assertEqual(self.run_loader(call=call), 10)
        self.assert_started()

    def test_persist_failure_then_start_failure_is_7(self):
        self.set_mounts(MOUNTS_RO)
        self.call_rc, self.rc = 1, 1
        self.stage()
        self.assertEqual(self.run_loader(), 7)

    def test_hash_mismatch_exit_6_and_no_binary(self):
        self.stage(sha=bytes(32))
        self.assertEqual(self.run_loader(), 6)
        self.assertEqual(self.listing(), [])
        self.assertEqual(self.sram(0x10A2), 6)
        self.assertEqual(self.popens, [])

    def test_lzma_error_exit_6(self):
        _, z = make_payload(self.bin)
        bad = bytearray(z)
        bad[len(bad) // 2] ^= 0x55
        self.stage(z=bytes(bad))
        self.assertEqual(self.run_loader(), 6)
        self.assertEqual(self.listing(), [])
        self.assertEqual(self.popens, [])

    def test_truncated_stream_exit_6(self):
        _, z = make_payload(self.bin)
        self.stage(z=z[:-100])
        self.assertEqual(self.run_loader(), 6)
        self.assertEqual(self.listing(), [])

    def test_stall_exit_5_nothing_written(self):
        m = self.stage(stop=3)
        t0 = self.clock()
        self.assertEqual(self.run_loader(), 5)
        self.assertGreaterEqual(self.clock() - t0, 10)
        self.assertEqual(self.sram(0x10A0), 3)
        self.assertEqual(self.sram(0x10A2), 5)
        self.assertEqual(m.states, [1, 2])
        self.assertEqual(self.listing(), [])
        self.assertEqual(self.popens, [])

    def test_ours_running_by_hash_only(self):
        self.install()
        self.running(77, self.path)
        m = self.stage()
        self.assertEqual(self.run_loader(), 0)                  # this path, this hash: left running
        self.assertEqual(self.popens, [])
        self.assertEqual(self.kills, [])
        self.assertEqual(self.ring_reads(), [])
        self.assertEqual(m.states, [1, 3, 6])
        self.install(binary=b"another build")                   # the same path, another hash
        m = self.stage()
        self.assertEqual(self.run_loader(), 0)
        self.assertEqual([k[:2] for k in self.kills], [(77, signal.SIGTERM)])
        self.assertEqual(m.states, [1, 2, 4, 7, 5, 6])
        self.assert_installed()
        self.assert_started()

    def test_ours_running_without_current_writes_current_and_keeps_it(self):
        self.install()
        os.unlink(self.current)
        ino = os.stat(self.path).st_ino
        self.running(77, self.path)
        m = self.stage()
        self.assertEqual(self.run_loader(), 0)
        self.assertEqual(m.states, [1, 7, 6])
        self.assertEqual(self.ring_reads(), [])
        self.assertEqual(os.stat(self.path).st_ino, ino)             # the running inode untouched
        self.assertEqual((self.kills, self.popens), ([], []))
        self.assert_installed()

    def test_dev_service_left_alone(self):
        self.running(55, self.dev)
        m = self.stage()
        self.assertEqual(self.run_loader(), 0)
        self.assertEqual(self.kills, [])
        self.assertEqual(self.popens, [])
        self.assertEqual(m.states, [1, 2, 4, 7, 6])             # installed, not started
        self.assertEqual(self.sram(0x10A1), 6)
        self.assert_installed()

    def test_dev_service_and_installed(self):
        self.install()
        self.running(55, self.dev)
        m = self.stage()
        self.assertEqual(self.run_loader(), 0)
        self.assertEqual(m.states, [1, 3, 6])
        self.assertEqual((self.kills, self.popens), ([], []))

    def test_other_release_dir_daemon_killed(self):
        # any executable under home, at any depth and by any name, but ours
        exes = {87: os.path.join(self.home, "nextboxd-v9"), 88: os.path.join(self.home, "a", "b", "tool")}
        for pid, exe in exes.items():
            self.running(pid, exe)
        self.running(90, "/usr/bin/python3")
        self.running(92, self.home + "x/nextboxd-v1")           # beside home, not under it
        self.stage()
        self.assertEqual(self.run_loader(), 0)
        self.assertEqual(sorted(k[:2] for k in self.kills), [(87, signal.SIGTERM), (88, signal.SIGTERM)])
        self.assertTrue(os.path.isdir(os.path.join(self.proc, "90")))
        self.assertTrue(os.path.isdir(os.path.join(self.proc, "92")))
        self.assert_started()

    def test_tmp_daemon_of_old_model_killed(self):
        old = os.path.join(self.tmp, "nextboxd-%s-old" % FWID)
        other = os.path.join(self.tmp, "nextboxd-otherfw-9")
        for p in (old, other):
            with open(p, "wb") as f:
                f.write(b"old")
        self.running(88, old)
        self.running(89, other)
        self.stubborn.add(88)
        self.stage()
        self.assertEqual(self.run_loader(), 0)
        sigs = [(p, s) for p, s, _ in self.kills]
        self.assertEqual(sorted(sigs), sorted([(88, signal.SIGTERM), (89, signal.SIGTERM), (88, signal.SIGKILL)]))
        t_term = [t for p, s, t in self.kills if p == 88 and s == signal.SIGTERM][0]
        t_kill = [t for p, s, t in self.kills if p == 88 and s == signal.SIGKILL][0]
        self.assertGreaterEqual(t_kill - t_term, 3)
        self.assertLess(t_kill - t_term, 3.5)
        self.assertFalse(os.path.exists(old))                   # the earlier model's /tmp files go
        self.assertFalse(os.path.exists(other))
        self.assert_installed()
        self.assert_started()

    def test_deleted_exe_forms(self):
        # readlink of /proc/<pid>/exe gives "<path> (deleted)" once the file is gone or replaced
        self.install()
        self.running(55, self.dev + " (deleted)")               # the dev service: still left alone
        self.running(60, self.path + " (deleted)")              # not the installed file: stopped
        self.running(61, os.path.join(self.tmp, "nextboxd-%s-v0 (deleted)" % FWID))
        self.running(62, os.path.join(self.home, "otherfw", "nextboxd-otherfw-v1 (deleted)"))
        self.running(63, os.path.join(self.home, "nextboxd-v0 (deleted)"))
        m = self.stage()
        self.assertEqual(self.run_loader(), 0)
        self.assertEqual(sorted(k[:2] for k in self.kills),
                         [(60, signal.SIGTERM), (61, signal.SIGTERM), (62, signal.SIGTERM), (63, signal.SIGTERM)])
        self.assertEqual(m.states, [1, 3, 6])
        self.assertEqual(self.popens, [])

    def test_ours_deleted_is_stopped_and_started_again(self):
        # the kernel opens a deleted exe's running inode: here a file at the "(deleted)" name with the right hash
        self.install()
        shutil.copy(self.path, self.path + " (deleted)")
        self.running(60, self.path + " (deleted)")
        m = self.stage()
        self.assertEqual(self.run_loader(), 0)
        self.assertEqual([k[:2] for k in self.kills], [(60, signal.SIGTERM)])
        self.assertEqual(m.states, [1, 3, 5, 6])
        self.assert_started()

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

    def test_log_unwritable_exit_7(self):
        self.stage()
        self.assertEqual(self.run_loader(tmp=os.path.join(self.dir, "missing")), 7)
        self.assertEqual(self.popens, [])

    def test_install_folder_unwritable_exit_8(self):
        with open(os.path.join(self.dir, "afile"), "w") as f:
            f.write("x")
        m = self.stage()
        self.assertEqual(self.run_loader(home=os.path.join(self.dir, "afile", "release")), 8)
        self.assertEqual(self.ring_reads(), [])                 # found before the transfer
        self.assertEqual(m.states, [1])
        self.assertEqual(self.sram(0x10A2), 8)
        self.assertEqual(self.popens, [])

    @unittest.skipIf(os.geteuid() == 0, "root writes anywhere")
    def test_install_folder_read_only_exit_8(self):
        os.makedirs(self.home)
        os.chmod(self.home, 0o555)
        self.addCleanup(os.chmod, self.home, 0o755)
        self.stage()
        self.assertEqual(self.run_loader(), 8)
        self.assertEqual(self.ring_reads(), [])
        self.assertEqual(self.popens, [])

    def test_fwid_charset_exit_9(self):
        cases = {"dash": "a-b", "dot": "a.b", "slash": "../x", "space": "a b", "empty": "", "high": b"\xe9t\xe9",
                 "nul inside": b"ab\0cd"}
        for name, fwid in cases.items():
            with self.subTest(name):
                m = self.stage(fwid=fwid)
                self.assertEqual(self.run_loader(), 9)
                self.assertEqual(m.states, [1])
                self.assertEqual(self.sram(0x10A2), 9)
        with self.subTest("8 characters"):
            self.stage(fwid="Ab3_5678")
            self.assertEqual(self.run_loader(), 0)
            self.assert_installed()                             # the firmware id names no path
        self.assertFalse(os.path.exists(os.path.join(self.dir, "x")))

    def test_unknown_format_exit_9(self):
        cases = {"fmt": dict(fmt=2), "comp": dict(comp=3), "version": dict(ver="1/2"), "version space": dict(ver="1 2"),
                 "empty version": dict(ver="")}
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
        for n in (0, 9):
            with self.subTest(ring=n):
                self.stage()
                self.fake.sram[BASE + 0x1080] = n
                self.assertEqual(self.run_loader(), 9)
        self.assertEqual(self.popens, [])
        self.assertFalse(os.path.exists(self.home))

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
        self.assertEqual(self.listing(), [])
        self.assertEqual(self.sram(0x10A2), 1)
        self.assertEqual(self.popens, [])
        with open(self.lock, "a") as f:
            fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)        # the lock was let go

    def test_part_removed_even_when_err_cannot_be_written(self):
        # an unmapped error while the .part is on the card, and the SPI gone too: each cleanup step has its guard
        real_fsync, real_xfer = os.fsync, self.spi.xfer2
        broken = []

        def fsync(fd):
            if not stat.S_ISDIR(os.fstat(fd).st_mode) and os.fstat(fd).st_size == len(self.bin):
                self.assertTrue(os.path.exists(self.path + ".part"))
                broken.append(1)
                raise RuntimeError("card gone")
            real_fsync(fd)

        def xfer2(tx, speed):
            if broken:
                raise RuntimeError("SPI gone")
            return real_xfer(tx, speed)
        self.spi.xfer2 = xfer2
        self.stage()
        with mock.patch.object(os, "fsync", fsync):
            self.assertEqual(self.run_loader(), 1)
        self.assertEqual(broken, [1])
        self.assertEqual(self.listing(), [])

    def test_current_part_removed_on_failure(self):
        real = os.replace

        def replace(src, dst, *a, **kw):
            if os.path.basename(dst) == "current":
                self.assertTrue(os.path.exists(src))
                raise OSError(30, "Read-only file system")
            real(src, dst, *a, **kw)
        self.stage()
        with mock.patch.object(os, "replace", replace):
            self.assertEqual(self.run_loader(), 8)
        self.assertNotIn("current.part", self.listing())
        self.assertNotIn("current", self.listing())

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


# run()'s defaults that loader_for_line may replace, by keyword.
LINE_DEFAULTS = {"home": "/opt/nextbox/release", "tmp": "/tmp", "proc": "/proc", "mounts": "/proc/mounts",
                 "lock": "/run/nextspi.lock", "persist": "/opt/nextpi/bin/nextpi-admin_persist",
                 "deletes": "/run/nextpi-persist-deletes"}


def loader_for_line(src, **paths):
    """The loader text with run()'s default paths replaced (LINE_DEFAULTS' keywords; each default found exactly
    once, in either quote)."""
    for key, new in paths.items():
        old, n = LINE_DEFAULTS[key], 0
        for q in "\"'":
            n += src.count(q + old + q)
            src = src.replace(q + old + q, q + new + q)
        assert n == 1, old
    return src


def fresh_via_line(test, src, blob=pack_loader):
    """test_nbboot's fresh install through the stage-1 line: the loader text `src` (its paths replaced), made into the
    boot page's loader by `blob` (default pack_loader: zlib of the text as given; nbpack.loader_blob minifies too),
    at most 4,000 bytes. The install folder, tmp, proc, mounts (RW mode), the persist and its list are under a temp
    folder. The binary is a shell script that writes its pid and sleeps, so the start check passes; it is stopped
    after. Returns the CompletedProcess."""
    d = tempfile.mkdtemp(dir="/tmp" if os.path.isdir("/tmp") else None)
    test.addCleanup(shutil.rmtree, d, True)
    paths = {k: os.path.join(d, k) for k in ("home", "tmp", "proc", "mounts", "lock", "persist", "deletes")}
    os.mkdir(paths["tmp"])
    os.mkdir(paths["proc"])
    with open(paths["mounts"], "w") as f:
        f.write(MOUNTS_RW)
    pidf = os.path.join(d, "pid")
    binary = ("#!/bin/sh\necho $$ >%s\nexec sleep 5\n#%s\n" % (pidf, test_binary(20000).hex())).encode()
    loader = blob(loader_for_line(src, **paths))
    test.assertLessEqual(len(loader), 4000)
    fake = FakeNext()
    fake.frames = None
    hdr, z = make_payload(binary, loader=loader)
    m = NextModel(fake, hdr, z, loader=loader)
    r, after = run_line(d, fake, nextspi="/bin/sh", lock=paths["lock"])
    if os.path.exists(pidf):
        with open(pidf) as f, contextlib.suppress(OSError, ValueError):
            os.kill(int(f.read()), signal.SIGTERM)
    test.assertTrue(r.stdout.endswith("NB-E0\n"), r.stdout + r.stderr)
    home = paths["home"]
    with open(os.path.join(home, "nextboxd-%s" % VER), "rb") as f:
        test.assertEqual(f.read(), binary)
    test.assertEqual(sorted(os.listdir(home)), ["current", "nextboxd-%s" % VER])
    test.assertTrue(os.path.exists(os.path.join(paths["tmp"], "nextboxd.log")))
    with open(os.path.join(home, "current")) as f:
        test.assertEqual(f.read(), current_line(VER, binary))
    test.assertFalse(os.path.exists(paths["persist"]) or os.path.exists(paths["deletes"]))
    test.assertGreater(m.chunks, 1)
    test.assertEqual(after.sram[BASE + 0x10A1], 6)
    test.assertEqual(after.on_sram_write.states, [1, 2, 4, 7, 5, 6])
    test.assertEqual(after.on_sram_write.filled, m.chunks)
    return r


class TestStage1(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.dir, True)
        self.lock = os.path.join(self.dir, "nextspi.lock")

    def boot(self, loader, magic=b"NBBT"):
        """A FakeNext with a boot page holding `loader` (already compressed) and no payload."""
        fake = FakeNext()
        fake.frames = None
        NextModel(fake, bytes(128), b"", loader=loader, magic=magic)
        return fake

    def test_stage1_line_runs_loader(self):
        marker = os.path.join(self.dir, "marker")
        text = 'open(%r,"w").write("%%d %%s %%s" %% (B, type(s).__name__, __name__))' % marker
        r, _ = run_line(self.dir, self.boot(pack_loader(text)), nextspi="/bin/sh", lock=self.lock)
        self.assertTrue(r.stdout.endswith("NB-E0\n"), r.stdout + r.stderr)
        with open(marker) as f:
            self.assertEqual(f.read(), "%d SpiDev __main__" % BASE)

    def test_stage1_line_runs_a_4000_byte_loader(self):
        marker = os.path.join(self.dir, "marker")
        head, noise = 'open(%r,"w").write("ok")\n#' % marker, random.Random(2).randbytes(4000).hex()
        lo, hi = 0, len(noise)
        while lo < hi:                                         # the longest comment that still fits
            mid = (lo + hi + 1) // 2
            if len(pack_loader(head + noise[:mid] + "\n")) <= 4000:
                lo = mid
            else:
                hi = mid - 1
        loader = pack_loader(head + noise[:lo] + "\n")
        self.assertGreaterEqual(len(loader), 3995)
        r, _ = run_line(self.dir, self.boot(loader), nextspi="/bin/sh", lock=self.lock)
        self.assertTrue(r.stdout.endswith("NB-E0\n"), r.stdout + r.stderr)
        self.assertTrue(os.path.exists(marker))

    def test_stage1_loader_exit_code_reaches_the_reply(self):
        for code in (7, 10):
            with self.subTest(code=code):
                r, _ = run_line(self.dir, self.boot(pack_loader("raise SystemExit(%d)" % code)), nextspi="/bin/sh",
                                lock=self.lock)
                self.assertTrue(r.stdout.endswith("NB-E%d\n" % code), r.stdout + r.stderr)

    def test_stage1_not_zlib_exit_1(self):
        r, _ = run_line(self.dir, self.boot(b"pass"), nextspi="/bin/sh", lock=self.lock)
        self.assertTrue(r.stdout.endswith("NB-E1\n"), r.stdout + r.stderr)

    @unittest.skipIf(os.path.exists("/opt/nextpi/bin/nextspi"), "this host has nextspi")
    def test_stage1_line_exit_3_without_nextspi(self):
        r, _ = run_line(self.dir, self.boot(pack_loader("pass")), lock=self.lock)
        self.assertTrue(r.stdout.endswith("NB-E3\n"), r.stdout + r.stderr)

    def test_stage1_bad_magic_exit_4(self):
        r, _ = run_line(self.dir, self.boot(pack_loader("pass"), magic=b"NBBX"), nextspi="/bin/sh", lock=self.lock)
        self.assertTrue(r.stdout.endswith("NB-E4\n"), r.stdout + r.stderr)

    def test_loader_compressed_fits(self):
        with open(NBBOOT_PY) as f:
            self.assertLessEqual(len(pack_loader(nbpack.minify(f.read()))), nbpl()["NBPL_S2_MAX"])

    def test_stage1_line_runs_nbboot(self):
        with open(NBBOOT_PY) as f:
            fresh_via_line(self, nbpack.minify(f.read()))


if __name__ == "__main__":
    unittest.main()
