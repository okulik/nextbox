# SPDX-License-Identifier: MIT
"""The Pi loader of a release (spec 7): pulls nextboxd out of Next memory over SPI, checks it, unpacks it into /tmp
and starts it.

Stage 1 (the line nbpl.h gives, typed by the app on the Pi console) reads this text from the boot page and runs it
with `s` (the open spidev) and `B` (the boot page physical address). The packer minifies it (docstrings and
comments dropped) to at most NBPL_S2_MAX bytes, so it stays plain and short; the stdlib only. The boot page and
payload layouts, the states and the codes are nbpl.h's (the tests check the constants below against it).

run() returns the exit code, which stage 1 passes on as `NB-E<n>`, and writes it to ERR. Its order: STATE 1; the
header copy (an unknown format or compression, an id or version that is not a plain file name: 9); lzma for an xz
payload (none: 2); the running nextboxd processes (spec 7, row 214: ours by path and hash, or the dev service, are
left running, nothing is started, STATE 6, 0; any other /tmp/nextboxd-* has its file removed and gets SIGTERM, then
SIGKILL after 3 s); the binary present with the header hash: STATE 3, else STATE 2 and the chunks as the Next puts
them in the ring (no new chunk for 10 s: 5), STATE 4, unpacked in memory (a broken stream or another SHA-256: 6),
then written to <path>.part, renamed, chmod 755; the other /tmp/nextboxd-<fwid>-* removed; STATE 5, the start in
its own session with a new log; alive after 1 s: STATE 6, 0, else 7. /tmp unwritable or noexec: 8. Any other
exception: 1. A .part is never left behind. Every SPI transaction holds `lock`, runs at 2 MHz and is at most 4,096
bytes.

The binary (about 664 KB) is unpacked whole rather than as it comes: the minified text is shorter, STATE 4 then
covers the unpacking, and nothing reaches /tmp before the hash checks.
"""
import fcntl, glob, hashlib, os, re, subprocess, time, zlib  # noqa: E401 (one line: the minified text is short)
from contextlib import suppress

# nbpl.h (the tests check them): the boot page offsets, the chunk size, the loader limit
HDR, RING_N, RING, FILLED, CHUNKS, TAKEN, STATE, ERR = 0x1000, 0x1080, 0x1081, 0x1090, 0x1091, 0x10A0, 0x10A1, 0x10A2
CHUNK, S2_MAX = 8192, 4000
# NBB_STATE, and the exit codes (3 and 4 are stage 1 own). The code below writes them as numbers, each named in a
# comment: the minified text must stay under S2_MAX.
ST_RUN, ST_NEED, ST_HAVE, ST_UNPACK, ST_START, ST_DONE = range(1, 7)
E_PY, E_NOLZMA, E_OLD, E_SPI, E_STALL, E_DAMAGED, E_START, E_TMP, E_FORMAT = range(1, 10)

# One run at a time: the spidev S, the boot page address A, the lock file L and the .part path P are globals
# (set by go), so the minified text stays short.


def xfer(c, a, t):
    # one SPI transaction (command c, the 3 address bytes of a, then t) at 2 MHz, holding the lock that nextspi and
    # stage 1 use (2 LOCK_EX, 8 LOCK_UN; after an error run closes L, which lets it go)
    fcntl.flock(L, 2)
    r = bytes(S.xfer2([c, a >> 16, a >> 8 & 255, a & 255] + t, 2000000))
    fcntl.flock(L, 8)
    return r


def rd(a, n):
    # an SRAM read (0xA7): the length, a junk byte, then n bytes (at most 4,089: 4,096 a transfer)
    return xfer(167, a, [n >> 8, n & 255] + [0] * (n + 1))[7:]


def put(o, v):
    # one byte of the boot page: an SRAM write (0xA8), the length 1, the byte
    xfer(168, A + o, [0, 1, v])


def st(v):
    # NBB_STATE
    put(STATE, v)


def sha(f):
    # the SHA-256 of a file, None when it cannot be read
    with suppress(OSError), open(f, "rb") as o:
        return hashlib.sha256(o.read()).digest()


def run(s, base, tmp="/tmp", proc="/proc", dev_exe="/opt/nextbox/nextboxd", lock="/run/nextspi.lock",
        popen=subprocess.Popen, clock=time.monotonic, sleep=time.sleep, kill=os.kill):
    try:
        r = go(**locals())
    except ImportError:
        r = 2  # E_NOLZMA: the only import go makes
    except Exception:
        r = 1  # E_PY
    with suppress(Exception):
        put(ERR, r)
        L.close()
        os.unlink(P)  # a .part left by an error (none if it was renamed)
    return r


def go(s, base, tmp, proc, dev_exe, lock, popen, clock, sleep, kill):
    global S, A, L, P
    S, A, P = s, base, None
    L = open(lock, "w")
    st(1)  # ST_RUN
    # the header copy, then the ring and CHUNKS, in one read; the id and the version go into file names
    h = rd(A + HDR, 147)
    fw, ver, n, hs = h[8:16].rstrip(b"\0"), h[16:48].rstrip(b"\0"), h[128], h[64:96]
    z = int.from_bytes(h[52:56], "little")
    c = -(-z // CHUNK)
    if (h[:5] != b"NBPL\1" or h[5] not in (1, 2) or not 0 < n < 9
            or not re.fullmatch(rb"\w+ [\w.-]+", fw + b" " + ver)):
        return 9  # E_FORMAT
    # the unpacker; no lzma: an ImportError, 2 (run), before any process is stopped
    un = (lambda d: zlib.decompress(d, 31)) if h[5] == 2 else __import__("lzma").decompress
    q = f"{tmp}/nextboxd-{fw.decode()}"
    path = f"{q}-{ver.decode()}"
    P = path + ".part"
    # the running nextboxd processes (spec 7, row 214): ours (this path, this hash) or the dev service means
    # nothing to start; any other /tmp/nextboxd-* has its file removed and is stopped (SIGTERM, SIGKILL 3 s later)
    keep, old = 0, []
    for x in glob.glob(proc + "/*/exe"):
        with suppress(OSError):
            e = os.readlink(x)
            if e.startswith(dev_exe) or e == path and sha(x) == hs:
                keep = 1
            elif e.startswith(tmp + "/nextboxd-"):
                old.append(int(x.split("/")[-2]))
                os.unlink(e)
    for sig in 15, 9:
        for i in old:
            with suppress(OSError):
                kill(i, sig)
        t = clock()
        while (old := [i for i in old if os.path.exists(f"{proc}/{i}")]) and clock() - t < 3:
            sleep(0.1)
    if keep:
        st(6)  # ST_DONE
        return 0
    # the binary: there with the header hash, or pulled through the ring (chunk k in ring page k mod n, page p at
    # 0x40000 + p * 8 KB; no new chunk for 10 s: a stall), then unpacked in memory and checked (a broken stream or
    # another hash: damaged), and only then written to the .part and renamed
    have = sha(path) == hs
    st(3 if have else 2)  # ST_HAVE, ST_NEED
    b, k, t = [], 0, clock()
    while not have and k < c:
        if clock() - t > 10:
            return 5  # E_STALL
        if rd(A + FILLED, 1)[0] == k & 255:
            sleep(0.005)
            continue
        a, m = 0x40000 + h[129 + k % n] * CHUNK, min(CHUNK, z - k * CHUNK)
        b += [rd(a + j, min(4089, m - j)) for j in range(0, m, 4089)]
        k += 1
        put(TAKEN, k & 255)
        t = clock()
    if not have:
        st(4)  # ST_UNPACK
        try:
            b = un(b"".join(b))
        except Exception:
            return 6  # E_DAMAGED
        if hashlib.sha256(b).digest() != hs:
            return 6
        try:
            with open(P, "wb") as o:
                o.write(b)
            os.rename(P, path)
            os.chmod(path, 0o755)
        except OSError:
            return 8  # E_TMP
    for e in set(glob.glob(q + "-*")) - {path}:
        with suppress(OSError):
            os.unlink(e)
    # the start: a plain process in its own session, its log new each start; alive 1 s later
    st(5)  # ST_START
    try:
        with open(q + ".log", "wb") as o:
            p = popen([path], stdin=subprocess.DEVNULL, stdout=o, stderr=subprocess.STDOUT, start_new_session=True,
                      close_fds=True)
    except PermissionError:
        return 8  # E_TMP: noexec
    except OSError:
        return 7  # E_START
    sleep(1)
    if p.poll() is not None:
        return 7
    st(6)
    return 0


if __name__ == "__main__":
    raise SystemExit(run(globals()["s"], globals()["B"]))
