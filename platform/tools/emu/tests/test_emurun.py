# SPDX-License-Identifier: MIT
"""Tests of emurun.py with stand-in programs for CSpect (opens the port after a delay) and the daemon."""
import os
import signal
import socket
import subprocess
import sys
import tempfile
import time
import unittest

EMURUN = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "emurun.py")

# The stand-in CSpect: PORT, DELAY, LOG, LIVE (seconds to live, 0 = until signalled). Logs when it gets SIGTERM.
FAKE_CSPECT = r"""
import os, signal, socket, sys, time
port, delay, log, live = int(sys.argv[1]), float(sys.argv[2]), sys.argv[3], float(sys.argv[4])
def term(*_):
    open(log, "a").write("cspect-term %f\n" % time.time())
    sys.exit(0)
signal.signal(signal.SIGTERM, term)
open(log, "a").write("cspect-start %f\n" % time.time())
open(log, "a").write("cspect-pid %d\n" % os.getpid())
time.sleep(delay)
if "foreign" in sys.argv:        # another process listens, not this one
    import subprocess
    subprocess.Popen([sys.executable, "-c", "import socket,time,sys; s=socket.socket(); s.bind(('127.0.0.1', "
                      "int(sys.argv[1]))); s.listen(1); time.sleep(8)", str(port)])
else:
    s = socket.socket()
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(("127.0.0.1", port))
    s.listen(1)
open(log, "a").write("cspect-listen %f\n" % time.time())
end = time.time() + live if live else None
while end is None or time.time() < end:
    time.sleep(0.05)
sys.exit(3)
"""

# The stand-in daemon: logs its start and the time of SIGINT or SIGTERM, then exits.
FAKE_DAEMON = r"""
import os, signal, sys, time
log = sys.argv[1]
def got(name):
    def h(*_):
        open(log, "a").write("daemon-%s %f\n" % (name, time.time()))
        sys.exit(0)
    return h
signal.signal(signal.SIGINT, got("int"))
signal.signal(signal.SIGTERM, got("term"))
open(log, "a").write("daemon-start %f\n" % time.time())
open(log, "a").write("daemon-pid %d\n" % os.getpid())
while True:
    time.sleep(0.05)
"""


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def alive(pid):
    try:
        os.kill(pid, 0)
    except OSError:
        return False
    return True


class EmuRun(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.log = os.path.join(self.tmp.name, "log")
        self.cspect = os.path.join(self.tmp.name, "cspect.py")
        self.daemon = os.path.join(self.tmp.name, "daemon.py")
        with open(self.cspect, "w") as f:
            f.write(FAKE_CSPECT)
        with open(self.daemon, "w") as f:
            f.write(FAKE_DAEMON)
        self.port = free_port()
        self.procs = []

    def tearDown(self):
        for p in self.procs:
            if p.poll() is None:
                p.kill()
                p.wait()

    def start(self, delay=1.0, live=0, extra=()):
        cmd = [sys.executable, EMURUN, "--port", str(self.port), "--wait", "20",
               sys.executable, self.cspect, str(self.port), str(delay), self.log, str(live), *extra,
               "--", sys.executable, self.daemon, self.log]
        p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        self.procs.append(p)
        return p

    def events(self):
        try:
            lines = open(self.log).read().split("\n")
        except FileNotFoundError:
            return {}
        return {w[0]: float(w[1]) for w in (ln.split() for ln in lines) if len(w) == 2}

    def wait_event(self, name, timeout=10):
        end = time.time() + timeout
        while time.time() < end:
            if name in self.events():
                return
            time.sleep(0.05)
        self.fail("no " + name + " in " + repr(self.events()))

    def test_waits_for_port(self):
        p = self.start(delay=1.0)
        self.wait_event("daemon-start")
        ev = self.events()
        self.assertGreaterEqual(ev["daemon-start"], ev["cspect-listen"])
        p.send_signal(signal.SIGINT)
        p.communicate(timeout=10)

    def test_cspect_options_pass_through(self):
        p = self.start(delay=0.2, extra=["-w2", "-sound"])
        self.wait_event("daemon-start")
        p.send_signal(signal.SIGINT)
        p.communicate(timeout=10)
        self.assertEqual(p.returncode, 0)

    def test_port_busy(self):
        with socket.socket() as s:
            s.bind(("127.0.0.1", self.port))
            s.listen(1)
            p = self.start()
            out, err = p.communicate(timeout=10)
        self.assertNotEqual(p.returncode, 0)
        self.assertIn(str(self.port), err)
        self.assertIn("CSpect", err)
        self.assertIn("DeZog", err)
        self.assertEqual(self.events(), {})                 # nothing was started

    def test_port_busy_wildcard(self):
        with socket.socket() as s:                           # on every address, as a different tool may listen
            s.bind(("", self.port))
            s.listen(1)
            p = self.start()
            out, err = p.communicate(timeout=10)
        self.assertNotEqual(p.returncode, 0)
        self.assertIn(str(self.port), err)
        self.assertEqual(self.events(), {})

    def test_port_held_by_another(self):
        p = self.start(delay=0.3, extra=["foreign"])
        out, err = p.communicate(timeout=15)
        self.assertNotEqual(p.returncode, 0)
        self.assertIn("not by CSpect", err)
        self.assertNotIn("daemon-start", self.events())

    def test_killed(self):
        p = self.start(delay=0.3)
        self.wait_event("daemon-start")
        self.wait_event("daemon-pid")
        ev = self.events()
        pids = [int(ev["cspect-pid"]), int(ev["daemon-pid"])]
        p.kill()
        p.wait()
        end = time.time() + 8
        while time.time() < end and any(alive(x) for x in pids):
            time.sleep(0.1)
        self.assertEqual([x for x in pids if alive(x)], [])

    def test_hangup(self):
        p = self.start(delay=0.3)
        self.wait_event("daemon-start")
        p.send_signal(signal.SIGHUP)
        p.communicate(timeout=8)
        self.assertEqual(p.returncode, 0)
        self.assertIn("cspect-term", self.events())

    def test_stop(self):
        p = self.start(delay=0.5)
        self.wait_event("daemon-start")
        t0 = time.time()
        p.send_signal(signal.SIGINT)
        p.communicate(timeout=5)
        self.assertEqual(p.returncode, 0)
        self.assertLess(time.time() - t0, 5)
        ev = self.events()
        self.assertIn("daemon-int", ev)
        self.assertIn("cspect-term", ev)
        self.assertLess(ev["daemon-int"], ev["cspect-term"])

    def test_cspect_dies(self):
        p = self.start(delay=0.3, live=1.5)
        out, err = p.communicate(timeout=10)
        self.assertNotEqual(p.returncode, 0)
        self.assertIn("CSpect", err)
        ev = self.events()
        self.assertIn("daemon-start", ev)
        self.assertTrue("daemon-int" in ev or "daemon-term" in ev)


if __name__ == "__main__":
    unittest.main()
