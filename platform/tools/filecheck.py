#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""make filecheck: read the result of the filespike Next app, run on the Pi.

filespike (next/filespike/filespike.c) makes esxDOS file calls from a running app and writes, at offset 0x1F00
of its mailbox page (named by NR 0x7F), a result block (FS_* in filespike.c; the offsets below follow it): the
bytes FSPK once every step has run, a pass bit per step (a) to (e), the clock bit, the longest call per kind,
the write and read totals, and how many calls left the screen memory or the screen registers changed.
Times are ticks of the Next's 1,003.4 Hz CTC clock, printed as ms (0.3 % short).

filecheck prints each step ok or FAIL, the clock, the longest calls, the totals and "screen unchanged" or
"screen CHANGED", then checks nextboxd: its stats socket must say attached=1 with the page in NR 0x7F, and its log
must show no detach (and no new attach) since filespike began its file calls (that moment comes from the block:
the Pi clock now, less the CTC ticks between it and now). Exits non-zero on any failure.
Needs filespike running (make run-next APP=filespike) with nextboxd attached.
"""
import argparse
import os
import re
import socket
import struct
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "nxdev"))
import pidbg  # noqa: E402

NR_MAILBOX = 0x7F
MAGIC = b"NBNX"
STATS_SOCK = "/run/nextboxd.sock"
LOG_PATH = "/var/log/nextboxd.log"
TICK_HZ = 1003.4         # CTC 0: 28 MHz / 256 / 109
RESULT_OFF = 0x1F00
RESULT_MAGIC = b"FSPK"
RESULT_LEN = 80
VERSION = 2
TRIES = 60               # the block is read up to this often, 0.25 s apart (the spike takes about 5 s)
TRY_S = 0.25
FBUSY_DEFAULT_MS = 3000  # the FILE BUSY heartbeat timeout unless the longest call is over half of it
ERR_DATA = 0xFE
ESX_EEXIST = 18

STEPS = ("(a) mkdir folders", "(b) create, write 20480, close", "(c) read back and compare",
         "(d) rename, list long names", "(e) delete")
KINDS = ("mkdir", "create", "write", "close", "read", "rename", "opendir", "readdir", "unlink")   # create: every F_OPEN
ST_DONE, ST_ATTACHED, ST_SYSVARS, ST_ROM0 = 0x01, 0x02, 0x04, 0x08
# filespike.c FS_*: offset -> field
OFF_VER, OFF_PASS, OFF_CLOCK, OFF_STATE, OFF_LONG = 4, 5, 6, 7, 8
OFF_TWRITE, OFF_TREAD, OFF_SCR_BAD, OFF_SCR_N, OFF_FAIL_STEP, OFF_FAIL_ERR = 26, 28, 30, 32, 34, 35
OFF_DATE, OFF_TIME, OFF_CLK_CTC, OFF_CLK_KBD, OFF_NOW, OFF_WORK = 36, 38, 40, 42, 44, 48
OFF_MKDIR_RC, OFF_NR8E, OFF_NRB8, OFF_NRB9, OFF_NDIR, OFF_CALLS = 52, 54, 55, 56, 57, 58
OFF_SCR_WHAT, OFF_SCR_FIRST = 60, 62
OFF_SV_BAD, OFF_SV_FIRST, OFF_SV_LO, OFF_SV_HI, OFF_STK_LOW, OFF_PAINT = 64, 66, 68, 70, 72, 74
LOG_RE = re.compile(r"\[(\d+)\.(\d+)\] (detached \(([^)]*)\)|attached page=(\d+))")


class FilecheckError(Exception):
    pass


def find_page(dbg):
    page = dbg.nr_read(NR_MAILBOX)
    if page in pidbg.BRAM_PAGES:
        raise FilecheckError("NR 0x7F = page %d, which is BRAM: never a mailbox page" % page)
    try:
        pidbg.page_phys(page)
    except ValueError as e:
        raise FilecheckError("NR 0x7F = %d: %s" % (page, e)) from e
    magic = dbg.mem_read(page, 0, 4)
    if magic != MAGIC:
        raise FilecheckError("no NBNX mailbox at NR 0x7F = page %d (found %r): is filespike running?" % (page, magic))
    return page


def read_block(dbg, page, sleep, clock):
    """The block, once it has its magic; and the Pi clock when it was read."""
    for i in range(TRIES):
        if i:
            sleep(TRY_S)
        t = clock()
        data = dbg.mem_read(page, RESULT_OFF, RESULT_LEN)
        if data[:4] == RESULT_MAGIC:
            return data, t
    raise FilecheckError("no filespike result at page %d offset 0x%04X (found %r): is filespike running?"
                         % (page, RESULT_OFF, data[:4]))


def u16(b, o):
    return struct.unpack_from("<H", b, o)[0]


def u32(b, o):
    return struct.unpack_from("<I", b, o)[0]


def ms(ticks):
    return ticks * 1000.0 / TICK_HZ


def fbusy_timeout_ms(longest_ms):
    """3 s, unless the longest call is over 1.5 s: then twice the longest."""
    return FBUSY_DEFAULT_MS if longest_ms <= FBUSY_DEFAULT_MS / 2 else 2 * longest_ms


def read_stats(path):
    """nextboxd's stats line as a dict of ints."""
    try:
        with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as s:
            s.settimeout(3)
            s.connect(path)
            data = b""
            while True:
                chunk = s.recv(4096)
                if not chunk:
                    break
                data += chunk
    except OSError as e:
        raise FilecheckError("cannot read stats from %s: %s (is nextboxd running?)" % (path, e)) from e
    stats = {}
    for item in data.decode("ascii", "replace").split():
        k, sep, v = item.partition("=")
        if sep:
            try:
                stats[k] = int(v)
            except ValueError:
                pass
    return stats


def read_log(path):
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            return f.read().splitlines()
    except OSError as e:
        raise FilecheckError("cannot read %s: %s" % (path, e)) from e


def link_events(lines, since):
    """The detaches and attaches nextboxd logged at or after `since` (Pi clock, s): (time, text) each."""
    out = []
    for line in lines:
        m = LOG_RE.search(line)
        if m:
            t = int(m.group(1)) + int(m.group(2)) / 1000.0
            if t >= since:
                out.append((t, m.group(3)))
    return out


def err_text(e):
    if e == ERR_DATA:
        return "wrong data, length or name"
    return "esxDOS error %d" % e


def report_block(b, out):
    """Prints the spike's result; returns the failures and the longest call in ms."""
    fails = []
    if b[OFF_VER] != VERSION:
        raise FilecheckError("result block version %d, filecheck knows %d (rebuild both)" % (b[OFF_VER], VERSION))
    if not b[OFF_STATE] & ST_DONE:
        fails.append("the spike did not finish")
    passed = b[OFF_PASS]
    for i, name in enumerate(STEPS):
        print("%-32s %s" % (name, "ok" if passed >> i & 1 else "FAIL"), file=out)
        if not passed >> i & 1:
            fails.append(name)
    if b[OFF_FAIL_STEP] != 0xFF:
        step = b[OFF_FAIL_STEP]
        label = "abcdef"[step] if step < 6 else str(step)
        print("first failure: step (%s), %s" % (label, err_text(b[OFF_FAIL_ERR])), file=out)
    rc = b[OFF_MKDIR_RC:OFF_MKDIR_RC + 2]
    print("mkdir results: %s" % ", ".join("exists" if x == ESX_EEXIST else ("made" if x == 0 else "error %d" % x)
                                          for x in rc), file=out)
    if b[OFF_CLOCK] & 1:
        d, t = u16(b, OFF_DATE), u16(b, OFF_TIME)
        print("clock (M_GETDATE)                yes, %04d-%02d-%02d %02d:%02d:%02d" % (
            1980 + (d >> 9), d >> 5 & 15, d & 31, t >> 11, t >> 5 & 63, 2 * (t & 31)), file=out)
    else:
        print("clock (M_GETDATE)                no", file=out)
    longest = [ms(u16(b, OFF_LONG + 2 * k)) for k in range(len(KINDS))]
    print("longest call, ms: " + ", ".join("%s %.0f" % (k, v) for k, v in zip(KINDS, longest, strict=True)),
          file=out)
    print("total write %.0f ms, total read %.0f ms (20480 bytes, 512 per call, one call per frame); %d calls, "
          "%d directory entries" % (ms(u16(b, OFF_TWRITE)), ms(u16(b, OFF_TREAD)), u16(b, OFF_CALLS), b[OFF_NDIR]),
          file=out)
    ctc, kbd = u16(b, OFF_CLK_CTC), u16(b, OFF_CLK_KBD)
    clk_ok = kbd > 0 and abs(ctc - kbd) <= max(3, kbd // 50)
    print("timing clock: CTC %d ticks, kbd_ticks %d over the same frames: %s" % (ctc, kbd, "ok" if clk_ok else "FAIL"),
          file=out)
    if not clk_ok:
        fails.append("timing clock")
    bad, n = u16(b, OFF_SCR_BAD), u16(b, OFF_SCR_N)
    if bad:
        what = b[OFF_SCR_WHAT]
        parts = [p for bit, p in ((1, "screen memory"), (2, "a register (NR 0x68, 0x6B, 0x50-0x57, 0x8E)"))
                 if what & bit]
        print("screen CHANGED after %d of %d calls (first after call %d: %s)"
              % (bad, n, u16(b, OFF_SCR_FIRST), " and ".join(parts)), file=out)
        fails.append("screen")
    else:
        print("screen unchanged (%d calls checked)" % n, file=out)
    print("at start: NR 0x8E = 0x%02X (ROM %d), NR 0xB8 = 0x%02X, NR 0xB9 = 0x%02X"
          % (b[OFF_NR8E], b[OFF_NR8E] & 3, b[OFF_NRB8], b[OFF_NRB9]), file=out)
    if b[OFF_STATE] & ST_ROM0:
        print("test build filespike-rom0: ROM 0 was selected before the calls", file=out)
    if b[OFF_STATE] & ST_SYSVARS:
        report_sysvars(b, n, out)
    if not b[OFF_STATE] & ST_ATTACHED:
        fails.append("nextboxd had not attached before the first call")
    return fails, max(longest)


def report_sysvars(b, n, out):
    """filespike-sysvars: what the calls did to 0x5B00-0x5CFF and to the painted free stack (information, not a
    failure: the steps say whether the calls work with that area overwritten)."""
    print("test build filespike-sysvars: 0x5B00-0x5CFF filled with a pattern before the calls", file=out)
    bad = u16(b, OFF_SV_BAD)
    if bad:
        print("  0x5B00-0x5CFF written by %d of %d calls (first: call %d), addresses 0x%04X-0x%04X"
              % (bad, n, u16(b, OFF_SV_FIRST), u16(b, OFF_SV_LO), u16(b, OFF_SV_HI)), file=out)
    else:
        print("  0x5B00-0x5CFF unchanged after all %d calls" % n, file=out)
    low, top = u16(b, OFF_STK_LOW), u16(b, OFF_PAINT)
    if low:
        print("  lowest stack write 0x%04X (paint 0x5D00-0x%04X)" % (low, top), file=out)
    else:
        print("  no stack write in the paint 0x5D00-0x%04X" % top, file=out)


def report_link(b, t_read, page, stats, lines, out):
    fails = []
    if stats.get("attached") == 1 and stats.get("page") == page:
        print("nextboxd attached, page %d" % page, file=out)
    else:
        print("nextboxd NOT attached to page %d (attached=%s page=%s)" % (page, stats.get("attached"),
                                                                           stats.get("page")), file=out)
        fails.append("nextboxd not attached")
    since = t_read - (u32(b, OFF_NOW) - u32(b, OFF_WORK)) / TICK_HZ
    events = link_events(lines, since)
    if events:
        print("nextboxd link events since the first file call: %s" % "; ".join(e for _, e in events), file=out)
        fails.append("detached during the spike")
    else:
        print("no detach since the first file call", file=out)
    return fails


def filecheck(dbg, out, sleep, clock, stats_fn, log_fn):
    page = find_page(dbg)
    block, t_read = read_block(dbg, page, sleep, clock)
    fails, longest_ms = report_block(block, out)
    fails += report_link(block, t_read, page, stats_fn(), log_fn(), out)
    print("FILE BUSY timeout it implies: %.1f s (longest call %.0f ms)" % (fbusy_timeout_ms(longest_ms) / 1000.0,
                                                                          longest_ms), file=out)
    if fails:
        print("filecheck FAILED: %s" % ", ".join(fails), file=out)
        return 1
    print("filecheck OK", file=out)
    return 0


def main(argv=None, dbg=None, out=None, sleep=time.sleep, clock=time.time, stats_fn=None, log_fn=None):
    out = out or sys.stdout
    ap = argparse.ArgumentParser(prog="filecheck", description=__doc__.split("\n\n")[0])
    ap.add_argument("--stats", default=STATS_SOCK, help="nextboxd's stats socket (%(default)s)")
    ap.add_argument("--log", default=LOG_PATH, help="nextboxd's log (%(default)s)")
    args = ap.parse_args(argv)
    stats_fn = stats_fn or (lambda: read_stats(args.stats))
    log_fn = log_fn or (lambda: read_log(args.log))
    try:
        if dbg is None:
            dbg = pidbg.PiDbg(pidbg.SpidevXfer())
        return filecheck(dbg, out, sleep, clock, stats_fn, log_fn)
    except (FilecheckError, pidbg.PiDbgError) as e:
        print("filecheck FAILED: %s" % e, file=out)
        return 1


if __name__ == "__main__":
    sys.exit(main())
