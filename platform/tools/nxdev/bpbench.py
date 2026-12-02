#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""bpbench: measure breakpoint method A (jr $ patch + PC polling) on the real Next, without DeZog.

Task 9 phase 2. Runs on the Pi against the app that is running (hello: make run-next APP=hello):

    python3 bpbench.py --addr 0x96F6 --hits 1000 --counter-ix -4

It sets one breakpoint at ADDR through the DZRP bridge's own code (dzrp.Bridge), lets the bridge
catch it HITS times (continue, poll, stop, step off, ...) and reports:
  - wrong stops: a stop that is not "breakpoint hit at ADDR";
  - misses: with --counter-ix D, the 32-bit counter at IX+D is read at each hit (hello's `frames`
    is at IX-4, incremented by the instruction under the breakpoint): it must advance by exactly 1
    between hits, or the loop went past the breakpoint unseen;
  - hit latency (continue to stop) and poll cost (pause, PC read, resume) against the poll interval;
  - bridge counters (polls, second-byte entries, step-offs, return traps): on hello, whose
    breakpoint is a 3-byte instruction, second_byte_entries must be 0 (pauses land on instruction
    boundaries, the model the bridge relies on);
  - the STATUS read time, which bounds method B: B (HALT patch, poll STATUS halted) misses when
    the next interrupt comes before the bridge has seen the HALT and paused the CPU. With the
    interrupt phase uniform, the miss chance per hit is about (detect time) / (interrupt period).

The app keeps running afterwards; the breakpoint is removed.
"""
import argparse
import os
import signal
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import dzrp  # noqa: E402
import pidbg  # noqa: E402


class BenchError(Exception):
    pass


class BenchInterrupted(Exception):
    pass


def _stats(xs):
    if not xs:
        return "n/a"
    xs = sorted(xs)
    return "mean %.2f ms, median %.2f ms, max %.2f ms (n=%d)" % (
        1000 * sum(xs) / len(xs), 1000 * xs[len(xs) // 2], 1000 * xs[-1], len(xs))


def run(dbg, addr, hits, counter_ix=None, poll_ms=5, status_reads=1000, timeout_s=1.0):
    b = dzrp.Bridge(dbg, poll_s=poll_ms / 1000.0)
    resp = b.cmd_init(bytes(dzrp.DZRP_VERSION) + b"bpbench\0")
    if resp[0] != 0:
        raise BenchError(resp[5:].split(b"\0")[0].decode())
    if b.cmd_add_breakpoint(struct.pack("<HB", addr, 0) + b"\0") == b"\0\0":
        b.detach()
        raise BenchError("breakpoint at 0x%04X refused (ROM, page edge or reserved page?)" % addr)
    res = {"addr": addr, "hits": 0, "wrong_stops": 0, "misses": 0, "deltas": [], "poll_ms": poll_ms,
           "hit_latency_s": [], "poll_cost_s": []}
    last = None
    try:
        for _ in range(hits):
            t0 = time.monotonic()
            b.cmd_continue(bytes(11))
            while not b.out:
                if time.monotonic() - t0 > timeout_s:
                    raise BenchError("no stop within %.1f s after %d hits" % (timeout_s, res["hits"]))
                due = b.poll_due()
                if due is None:
                    raise BenchError("bridge is not polling (breakpoint not patched?)")
                if due > 0:
                    time.sleep(due)
                tp = time.monotonic()
                b.poll()
                if not b.out:
                    res["poll_cost_s"].append(time.monotonic() - tp)
            ntf = b.out.pop(0)
            res["hit_latency_s"].append(time.monotonic() - t0)
            reason, at = ntf[1], ntf[2] | ntf[3] << 8
            if reason != dzrp.BREAK_HIT or at != addr:
                res["wrong_stops"] += 1
                continue
            res["hits"] += 1
            if counter_ix is not None:
                ixh, ixl = dbg.regs_read((pidbg.REG_IXH, pidbg.REG_IXL))
                v = int.from_bytes(b.cpu_read(((ixh << 8 | ixl) + counter_ix) & 0xFFFF, 4), "little")
                if last is not None:
                    d = (v - last) & 0xFFFFFFFF
                    if d != 1:
                        res["misses"] += 1
                        res["deltas"].append(d)
                last = v
        res["stats"] = dict(b.stats)
    finally:
        b.detach()
    t0 = time.monotonic()
    for _ in range(status_reads):
        dbg.status()
    res["status_read_s"] = (time.monotonic() - t0) / max(1, status_reads)
    t0 = time.monotonic()
    dbg.cpu_pause()
    dbg.wait_paused()
    res["pause_s"] = time.monotonic() - t0
    dbg.cpu_resume()
    return res


def report(res, out=sys.stdout):
    p = lambda *a: print(*a, file=out)  # noqa: E731
    p("method A at 0x%04X: hits %d, wrong stops %d, misses %d%s" % (
        res["addr"], res["hits"], res["wrong_stops"], res["misses"],
        (" (counter deltas %s)" % res["deltas"][:10]) if res["deltas"] else ""))
    p("  hit latency (continue -> stop): %s" % _stats(res["hit_latency_s"]))
    p("  poll cost (pause, PC, resume):  %s" % _stats(res["poll_cost_s"]))
    if res["poll_cost_s"] and res["poll_ms"]:
        mean = sum(res["poll_cost_s"]) / len(res["poll_cost_s"])
        p("  CPU time taken by polling: about %.1f %% (poll every %d ms)"
          % (100 * mean / (res["poll_ms"] / 1000.0 + mean), res["poll_ms"]))
    p("  bridge counters: %s" % res.get("stats", {}))
    detect = res["status_read_s"] + res["pause_s"]
    p("method B estimate: STATUS read %.3f ms, pause %.3f ms -> a HALT is caught about %.3f ms after"
      " the bridge's next look" % (1000 * res["status_read_s"], 1000 * res["pause_s"], 1000 * detect))
    for name, period in (("50 Hz frame interrupt", 0.020), ("1 kHz CTC", 0.001)):
        p("  %s: about %.1f %% of hits missed (each miss runs the patched instruction's operand"
          " bytes as code)" % (name, min(100.0, 100 * detect / period)))


def main(argv=None, xfer=None):
    ap = argparse.ArgumentParser(prog="bpbench", description=__doc__.split("\n\n")[0])
    ap.add_argument("--addr", type=lambda s: int(s, 0), required=True, help="breakpoint address")
    ap.add_argument("--hits", type=int, default=1000)
    ap.add_argument("--counter-ix", type=int, default=None,
                    help="IX offset of a 32-bit counter the patched instruction increments (hello: -4)")
    ap.add_argument("--poll-ms", type=int, default=5)
    ap.add_argument("--lock", default=dzrp.LOCK_PATH, help="the lock nxdev dzrp holds")
    args = ap.parse_args(argv)
    try:
        lock_fd = dzrp.take_lock(args.lock)        # never alongside nxdev dzrp
    except (dzrp.DzrpError, OSError) as e:
        print("bpbench: %s" % e, file=sys.stderr)
        return 1
    def interrupted(signum, frame):
        raise BenchInterrupted(signal.Signals(signum).name)
    # ssh going away (SIGHUP), Ctrl-C or kill: raise inside run(), whose finally detaches
    # (breakpoint bytes restored, CPU resumed).
    old = {sig: signal.signal(sig, interrupted) for sig in (signal.SIGHUP, signal.SIGINT, signal.SIGTERM)}
    try:
        dbg = pidbg.PiDbg(xfer or pidbg.SpidevXfer())
        res = run(dbg, args.addr, args.hits, args.counter_ix, args.poll_ms)
    except BenchInterrupted as e:
        print("bpbench: stopped by %s; breakpoint removed, CPU resumed" % e, file=sys.stderr)
        return 130
    except (BenchError, pidbg.PiDbgError) as e:
        print("bpbench: %s" % e, file=sys.stderr)
        return 1
    finally:
        for sig, handler in old.items():
            signal.signal(sig, handler)
        os.close(lock_fd)
    report(res)
    return 0 if res["misses"] == 0 and res["wrong_stops"] == 0 else 2


if __name__ == "__main__":
    sys.exit(main())
