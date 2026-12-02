# SPDX-License-Identifier: MIT
import io
import os
import socket
import tempfile
import threading
import unittest
from contextlib import redirect_stderr, redirect_stdout
import nxdev


class StatsCmd(unittest.TestCase):
    def test_prints_line_from_socket(self):
        d = tempfile.mkdtemp()
        path = os.path.join(d, "s.sock")
        srv = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        srv.bind(path)
        srv.listen(1)

        def serve():
            c, _ = srv.accept()
            c.sendall(b"blocks=5 xruns=0\n")
            c.close()
        threading.Thread(target=serve, daemon=True).start()
        out = io.StringIO()
        with redirect_stdout(out):
            rc = nxdev.main(["stats", "--sock", path])
        srv.close()
        self.assertEqual(rc, 0)
        self.assertEqual(out.getvalue(), "blocks=5 xruns=0\n")

    def test_missing_socket_fails(self):
        err = io.StringIO()
        with redirect_stderr(err):
            self.assertEqual(nxdev.main(["stats", "--sock", "/nonexistent/x.sock"]), 1)
        self.assertIn("cannot read stats", err.getvalue())


if __name__ == "__main__":
    unittest.main()
