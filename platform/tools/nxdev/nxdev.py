#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""nxdev: dev tools for the ZX Spectrum Next over the Pi debug control link."""
import argparse
import os
import signal
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pidbg  # noqa: E402
import nexfile  # noqa: E402
import push as pushmod  # noqa: E402
import dzrp  # noqa: E402


def cmd_status(dbg, out=None):
    out = out or sys.stdout
    ver, caps = dbg.version()
    if ver in (0x00, 0xFF):
        print("not connected", file=out)
        return 1
    print("version=%d caps=0x%02X (%s)" % (ver >> 4, caps, ", ".join(pidbg.cap_names(caps))), file=out)
    st = dbg.status()
    print("status: had_reset=%d busrq=%s dma_active=%d halted=%d error=%d hotkeys=0x%02X" % (
        st.had_reset, format(st.busrq, "02b"), st.dma_active, st.halted, st.error, st.hotkeys), file=out)
    return 0


def cmd_reset(dbg, out=None):
    out = out or sys.stdout
    dbg.system(pidbg.SYS_SOFT_RESET)
    print("soft reset sent", file=out)
    return 0


# NextZXOS system variables, in bank 5 (page 10, which the CPU sees in BRAM): writing SPACE to LAST_K and setting
# FLAGS bit 5 ("a new key was pressed") while the CPU is paused is the same as pressing SPACE.
SV_LAST_K = 0x5C08
SV_FLAGS = 0x5C3B
KEY_SPACE = 0x20
STATE_STALE = 0xFF        # written into the old dev page by `welcome --reset`; the launcher writes 0 when it runs
WELCOME_TRIES = 3
BOOT_S = 2.0              # after a soft reset, before the first press


def launcher_up(dbg):
    """Dev page number if the launcher is ready (NR 0x7F names a page that starts "SLDV" with state 0), else None.
    The magic alone is not enough: NR 0x7F and the old dev page survive a soft reset."""
    page = dbg.nr_read(pushmod.NR_DEV_PAGE)
    try:
        pidbg.page_phys(page)
    except ValueError:
        return None
    hdr = dbg.mem_read(page, 0, pushmod.OFF_STATE + 1)
    if hdr[:4] == pushmod.DEV_MAGIC and hdr[pushmod.OFF_STATE] == pushmod.ST_READY:
        return page
    return None


def press_space(dbg):
    """Press SPACE for the ROM's keyboard routine (LAST_K, FLAGS bit 5), with the CPU paused."""
    dbg.cpu_pause()
    try:
        dbg.wait_paused()
        dbg.mem_write(10, SV_LAST_K - 0x4000, bytes((KEY_SPACE,)))
        flags = dbg.mem_read(10, SV_FLAGS - 0x4000, 1)[0]
        dbg.mem_write(10, SV_FLAGS - 0x4000, bytes((flags | 0x20,)))
    finally:
        dbg.cpu_resume()


def cmd_welcome(dbg, reset=False, wait_s=10.0, out=None, sleep=time.sleep, clock=time.monotonic):
    """Get from the NextZXOS Welcome screen (SPACE = Start) to the autoexec's dev launcher. A soft reset stops
    there, so the autoexec doesn't run on its own. With reset: mark the old dev page stale, soft-reset, then
    press. Never presses D. Presses SPACE up to WELCOME_TRIES times, waiting wait_s for the launcher each time."""
    out = out or sys.stdout
    t0 = clock()
    if reset:
        page = dbg.nr_read(pushmod.NR_DEV_PAGE)
        try:
            if dbg.mem_read(page, 0, 4) == pushmod.DEV_MAGIC:
                dbg.mem_write(page, pushmod.OFF_STATE, bytes((STATE_STALE,)))
        except ValueError:
            pass          # NR 0x7F names no page (0xFF): nothing to mark
        dbg.system(pidbg.SYS_SOFT_RESET)
        print("soft reset sent", file=out)
        sleep(BOOT_S)
    for press in range(1, WELCOME_TRIES + 1):
        press_space(dbg)
        end = clock() + wait_s
        while True:
            page = launcher_up(dbg)
            if page is not None:
                print("launcher up, dev page %d (%d SPACE press%s, %.1f s)"
                      % (page, press, "" if press == 1 else "es", clock() - t0), file=out)
                return 0
            if clock() >= end:
                break
            sleep(0.5)
    print("launcher not up after %d SPACE presses: look at the Next's screen" % WELCOME_TRIES, file=out)
    return 1


def cmd_push(dbg, path, out=None, err=None):
    out = out or sys.stdout
    err = err or sys.stderr
    t0 = time.monotonic()
    if dzrp.lock_held(dzrp.LOCK_PATH):
        # a debug session may have breakpoint bytes in memory: never load an app under it
        print("push: nxdev dzrp is running: stop the DeZog session and make dzrp first", file=err)
        return 1
    try:
        with open(path, "rb") as f:
            nex = nexfile.NexFile.parse(f.read())
    except (OSError, ValueError) as e:
        print("push: %s: %s" % (path, e), file=err)
        return 1
    try:
        res = pushmod.push(dbg, nex)
    except (pushmod.PushError, pidbg.PiDbgError) as e:
        print("push: %s" % e, file=err)
        return 1
    except KeyboardInterrupt:
        return 130  # push already said what state the Next is in
    banks = ",".join(str(b) for b, _ in nex.banks)
    print("pushed %s: banks %s, PC=0x%04X SP=0x%04X entry bank %d, dev page %d, %d steps to spin, %.2f s" % (
        os.path.basename(path), banks, nex.pc, nex.sp, nex.entry_bank, res.page, res.steps,
        time.monotonic() - t0), file=out)
    return 0


def cmd_dzrp(dbg, args, out=None, err=None):
    out = out or sys.stdout
    err = err or sys.stderr

    def log(msg):
        if args.verbose:
            try:
                t = time.time()
                print("%s.%03d dzrp: %s" % (time.strftime("%H:%M:%S", time.localtime(t)), int(t * 1000) % 1000, msg),
                      file=err, flush=True)
            except (OSError, ValueError):
                pass    # ssh gone: never let logging stop the cleanup
    try:
        kw = {}
        if not args.ignore_stdin:
            try:
                kw["stdin_fd"] = sys.stdin.fileno()
            except (AttributeError, ValueError, OSError):
                log("no stdin to watch")
        server = dzrp.Server(dbg, host=args.host, port=args.port, poll_ms=args.poll_ms, log=log,
                             lock_path=args.lock, **kw)
    except (dzrp.DzrpError, OSError) as e:
        print("dzrp: %s" % e, file=err)
        return 1
    print("nxdev dzrp: listening on %s:%d (DZRP %d.%d.%d, poll %d ms)"
          % ((args.host, server.port) + dzrp.DZRP_VERSION + (args.poll_ms,)), file=out, flush=True)
    # ssh going away (SIGHUP, or EOF on stdin), Ctrl-C (SIGINT) or kill (SIGTERM) must still restore
    # memory: each just ends the loop, and close() below does the cleanup.
    old = {sig: signal.signal(sig, lambda *a: server.shutdown())
           for sig in (signal.SIGHUP, signal.SIGINT, signal.SIGTERM)}
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.close()  # restores any breakpoint patches and resumes the CPU
        for sig, handler in old.items():
            signal.signal(sig, handler)
    return 0


STATS_SOCK = "/run/nextboxd.sock"


def cmd_stats(path):
    """Connect to nextboxd's stats socket and print its one line."""
    import socket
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
        print("nxdev: cannot read stats from %s: %s (is nextboxd running?)" % (path, e), file=sys.stderr)
        return 1
    sys.stdout.write(data.decode("ascii", "replace"))
    return 0


def main(argv=None, xfer=None):
    ap = argparse.ArgumentParser(prog="nxdev")
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("status", help="show version, capabilities and CPU status")
    sub.add_parser("reset", help="send a SYSTEM soft reset")
    p = sub.add_parser("stats", help="print nextboxd's counters (blocks, xruns, render times)")
    p.add_argument("--sock", default=STATS_SOCK, help="stats socket (default %s)" % STATS_SOCK)
    p = sub.add_parser("welcome", help="press SPACE at the NextZXOS Welcome screen and wait for the dev launcher")
    p.add_argument("--reset", action="store_true",
                   help="soft-reset first (marks the old dev page stale, so only a fresh launcher counts)")
    p.add_argument("--wait", type=float, default=10.0, help="seconds to wait after each press (default 10)")
    p = sub.add_parser("push", help="load and start a .nex through the nbdev launcher")
    p.add_argument("file", help=".nex file")
    p = sub.add_parser("dzrp", help="DeZog remote (DZRP) server: debug the running Next app from DeZog")
    p.add_argument("--host", default="127.0.0.1",
                   help="address to listen on (default 127.0.0.1: reach it through an ssh tunnel)")
    p.add_argument("--port", type=int, default=11000, help="TCP port (default 11000)")
    p.add_argument("--poll-ms", type=int, default=5,
                   help="breakpoint poll interval while breakpoints are set (default 5)")
    p.add_argument("--lock", default=dzrp.LOCK_PATH, help="single-instance lock file")
    p.add_argument("--ignore-stdin", action="store_true",
                   help="don't shut down at EOF on stdin (default: stdin closing = ssh gone = stop)")
    p.add_argument("-v", "--verbose", action="store_true", help="log each event to stderr")
    args = ap.parse_args(argv)
    if args.cmd == "stats":          # no SPI link needed
        return cmd_stats(args.sock)
    dbg = pidbg.PiDbg(xfer or pidbg.SpidevXfer())
    if args.cmd == "push":
        return cmd_push(dbg, args.file)
    if args.cmd == "dzrp":
        return cmd_dzrp(dbg, args)
    if args.cmd == "welcome":
        return cmd_welcome(dbg, reset=args.reset, wait_s=args.wait)
    return {"status": cmd_status, "reset": cmd_reset}[args.cmd](dbg)


if __name__ == "__main__":
    sys.exit(main())
