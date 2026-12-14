# SPDX-License-Identifier: MIT
import re
import unittest
from pathlib import Path

import push

NBDEV_C = Path(__file__).resolve().parents[3] / "next" / "launcher" / "nbdev.c"


class LauncherMagic(unittest.TestCase):
    def test_nbdev_c_writes_the_magic_push_looks_for(self):
        src = NBDEV_C.read_text()
        chars = {int(i): c for i, c in re.findall(r"DEV\[([0-3])\]\s*=\s*'(.)'", src)}
        self.assertEqual(sorted(chars), [0, 1, 2, 3])
        self.assertEqual("".join(chars[i] for i in range(4)).encode(), push.DEV_MAGIC)


if __name__ == "__main__":
    unittest.main()
