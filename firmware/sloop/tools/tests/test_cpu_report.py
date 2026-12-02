# SPDX-License-Identifier: GPL-3.0-only
import io
import os
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import cpu_report  # noqa: E402

# Lines copied from a Mac run of the bench build of regress (CPU_NS=1 VERBOSE=1).
FIXTURE = """\
regress: CPU: 158 jobs
regress: cpuns cpu/mix/3parts_heavy_now_drums 89.7
regress: cpuns cpu/mix/3parts_phys_noise_drums 104.7
regress:   idle                       458 instr    13.2 ns
regress: 182 golden renders (0 changed, 0 gone), 0 health failures
"""


class CpuReportTest(unittest.TestCase):
    def test_percentages_and_order(self):
        rows = cpu_report.parse(FIXTURE)
        self.assertEqual([r[0] for r in rows], ["cpu/mix/3parts_heavy_now_drums",
                                                "cpu/mix/3parts_phys_noise_drums"])
        # ns per stereo frame * 44100 frames/s / 1e9 ns/s * 100
        self.assertAlmostEqual(rows[0][2], 89.7 * 44100 / 1e7, places=6)
        ranked = cpu_report.ranked(rows)
        self.assertEqual(ranked[0][0], "cpu/mix/3parts_phys_noise_drums")
        self.assertAlmostEqual(ranked[0][2], 0.46172, places=4)

    def test_gate(self):
        rows = [("cpu/mix/3parts_full_drums", 1.0, 59.9),
                ("cpu/mix/3parts_heavy_now_drums", 1.0, 10.0),
                ("cpu/mix/3parts_phys_noise_drums", 1.0, 60.0)]
        res = dict(cpu_report.gate(rows))
        self.assertTrue(res["cpu/mix/3parts_full_drums"])
        self.assertFalse(res["cpu/mix/3parts_phys_noise_drums"])

    def test_gate_names_a_missing_scenario(self):
        rows = [("cpu/mix/3parts_full_drums", 1.0, 30.0)]
        with self.assertRaises(ValueError) as cm:
            cpu_report.gate(rows)
        self.assertIn("cpu/mix/3parts_heavy_now_drums", str(cm.exception))

    def run_main(self, text):
        d = tempfile.mkdtemp()
        path = os.path.join(d, "regress.out")
        with open(path, "w") as f:
            f.write(text)
        out, err = io.StringIO(), io.StringIO()
        with redirect_stdout(out), redirect_stderr(err):
            rc = cpu_report.main(["cpu_report", path])
        os.unlink(path)
        os.rmdir(d)
        return rc, out.getvalue(), err.getvalue()

    def gate_lines(self, pct=30.0):
        ns = pct * 1e7 / 44100
        return "".join("regress: cpuns %s %.1f\n" % (n, ns) for n in cpu_report.GATE)

    def test_main_passes_with_exit_0(self):
        rc, out, _ = self.run_main(self.gate_lines() + "EXIT=0\n")
        self.assertEqual(rc, 0)
        self.assertIn("pass", out)

    def test_main_fails_when_regress_failed(self):
        rc, _, err = self.run_main(self.gate_lines() + "EXIT=1\n")
        self.assertEqual(rc, 1)
        self.assertIn("EXIT=1", err)

    def test_main_fails_without_exit_line(self):
        rc, _, err = self.run_main(self.gate_lines())
        self.assertEqual(rc, 1)
        self.assertIn("no EXIT=", err)

    def test_main_reports_a_missing_gate_scenario(self):
        rc, _, err = self.run_main("regress: cpuns cpu/mix/3parts_full_drums 100.0\nEXIT=0\n")
        self.assertEqual(rc, 2)
        self.assertIn("missing", err)


if __name__ == "__main__":
    unittest.main()
