# SPDX-License-Identifier: MIT
"""Tests of emucard.py: the autoexec.bas the card boots, and the card edits (the tool's command lines)."""
import contextlib
import io
import os
import tempfile
import unittest
from unittest import mock

import emucard


class Autoexec(unittest.TestCase):
    def test_autoexec(self):
        data = emucard.autoexec("nextbox.nex")
        self.assertEqual(len(data), 154)
        self.assertEqual(data[0:8], b"PLUS3DOS")
        self.assertEqual(data[8], 0x1A)
        self.assertEqual(data[9:11], bytes([1, 0]))                      # issue 1, version 0
        self.assertEqual(int.from_bytes(data[11:15], "little"), 154)     # file length
        self.assertEqual(data[15], 0)                                    # BASIC program
        self.assertEqual(data[16:18], (26).to_bytes(2, "little"))        # program length
        self.assertEqual(data[18:20], bytes([0x0A, 0x00]))               # autostart line 10
        self.assertEqual(data[20:22], (26).to_bytes(2, "little"))        # vars offset = program length
        self.assertEqual(data[127], sum(data[:127]) % 256)
        self.assertEqual(data[128:], bytes([0x00, 0x0A, 0x16, 0x00]) + b".nexload /nextbox.nex\r")

    def test_autoexec_name_sets_length(self):
        data = emucard.autoexec("a.nex")
        self.assertEqual(len(data), 128 + 4 + len(".nexload /a.nex\r"))
        self.assertEqual(data[127], sum(data[:127]) % 256)

    def test_cli_writes_the_file(self):
        with tempfile.TemporaryDirectory() as d:
            out = os.path.join(d, "autoexec.bas")
            self.assertEqual(emucard.main(["autoexec", "nextbox.nex", out]), 0)
            with open(out, "rb") as f:
                self.assertEqual(f.read(), emucard.autoexec("nextbox.nex"))


class Calls:
    """subprocess.run stand-in: records the commands, answers from `results` (default: success, empty output)."""

    def __init__(self, results=None):
        self.cmds = []
        self.results = results or {}

    def __call__(self, cmd, **kw):
        self.cmds.append(cmd)
        rc, out = self.results.get(cmd[1] if len(cmd) > 1 and cmd[0] == "hdf" else cmd[0], (0, ""))
        return mock.Mock(returncode=rc, stdout=out, stderr="")


class CardEdits(unittest.TestCase):
    def run_cli(self, argv, calls):
        with mock.patch("subprocess.run", calls), contextlib.redirect_stdout(io.StringIO()), \
                contextlib.redirect_stderr(io.StringIO()):
            return emucard.main(argv)

    def test_put_with_hdfmonkey(self):
        calls = Calls()
        rc = self.run_cli(["--hdfmonkey", "hdf", "put", "card.img", "a.nex", "nextbox.nex"], calls)
        self.assertEqual(rc, 0)
        self.assertEqual(calls.cmds[-1], ["hdf", "put", os.path.abspath("card.img"), os.path.abspath("a.nex"),
                                          "nextbox.nex"])

    def test_put_falls_back_to_mtools_when_hdfmonkey_will_not_run(self):
        calls = Calls({"ls": (126, "")})
        rc = self.run_cli(["--hdfmonkey", "hdf", "put", "card.img", "/x/a.nex", "nextzxos/a"], calls)
        self.assertEqual(rc, 0)
        last = calls.cmds[-1]
        self.assertEqual(last[0], "docker")
        self.assertIn("mcopy -o -i /w/card.img@@32256 /s/a.nex ::/nextzxos/a", " ".join(last))

    def test_rename_moves_with_get_put_rm(self):
        calls = Calls({"ls": (0, "10510\tautoexec.1st\n154\tautoexec.bas\n")})
        rc = self.run_cli(["--hdfmonkey", "hdf", "rename", "card.img", "nextzxos/autoexec.1st",
                           "nextzxos/autoexec.off"], calls)
        self.assertEqual(rc, 0)
        verbs = [c[1] for c in calls.cmds]
        self.assertEqual(verbs[-3:], ["get", "put", "rm"])
        self.assertEqual(calls.cmds[-1], ["hdf", "rm", os.path.abspath("card.img"), "nextzxos/autoexec.1st"])

    def test_rename_does_nothing_when_the_source_is_gone(self):
        calls = Calls({"ls": (0, "10510\tautoexec.off\n")})
        rc = self.run_cli(["--hdfmonkey", "hdf", "rename", "card.img", "nextzxos/autoexec.1st",
                           "nextzxos/autoexec.off"], calls)
        self.assertEqual(rc, 0)
        self.assertNotIn("rm", [c[1] for c in calls.cmds])

    def test_rename_fails_when_the_listing_fails(self):
        for tool in (["--hdfmonkey", "hdf"], []):
            calls = Calls({"ls": (1, ""), "docker": (1, "")}) if tool else Calls({"docker": (1, "")})
            rc = self.run_cli(tool + ["rename", "card.img", "nextzxos/autoexec.1st", "nextzxos/autoexec.off"], calls)
            self.assertNotEqual(rc, 0)
            self.assertNotIn("rm", [c[1] for c in calls.cmds if len(c) > 1])

    def test_a_missing_hdfmonkey_falls_back_without_a_traceback(self):
        with contextlib.redirect_stderr(io.StringIO()):
            card = emucard.Card("/nonexistent-dir/card.img", "/nonexistent-dir/hdfmonkey")
        self.assertIsNone(card.hdf)

    def test_failure_is_reported(self):
        calls = Calls({"put": (1, "")})
        self.assertNotEqual(self.run_cli(["--hdfmonkey", "hdf", "put", "c.img", "a", "b"], calls), 0)


if __name__ == "__main__":
    unittest.main()
