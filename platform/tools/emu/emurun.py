# SPDX-License-Identifier: MIT
"""Run CSpect and nextboxd together and stop both.

  emurun.py [--port N] [--wait SECONDS] [--dir DIR] CSPECT-COMMAND... -- DAEMON-COMMAND...

CSPECT-COMMAND starts in DIR (default: here); its DeZog plugin listens on 127.0.0.1:PORT a few seconds later and
takes one client. DAEMON-COMMAND starts once the port accepts. Ctrl+C (SIGINT or SIGTERM) stops the daemon with
SIGINT, then CSpect with SIGTERM. When either exits on its own the other is stopped and the status is not 0.
"""
import argparse
import signal
import socket
import subprocess
import sys
import time

POLL = 0.1
GRACE = 3.0                  # seconds a program gets after the signal before it is killed

stop_requested = False


def request_stop(signum, frame):
    global stop_requested
    stop_requested = True


def port_open(host, port):
    """True when something listens on host:port. Found by binding, not connecting: the plugin takes one client and
    a probe that connected would use up the connection the daemon needs."""
    with socket.socket() as s:
        s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)      # a port in TIME_WAIT is free
        try:
            s.bind((host, port))
        except OSError:
            return True
    return False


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
    if "--" not in argv:
        print("emurun: usage: emurun.py [options] CSPECT-COMMAND... -- DAEMON-COMMAND...", file=sys.stderr)
        return 2
    cut = argv.index("--")
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--host", default="127.0.0.1")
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

    if port_open(args.host, args.port):
        print("emurun: port %d is in use: another CSpect or DeZog may hold it" % args.port, file=sys.stderr)
        return 1

    signal.signal(signal.SIGINT, request_stop)
    signal.signal(signal.SIGTERM, request_stop)
    cspect = subprocess.Popen(args.cspect, cwd=args.dir, start_new_session=True)
    daemon = None
    try:
        deadline = time.time() + args.wait
        while not port_open(args.host, args.port):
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


if __name__ == "__main__":
    sys.exit(main())
