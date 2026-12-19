# SPDX-License-Identifier: MIT
"""Run CSpect and nextboxd together and stop both.

  emurun.py [--port N] [--wait SECONDS] [--dir DIR] CSPECT-COMMAND... -- DAEMON-COMMAND...

CSPECT-COMMAND starts in DIR (default: here); its DeZog plugin listens on 127.0.0.1:PORT a few seconds later and
takes one client, so the port is asked about with lsof and never connected to. DAEMON-COMMAND starts once CSpect
itself listens on the port; another process holding it is an error. Ctrl+C (SIGINT, SIGTERM or SIGHUP) stops the
daemon with SIGINT, then CSpect with SIGTERM. When either exits on its own the other is stopped and the status is
not 0. A watchdog process stops both if emurun itself is killed.
"""
import argparse
import os
import signal
import subprocess
import sys
import time

POLL = 0.1
GRACE = 3.0                  # seconds a program gets after the signal before it is killed

stop_requested = False


def request_stop(signum, frame):
    global stop_requested
    stop_requested = True


def listeners(port):
    """The pids listening on TCP port (on any address), from lsof; None when lsof cannot tell. The port is asked
    about, never connected to: the plugin takes one client and a probe that connected would use up the connection the
    daemon needs."""
    try:
        res = subprocess.run(["lsof", "-nP", "-iTCP:%d" % port, "-sTCP:LISTEN", "-Fp"], capture_output=True,
                             text=True, timeout=10, check=False)
    except (OSError, subprocess.TimeoutExpired):
        return None
    if res.returncode not in (0, 1):
        return None
    return {int(ln[1:]) for ln in res.stdout.split() if ln[:1] == "p" and ln[1:].isdigit()}


def alive(pid):
    try:
        os.kill(pid, 0)
    except ProcessLookupError:
        return False
    except OSError:
        return True
    return True


def watch():
    """The watchdog: reads "cspect PID", "daemon PID" and "done" lines on stdin. When stdin ends without "done",
    emurun is gone without having stopped its children: stop them as emurun would (daemon SIGINT, CSpect SIGTERM)."""
    pids = {}
    for line in sys.stdin:
        word = line.split()
        if word == ["done"]:
            return 0
        if len(word) == 2 and word[1].isdigit():
            pids[word[0]] = int(word[1])
    for name, sig in (("daemon", signal.SIGINT), ("cspect", signal.SIGTERM)):
        pid = pids.get(name)
        if pid and alive(pid):
            os.kill(pid, sig)
            end = time.time() + GRACE
            while alive(pid) and time.time() < end:
                time.sleep(POLL)
            if alive(pid):
                os.kill(pid, signal.SIGKILL)
    return 0


def stop(proc, sig):
    """Signal proc, wait up to GRACE seconds for it to go, then kill it."""
    if proc.poll() is not None:
        return
    proc.send_signal(sig)
    try:
        proc.wait(GRACE)
    except subprocess.TimeoutExpired:
        proc.kill()
        proc.wait()


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if argv == ["--watch"]:
        return watch()
    if "--" not in argv:
        print("emurun: usage: emurun.py [options] CSPECT-COMMAND... -- DAEMON-COMMAND...", file=sys.stderr)
        return 2
    cut = argv.index("--")
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", type=int, default=11000)
    ap.add_argument("--wait", type=float, default=60, help="seconds CSpect has to open the port")
    ap.add_argument("--dir", default=None, help="the folder CSpect starts in")
    ap.add_argument("cspect", nargs=argparse.REMAINDER)
    args = ap.parse_args(argv[:cut])
    if not args.cspect:
        print("emurun: no CSpect command before --", file=sys.stderr)
        return 2
    daemon_cmd = argv[cut + 1:]
    if not daemon_cmd:
        print("emurun: no daemon command after --", file=sys.stderr)
        return 2

    held = listeners(args.port)
    if held is None:
        print("emurun: lsof cannot tell who listens on port %d" % args.port, file=sys.stderr)
        return 1
    if held:
        print("emurun: port %d is in use (pid %s): another CSpect or DeZog may hold it"
              % (args.port, ", ".join(map(str, sorted(held)))), file=sys.stderr)
        return 1

    for sig in (signal.SIGINT, signal.SIGTERM, signal.SIGHUP):
        signal.signal(sig, request_stop)
    cspect = subprocess.Popen(args.cspect, cwd=args.dir, start_new_session=True)
    daemon = None
    # The watchdog stops the children if emurun is killed (SIGKILL, a crash): they run in sessions of their own.
    guard = subprocess.Popen([sys.executable, os.path.abspath(__file__), "--watch"], stdin=subprocess.PIPE,
                             text=True, start_new_session=True)

    def tell(line):
        try:
            guard.stdin.write(line + "\n")
            guard.stdin.flush()
        except OSError:
            pass

    tell("cspect %d" % cspect.pid)
    try:
        deadline = time.time() + args.wait
        while True:
            held = listeners(args.port)
            if held and cspect.pid in held:
                break
            if held:
                print("emurun: port %d is held by pid %s, not by CSpect (pid %d)"
                      % (args.port, ", ".join(map(str, sorted(held))), cspect.pid), file=sys.stderr)
                return 1
            if stop_requested:
                return 0
            if cspect.poll() is not None:
                print("emurun: CSpect exited (status %d) before port %d opened" % (cspect.returncode, args.port),
                      file=sys.stderr)
                return 1
            if time.time() > deadline:
                print("emurun: CSpect did not open port %d within %g s" % (args.port, args.wait), file=sys.stderr)
                return 1
            time.sleep(POLL)
        daemon = subprocess.Popen(daemon_cmd, start_new_session=True)
        tell("daemon %d" % daemon.pid)
        while not stop_requested:
            if cspect.poll() is not None:
                print("emurun: CSpect exited (status %d), stopping the daemon" % cspect.returncode, file=sys.stderr)
                return 1
            if daemon.poll() is not None:
                print("emurun: the daemon exited (status %d), stopping CSpect" % daemon.returncode, file=sys.stderr)
                return 1
            time.sleep(POLL)
        return 0
    finally:
        if daemon is not None:
            stop(daemon, signal.SIGINT)
        stop(cspect, signal.SIGTERM)
        tell("done")
        guard.stdin.close()
        guard.wait()


if __name__ == "__main__":
    sys.exit(main())
