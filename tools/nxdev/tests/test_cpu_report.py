import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "spikes"))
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


if __name__ == "__main__":
    unittest.main()
