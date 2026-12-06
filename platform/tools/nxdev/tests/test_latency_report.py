# SPDX-License-Identifier: MIT
import importlib.util
import io
import os
import unittest
from contextlib import redirect_stdout

# tools/latency.py, loaded by path under its own name: tools/spikes/latency.py (the audio spike, tested by
# test_latency.py) is also called latency.
_PATH = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "latency.py")
_spec = importlib.util.spec_from_file_location("latency_report", _PATH)
latency = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(latency)

LINE = ("blocks=%d xruns=0 events=3 ev_dropped=0 attached=1 page=221 bad=0 cmds=0 state_writes=4 "
        "k2s_us_max=%d k2s_us_avg=%d slot_writes=2\n")
LOG = ("nextboxd: [1.000] attached\n"
       + LINE % (100, 0, 0)          # no key yet: not a sample
       + LINE % (200, 9000, 4000)
       + LINE % (300, 12000, 5000)
       + "garbage k2s_us_max=zz\n"
       + LINE % (400, 12000, 6000))


class ParseTest(unittest.TestCase):
    def test_three_lines(self):
        r = latency.parse_stats(LOG)
        self.assertEqual(r, dict(max_us=12000, avg_us=5000, samples=3))

    def test_no_k2s_fields(self):
        r = latency.parse_stats("blocks=1 xruns=0 attached=1\nnothing here\n")
        self.assertEqual(r["samples"], 0)

    def test_report_text(self):
        text = latency.report(latency.parse_stats(LOG))
        self.assertIn("k2s max=12.0ms avg=5.0ms samples=3", text)
        self.assertIn("budget", text)
        self.assertIn("budget avg: scan 1 + debounce 2 + 5.0 = 8.0ms", text)
        self.assertIn("budget worst: scan 1 + debounce 2 + 12.0 = 15.0ms (against 15 ms)", text)


class RemoteTest(unittest.TestCase):
    def test_script_goes_by_stdin_and_runs(self):
        """The ssh command line carries no script (the remote shell cannot mangle it), and the script is valid
        Python that polls the socket and prints a stats line."""
        self.assertEqual(latency.REMOTE_CMD, ["ssh", "nextpi", "python3", "-"])
        script = latency.REMOTE % 1
        compile(script, "remote", "exec")
        import socket
        import subprocess
        import sys
        import tempfile
        import threading
        d = tempfile.mkdtemp()
        path = os.path.join(d, "s.sock")
        srv = socket.socket(socket.AF_UNIX)
        srv.bind(path)
        srv.listen(5)

        def serve():
            for _ in range(3):
                try:
                    c, _a = srv.accept()
                except OSError:
                    return
                c.sendall(b"k2s_us_max=9000 k2s_us_avg=4000\n")
                c.close()
        t = threading.Thread(target=serve, daemon=True)
        t.start()
        p = subprocess.run([sys.executable, "-"], input=script.replace("/run/nextboxd.sock", path),
                           capture_output=True, text=True, timeout=20)
        srv.close()
        os.unlink(path)
        os.rmdir(d)
        self.assertEqual(p.returncode, 0, p.stderr)
        self.assertGreaterEqual(latency.parse_stats(p.stdout)["samples"], 1)


class MainTest(unittest.TestCase):
    def run_main(self, text):
        out = io.StringIO()
        with redirect_stdout(out):
            rc = latency.main(["--seconds", "1"], collect=lambda seconds: text)
        return rc, out.getvalue()

    def test_exit_zero_with_samples(self):
        rc, out = self.run_main(LOG)
        self.assertEqual(rc, 0)
        self.assertIn("samples=3", out)

    def test_exit_zero_without_samples(self):
        rc, out = self.run_main("blocks=1\n")
        self.assertEqual(rc, 0)
        self.assertIn("samples=0", out)


if __name__ == "__main__":
    unittest.main()
