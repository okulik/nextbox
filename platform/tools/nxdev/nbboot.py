# SPDX-License-Identifier: MIT
"""The Pi loader of a release (spec 7): installs nextboxd on the Pi's card, persistently, and starts it.

Stage 1 (the line nbpl.h gives, typed by the app on the Pi console) reads this program from the boot page,
zlib-compressed, and runs it with `s` (the open spidev) and `B` (the boot page physical address). The packer minifies
it (docstrings and comments dropped) and compresses it to at most NBPL_S2_MAX bytes; the stdlib only. The boot page
and payload layouts, the states and the codes are nbpl.h's (the tests check the constants below against it).

run() returns the exit code, which stage 1 passes on as `NB-E<n>`, and writes it to ERR. Its order:
1. STATE 1; the header copy: an unknown format or compression, a firmware id that is not [A-Za-z0-9_]{1,8} or a
   version that is not [A-Za-z0-9._-]{1,32}: 9. lzma for an xz payload (none: 2, before any process is touched).
2. The running nextboxd processes (spec 7, row 237): ours is <home>/<fwid>/nextboxd-<fwid>-<version> running with the
   header's hash; the dev service is left alone; any other <home>/*/nextboxd-* or <tmp>/nextboxd-* (the earlier
   model, whose file is removed too) gets SIGTERM, then SIGKILL after 3 s.
3. Installed and current: <home>/<fwid>/current names this version, the header's SHA-256 and the file, and the file
   has that SHA-256 (hashed at every run, row 235): STATE 3, the other nextboxd-<fwid>-* of the folder removed.
   Otherwise: the install folder made and writable (else 8, before the transfer). Only when the file lacks that
   SHA-256: STATE 2 and the chunks as the Next puts them in the ring (no new chunk for 10 s: 5), STATE 4, unpacked in
   memory and hashed (a broken stream or another SHA-256: 6). Then NBB_RO and STATE 7: the binary written to .part
   (mode 755, fsynced) and renamed (when the file has the SHA-256 already: only its mode set), `current` the same way,
   the folder fsynced after each rename, the other nextboxd-<fwid>-* of the folder removed; RW mode: sync(); RO
   overlay mode: `persist` (AlpineNext's nextpi-admin_persist --yes), a failure remembered as 10. A write that fails:
   8. In RO overlay mode every removed path is also added to `deletes`, which the persist applies.
4. The dev service or ours running: STATE 6, nothing started. Otherwise STATE 5 and the start in its own session with
   a new log in <tmp>; alive after 1 s: STATE 6, else 7 (noexec: 8). The result is 0, or 10 after a failed persist.
Any other exception: 1. A .part is never left behind. Every SPI transaction holds `lock`, runs at 2 MHz and is at
most 4,096 bytes.

The binary (about 664 KB) is unpacked whole rather than as it comes: STATE 4 then covers the unpacking, and nothing
reaches the card before the hash checks.
"""
import fcntl
import glob
import hashlib
import os
import re
import signal
import subprocess
import time
import zlib
from contextlib import suppress
from functools import partial

# nbpl.h (the tests check them): the payload header
H_FMT, H_COMP, H_FWID, H_VER, H_ZLEN, H_SHA, HDR_LEN, VER_LEN = 4, 5, 8, 16, 52, 64, 128, 32
FMT, COMP_XZ, COMP_GZ, S2_MAX = 1, 1, 2, 4000
# the boot page
HDR, RING_N, RING, RING_MAX, FILLED, CHUNKS = 0x1000, 0x1080, 0x1081, 8, 0x1090, 0x1091
TAKEN, STATE, ERR, RO = 0x10A0, 0x10A1, 0x10A2, 0x10A3
CHUNK, PAGE0, SPI_HZ, XFER_MAX = 8192, 0x040000, 2000000, 4096
# times, in seconds: the Pi stall, alive after the start, SIGTERM then SIGKILL
T_PSTALL, T_ALIVE, T_KILL = 10, 1, 3
# NBB_STATE
ST_RUN, ST_NEED, ST_HAVE, ST_UNPACK, ST_START, ST_DONE, ST_SAVE = range(1, 8)
# the exit codes (3 and 4 are stage 1 own)
E_PY, E_NOLZMA, E_OLD, E_SPI, E_STALL, E_DAMAGED, E_START, E_WRITE, E_FORMAT, E_PERSIST = range(1, 11)

SRAM_READ, SRAM_WRITE = 0xA7, 0xA8
READ_MAX = XFER_MAX - 7       # the data bytes of one SRAM read: the command, 3 address, 2 length and a junk byte
DEVNULL = subprocess.DEVNULL


class Boot:
    """The boot page over SPI. Every transaction holds `lock` (the flock nextspi and stage 1 use), runs at SPI_HZ
    and is at most XFER_MAX bytes."""

    def __init__(self, s, base, lock):
        self.s, self.base, self.lock = s, base, lock

    def xfer(self, cmd, a, tail):
        fcntl.flock(self.lock, fcntl.LOCK_EX)
        try:
            return bytes(self.s.xfer2([cmd, a >> 16, a >> 8 & 255, a & 255] + tail, SPI_HZ))
        finally:
            fcntl.flock(self.lock, fcntl.LOCK_UN)

    def read(self, a, n):
        # an SRAM read at physical address a: the length, a junk byte, then n bytes (at most READ_MAX)
        return self.xfer(SRAM_READ, a, [n >> 8, n & 255] + [0] * (n + 1))[7:]

    def put(self, off, v):
        # one byte of the boot page: an SRAM write of length 1
        self.xfer(SRAM_WRITE, self.base + off, [0, 1, v])


def file_sha(path):
    """The SHA-256 of a file, None when it cannot be read."""
    with suppress(OSError), open(path, "rb") as f:
        return hashlib.sha256(f.read()).digest()


def read_text(path):
    """A small text file, None when it cannot be read."""
    with suppress(OSError, ValueError), open(path) as f:
        return f.read(4096)


def ro_mode(mounts):
    """1 in AlpineNext's RO overlay mode, as nextpi-admin_persist tests it: the first mount on / has the type overlay,
    and /media/root-ro is mounted. Anything else (an unreadable mounts file too) is RW mode: 0."""
    try:
        with open(mounts) as f:
            rows = [r.split() for r in f]
    except OSError:
        return 0
    root = next((r[2] for r in rows if len(r) > 2 and r[1] == "/"), None)
    return int(root == "overlay" and any(len(r) > 1 and r[1] == "/media/root-ro" for r in rows))


def fsync_dir(path):
    fd = os.open(path, os.O_RDONLY)
    try:
        os.fsync(fd)
    finally:
        os.close(fd)


def write_file(path, data, mode, parts):
    """data to path.part (mode set, fsynced), then renamed to path, then the folder fsynced: in RW mode, after a
    power cut the name holds the old file or the whole new one. In RO overlay mode this holds only in the overlay;
    on the card the persist's rsync writes `current` before nextboxd-* and in place, so a cut there can leave a
    `current` naming a half-copied binary: the hash check at every run (row 235) then sends it again. The .part is
    listed in `parts` for run's cleanup."""
    part = path + ".part"
    parts.append(part)
    with open(part, "wb") as f:
        f.write(data)
        os.fchmod(f.fileno(), mode)
        f.flush()
        os.fsync(f.fileno())
    os.replace(part, path)
    fsync_dir(os.path.dirname(path))


def clean(folder, fw, path, ro, deletes):
    """Removes every nextboxd-<fwid>-* of the folder but `path` (the one `current` names): older versions, stray
    .part files. In RO overlay mode each removed path is also added to `deletes`, AlpineNext's staged deletion list,
    which the next persist applies to the card."""
    removed = []
    for e in glob.glob(f"{folder}/nextboxd-{fw}-*"):
        if e != path:
            with suppress(OSError):
                os.unlink(e)
                removed.append(e)
    if ro and removed:
        with suppress(OSError), open(deletes, "a") as f:
            f.writelines(e + "\n" for e in removed)


def stop(pids, proc, clock, sleep, kill):
    """SIGTERM, then SIGKILL for those still in `proc` after T_KILL s; then up to T_KILL s for them to go."""
    for sig in signal.SIGTERM, signal.SIGKILL:
        for pid in pids:
            with suppress(OSError):
                kill(pid, sig)
        t = clock()
        while (pids := [p for p in pids if os.path.exists(f"{proc}/{p}")]) and clock() - t < T_KILL:
            sleep(0.1)


def pull(boot, h, clock, sleep):
    """The compressed binary through the ring: chunk k is in ring page h[RING - HDR + k % N] (page p at PAGE0 +
    p * CHUNK), read once the Next's FILLED has passed k, and TAKEN written after each. None: no new chunk for
    T_PSTALL s."""
    n, z = h[RING_N - HDR], int.from_bytes(h[H_ZLEN:H_ZLEN + 4], "little")
    out, k, t = [], 0, clock()
    while k * CHUNK < z:
        if boot.read(boot.base + FILLED, 1)[0] == k & 255:
            if clock() - t > T_PSTALL:
                return None
            sleep(0.005)
            continue
        a, m = PAGE0 + h[RING - HDR + k % n] * CHUNK, min(CHUNK, z - k * CHUNK)
        out += [boot.read(a + j, min(READ_MAX, m - j)) for j in range(0, m, READ_MAX)]
        k += 1
        boot.put(TAKEN, k & 255)
        t = clock()
    return b"".join(out)


def run(s, base, home="/opt/nextbox/release", tmp="/tmp", proc="/proc", mounts="/proc/mounts",
        dev_exe="/opt/nextbox/nextboxd", lock="/run/nextspi.lock",
        persist=("/opt/nextpi/bin/nextpi-admin_persist", "--yes"), deletes="/run/nextpi-persist-deletes",
        popen=subprocess.Popen, call=subprocess.call, sync=os.sync, clock=time.monotonic, sleep=time.sleep,
        kill=os.kill):
    """The loader: returns the exit code (see the module text) after writing it to ERR. Each cleanup step has its
    own guard: ERR, the lock file, every .part this run made."""
    boot, lk, parts = None, None, []
    try:
        lk = open(lock, "w")
        boot = Boot(s, base, lk)
        r = go(boot, parts, home, tmp, proc, mounts, dev_exe, persist, deletes, popen, call, sync, clock, sleep, kill)
    except Exception:
        r = E_PY
    if boot:
        with suppress(Exception):
            boot.put(ERR, r)
    if lk:
        with suppress(Exception):
            lk.close()          # lets go of a lock an error left held
    for p in parts:
        with suppress(OSError):
            os.unlink(p)        # none after a rename
    return r


def go(boot, parts, home, tmp, proc, mounts, dev_exe, persist, deletes, popen, call, sync, clock, sleep, kill):
    boot.put(STATE, ST_RUN)
    # the header copy, then the ring and CHUNKS, in one read
    h = boot.read(boot.base + HDR, CHUNKS + 2 - HDR)
    fw, ver, sha = h[H_FWID:H_VER].rstrip(b"\0"), h[H_VER:H_VER + VER_LEN].rstrip(b"\0"), h[H_SHA:H_SHA + 32]
    if (h[:4] != b"NBPL" or h[H_FMT] != FMT or h[H_COMP] not in (COMP_XZ, COMP_GZ)
            or not 1 <= h[RING_N - HDR] <= RING_MAX
            or not re.fullmatch(rb"[A-Za-z0-9_]{1,8}", fw) or not re.fullmatch(rb"[A-Za-z0-9._-]{1,32}", ver)):
        return E_FORMAT
    if h[H_COMP] == COMP_GZ:
        unpack = partial(zlib.decompress, wbits=31)
    else:
        try:
            import lzma
        except ImportError:
            return E_NOLZMA
        unpack = lzma.decompress
    fw, ver = fw.decode(), ver.decode()
    folder = f"{home}/{fw}"
    name = f"nextboxd-{fw}-{ver}"
    path = f"{folder}/{name}"
    line = f"{ver} {sha.hex()} {name}\n"

    # the running nextboxd processes (row 237); readlink gives "<path> (deleted)" for a file gone or replaced, so
    # ours must be the exact path (and the running inode must have the hash)
    ours = dev = False
    old = []
    other = re.compile(re.escape(home) + "/[^/]+/nextboxd-|" + re.escape(tmp) + "/nextboxd-")
    for x in glob.glob(proc + "/*/exe"):
        pid = x.split("/")[-2]
        if not pid.isdigit():
            continue                        # self, thread-self
        try:
            e = os.readlink(x)
        except OSError:
            continue
        if e.startswith(dev_exe):
            dev = True
        elif e == path and file_sha(x) == sha:
            ours = True
        elif other.match(e):
            old.append(int(pid))
            if e.startswith(tmp + "/"):
                with suppress(OSError):
                    os.unlink(e)            # the earlier model kept its binary in /tmp: RAM
    stop(old, proc, clock, sleep, kill)

    r = 0
    cur = f"{folder}/current"
    have = file_sha(path) == sha
    if have and read_text(cur) == line:
        boot.put(STATE, ST_HAVE)
        clean(folder, fw, path, ro_mode(mounts), deletes)
    else:
        try:
            os.makedirs(folder, exist_ok=True)
        except OSError:
            return E_WRITE
        if not os.access(folder, os.W_OK):
            return E_WRITE
        if not have:
            # the binary is pulled only when the file is missing or another; with the right file and a wrong
            # `current` only `current` is written (no transfer, the running inode untouched)
            boot.put(STATE, ST_NEED)
            z = pull(boot, h, clock, sleep)
            if z is None:
                return E_STALL
            boot.put(STATE, ST_UNPACK)
            try:
                b = unpack(z)
            except Exception:
                return E_DAMAGED
            if hashlib.sha256(b).digest() != sha:
                return E_DAMAGED
        ro = ro_mode(mounts)
        boot.put(RO, ro)
        boot.put(STATE, ST_SAVE)
        try:
            if have:
                os.chmod(path, 0o755)
            else:
                write_file(path, b, 0o755, parts)
            write_file(cur, line.encode(), 0o644, parts)
        except OSError:
            return E_WRITE
        clean(folder, fw, path, ro, deletes)
        if ro:
            # the writes went to the overlay; the persist copies them to the card and applies the staged deletions
            # (it skips the overlay whiteouts of the removed files)
            try:
                rc = call(list(persist), stdin=DEVNULL, stdout=DEVNULL, stderr=DEVNULL)
            except OSError:
                rc = -1
            if rc:
                r = E_PERSIST
        else:
            sync()

    # the start: none when the dev service or ours runs; else a plain process in its own session, its log new each
    # start; alive T_ALIVE s later
    if dev or ours:
        boot.put(STATE, ST_DONE)
        return r
    boot.put(STATE, ST_START)
    try:
        log = open(f"{tmp}/nextboxd-{fw}.log", "wb")
    except OSError:
        return E_START
    with log:
        try:
            p = popen([path], stdin=DEVNULL, stdout=log, stderr=subprocess.STDOUT, start_new_session=True,
                      close_fds=True)
        except PermissionError:
            return E_WRITE          # the install folder is noexec
        except OSError:
            return E_START
    sleep(T_ALIVE)
    if p.poll() is not None:
        return E_START
    boot.put(STATE, ST_DONE)
    return r


if __name__ == "__main__":
    raise SystemExit(run(globals()["s"], globals()["B"]))
