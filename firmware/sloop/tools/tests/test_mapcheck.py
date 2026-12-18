# SPDX-License-Identifier: GPL-3.0-only
import io
import os
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import mapcheck  # noqa: E402

# Lines as z88dk writes them in nextbox.map (the section symbols, and two that are not checked).
MAP = """\
_tracks_draw                    = $30D9AF ; addr, public, , tracks_c, BANK_24, tracks.c:4905
__BANK_24_head                  = $30C000 ; const, public, def, , BANK_24,
__BANK_24_size                  = $1BA4 ; const, public, def, , BANK_24,
__BANK_24_tail                  = $30DBA4 ; const, public, def, , BANK_24,
__BANK_25_head                  = $32C000 ; const, public, def, , BANK_25,
__BANK_25_size                  = $1000 ; const, public, def, , BANK_25,
__BANK_25_tail                  = $32D000 ; const, public, def, , BANK_25,
__BANK_26_size                  = $0000 ; const, public, def, , BANK_26,
__BANK_27_size                  = $0000 ; const, public, def, , BANK_27,
__BANK_29_size                  = $2C00 ; const, public, def, , BANK_29,
__BANK_30_size                  = $0800 ; const, public, def, , BANK_30,
__BANK_31_size                  = $1000 ; const, public, def, , BANK_31,
__BANK_32_size                  = $0400 ; const, public, def, , BANK_32,
__BANK_33_size                  = $1800 ; const, public, def, , BANK_33,
__BANK_34_size                  = $1400 ; const, public, def, , BANK_34,
__BANK_35_size                  = $1C00 ; const, public, def, , BANK_35,
__BANK_36_size                  = $0C00 ; const, public, def, , BANK_36,
__z_fd_nex                      = $BC8C ; addr, public, , main_c, data_compiler, main.c:120
__BSS_END_tail                  = $B6A0 ; const, public, def, , CODE,
__PAGE_56_head                  = $380000 ; const, public, def, , PAGE_56,
__PAGE_56_size                  = $0A00 ; const, public, def, , PAGE_56,
__PAGE_56_tail                  = $380A00 ; const, public, def, , PAGE_56,
CRT_ORG_PAGE_56                 = $380000 ; const, local, , zxn_crt_asm_m4, , zxn_crt.asm.m4:2384
__register_sp                   = $6000 ; const, local, , zxn_crt_asm_m4, , zxn_crt.asm.m4:155
"""


def run(text, *opts):
    with tempfile.TemporaryDirectory() as d:
        path = os.path.join(d, "app.map")
        with open(path, "w") as f:
            f.write(text)
        out, err = io.StringIO(), io.StringIO()
        with redirect_stdout(out), redirect_stderr(err):
            rc = mapcheck.main(["mapcheck.py", path, *opts])
    return rc, out.getvalue(), err.getvalue()


class MapcheckTest(unittest.TestCase):
    def test_under_budget(self):
        rc, out, err = run(MAP)
        self.assertEqual(rc, 0, err)
        self.assertIn("resident 0x8000-0xB6A0: 2144 bytes free", out)     # 0xBF00 - 0xB6A0
        self.assertIn("BANK_24: 7076 bytes, 9308 free", out)               # 16384 - 0x1BA4
        self.assertIn("BANK_25: 4096 bytes, 11776 free", out)             # 15,872: test_bank25_limit
        self.assertIn("BANK_26: 0 bytes, 16384 free", out)
        self.assertIn("BANK_27: 0 bytes, 16384 free", out)
        self.assertIn("BANK_29: 11264 bytes, 5120 free", out)             # NOTES (screens.h SB_NOTES)
        self.assertIn("BANK_30: 2048 bytes, 14336 free", out)             # SB_SONG: 16 KB
        self.assertIn("BANK_31: 4096 bytes, 4096 free", out)              # SB_FILES: 8 KB (slot 7 is its data)
        self.assertIn("BANK_32: 1024 bytes, 7168 free", out)              # SB_OPEN: 8 KB (slot 7 the list page)
        self.assertIn("PAGE_56 0x0000-0x0A00: 1536 bytes free", out)      # 0x1000 - 0x0A00

    def test_resident_over(self):
        rc, _, err = run(MAP.replace("$B6A0", "$C010"))
        self.assertEqual(rc, 1)
        self.assertIn("resident", err)

    def test_resident_at_limit_passes(self):
        rc, out, _ = run(MAP.replace("$B6A0", "$BF00"))
        self.assertEqual(rc, 0)
        self.assertIn("0 bytes free", out)

    def test_bank_over(self):
        size = "__BANK_25_size                  = "
        rc, _, err = run(MAP.replace(size + "$1000", size + "$4010"))   # 16,400 bytes
        self.assertEqual(rc, 1)
        self.assertIn("BANK_25", err)

    def test_bank_29_over(self):
        size = "__BANK_29_size                  = "
        rc, _, err = run(MAP.replace(size + "$2C00", size + "$4001"))
        self.assertEqual(rc, 1)
        self.assertIn("BANK_29", err)

    def test_bank_29_missing(self):
        rc, _, err = run(MAP.replace("__BANK_29_size", "__BANK_99_size"))
        self.assertEqual(rc, 1)
        self.assertIn("__BANK_29_size is not in the map", err)

    def test_bank31_over_8k_fails(self):
        size = "__BANK_31_size                  = "
        rc, _, err = run(MAP.replace(size + "$1000", size + "$2001"))   # 8,193 bytes
        self.assertEqual(rc, 1)
        self.assertIn("BANK_31: 8193 bytes is over 8192", err)
        rc, _, err = run(MAP.replace(size + "$1000", size + "$2000"))   # 8,192 bytes: at the limit
        self.assertEqual(rc, 0, err)

    def test_bank32_over_8k_fails(self):
        size = "__BANK_32_size                  = "
        rc, _, err = run(MAP.replace(size + "$0400", size + "$2001"))
        self.assertEqual(rc, 1)
        self.assertIn("BANK_32", err)

    def test_bank33_limit(self):
        """Bank 33 (SB_PAGES, the page screens of plan 5b) holds at most 13,568 bytes, up to its buffers at 0xF500 in
        its second page: pg_fetch maps the second bulk page into slot 6, so slot 7 stays the bank (plan 5b task 5)."""
        rc, out, err = run(MAP)
        self.assertEqual(rc, 0, err)
        self.assertIn("BANK_33: 6144 bytes, 7424 free", out)
        size = "__BANK_33_size                  = "
        rc, out, err = run(MAP.replace(size + "$1800", size + "$3500"))   # 13,568 bytes: at the limit
        self.assertEqual(rc, 0, err)
        self.assertIn("BANK_33: 13568 bytes, 0 free", out)
        rc, _, err = run(MAP.replace(size + "$1800", size + "$3501"))
        self.assertEqual(rc, 1)
        self.assertIn("BANK_33: 13569 bytes is over 13568", err)
        rc, _, err = run(MAP.replace("__BANK_33_size", "__BANK_99_size"))
        self.assertEqual(rc, 1)
        self.assertIn("__BANK_33_size is not in the map", err)

    def test_bank25_limit(self):
        """Bank 25 (SB_CARDS and SB_LFILES: cards.c, and lfiles.c with the platform nbfiles.c) holds at most 15,872
        bytes, up to the buffer of the files step at 0xFE00 in its second page (lfiles_ram.asm, 512 bytes)."""
        size = "__BANK_25_size                  = "
        rc, out, err = run(MAP.replace(size + "$1000", size + "$3E00"))   # 15,872 bytes: at the limit
        self.assertEqual(rc, 0, err)
        self.assertIn("BANK_25: 15872 bytes, 0 free", out)
        rc, _, err = run(MAP.replace(size + "$1000", size + "$3E01"))
        self.assertEqual(rc, 1)
        self.assertIn("BANK_25: 15873 bytes is over 15872", err)

    def test_bank34_limit(self):
        """Bank 34 (SB_HOME: HOME, ABOUT and the logo, plan 5b task 6) holds at most 15,360 bytes, up to its buffers
        at 0xFC00 in its second page (home_ram.asm: the image pg_fetch copies with the bulk page in slot 6)."""
        rc, out, err = run(MAP)
        self.assertEqual(rc, 0, err)
        self.assertIn("BANK_34: 5120 bytes, 10240 free", out)
        size = "__BANK_34_size                  = "
        rc, out, err = run(MAP.replace(size + "$1400", size + "$3C00"))   # 15,360 bytes: at the limit
        self.assertEqual(rc, 0, err)
        self.assertIn("BANK_34: 15360 bytes, 0 free", out)
        rc, _, err = run(MAP.replace(size + "$1400", size + "$3C01"))
        self.assertEqual(rc, 1)
        self.assertIn("BANK_34: 15361 bytes is over 15360", err)
        rc, _, err = run(MAP.replace("__BANK_34_size", "__BANK_98_size"))
        self.assertEqual(rc, 1)
        self.assertIn("__BANK_34_size is not in the map", err)
        size = "__BANK_34_size                  = "
        rc, out, err = run(MAP.replace(size + "$1400", size + "$2000"), "--limit", "34=8192")
        self.assertEqual(rc, 0, err)
        self.assertIn("BANK_34: 8192 bytes, 0 free", out)

    def test_bank35_limit(self):
        """Bank 35 (SB_LAUNCH: launch.c with nbboot.c, uart.c, nbboot_next.c, nbver.c and nbb, plan 6 task 6) holds
        at most 8,192 bytes: MMU slot 7 is the window of nbboot_next.c onto the boot and ring pages, so only slot 6
        holds it; bank 36 (SB_LSCREEN: the texts and the install screen) at most 8,192 as well."""
        rc, out, err = run(MAP)
        self.assertEqual(rc, 0, err)
        self.assertIn("BANK_35: 7168 bytes, 1024 free", out)
        self.assertIn("BANK_36: 3072 bytes, 5120 free", out)
        for b, old in ((35, "$1C00"), (36, "$0C00")):
            size = "__BANK_%d_size                  = " % b
            rc, out, err = run(MAP.replace(size + old, size + "$2000"))   # 8,192 bytes: at the limit
            self.assertEqual(rc, 0, err)
            self.assertIn("BANK_%d: 8192 bytes, 0 free" % b, out)
            rc, _, err = run(MAP.replace(size + old, size + "$2001"))
            self.assertEqual(rc, 1)
            self.assertIn("BANK_%d: 8193 bytes is over 8192" % b, err)
            rc, _, err = run(MAP.replace("__BANK_%d_size" % b, "__BANK_97_size"))
            self.assertEqual(rc, 1)
            self.assertIn("__BANK_%d_size is not in the map" % b, err)

    def test_picture_banks(self):
        """Banks 37, 38 and 39 (the header picture, lpic_data.asm) are in the map of a build with the picture only,
        each a full bank: 16,384 bytes at most. A map without them passes."""
        pic = "".join("__BANK_%d_size                  = $%04X ; const, public, def, , BANK_%d,\n" % (b, 0x4000, b)
                      for b in (37, 38, 39))
        rc, out, err = run(MAP + pic)
        self.assertEqual(rc, 0, err)
        for b in (37, 38, 39):
            self.assertIn("BANK_%d: 16384 bytes, 0 free" % b, out)
        rc, out, err = run(MAP)
        self.assertEqual(rc, 0, err)
        self.assertNotIn("BANK_37", out)
        rc, out, err = run(MAP + pic.replace("$4000", "$0000"))          # z88dk lists every bank, empty ones at 0
        self.assertEqual(rc, 0, err)
        self.assertNotIn("BANK_37", out)
        rc, _, err = run(MAP + pic.replace("$4000 ; const, public, def, , BANK_38", "$4001 ; const, public, def, , "
                                           "BANK_38"))
        self.assertEqual(rc, 1)
        self.assertIn("BANK_38: 16385 bytes, not 16384", err)

    def test_picture_banks_all_or_none(self):
        """The picture is the three banks whole: one of them empty, missing or short fails."""
        lines = ["__BANK_%d_size                  = $4000 ; const, public, def, , BANK_%d,\n" % (b, b)
                 for b in (37, 38, 39)]
        rc, _, err = run(MAP + lines[0] + lines[1])                    # BANK_39 not in the map
        self.assertEqual(rc, 1)
        self.assertIn("BANK_39: 0 bytes, not 16384", err)
        rc, _, err = run(MAP + lines[0] + lines[1].replace("$4000", "$0000") + lines[2])
        self.assertEqual(rc, 1)
        self.assertIn("BANK_38: 0 bytes, not 16384", err)
        rc, _, err = run(MAP + lines[0].replace("$4000", "$3FFF") + lines[1] + lines[2])
        self.assertEqual(rc, 1)
        self.assertIn("BANK_37: 16383 bytes, not 16384", err)

    def test_picture_option(self):
        """--picture (a build with the picture: next/app.mk PICTURE) needs banks 37 to 39 all there, 16,384 bytes
        each: a map without them, or with one empty or short, fails."""
        lines = ["__BANK_%d_size                  = $4000 ; const, public, def, , BANK_%d,\n" % (b, b)
                 for b in (37, 38, 39)]
        rc, out, err = run(MAP + "".join(lines), "--picture")
        self.assertEqual(rc, 0, err)
        self.assertIn("BANK_39: 16384 bytes, 0 free (the picture)", out)
        rc, _, err = run(MAP, "--picture")
        self.assertEqual(rc, 1)
        for b in (37, 38, 39):
            self.assertIn("BANK_%d: 0 bytes, not 16384" % b, err)
        rc, _, err = run(MAP + "".join(line.replace("$4000", "$0000") for line in lines), "--picture")
        self.assertEqual(rc, 1)
        self.assertIn("BANK_37: 0 bytes, not 16384", err)
        rc, _, err = run(MAP + lines[0] + lines[1] + lines[2].replace("$4000", "$3000"), "--picture")
        self.assertEqual(rc, 1)
        self.assertIn("BANK_39: 12288 bytes, not 16384", err)
        size = "__BANK_33_size                  = "
        rc, out, err = run(MAP.replace(size + "$1800", size + "$2000") + "".join(lines), "--limit", "33=8192",
                           "--picture")
        self.assertEqual(rc, 0, err)
        self.assertIn("BANK_33: 8192 bytes, 0 free", out)
        self.assertEqual(run(MAP, "--picture", "--picture")[0], 2)

    def test_install_buffer_banks(self):
        """Banks 9, 10 and 11 are the buffer of the install screen (Layer 2, lpic_copy): nothing of the NEX goes
        there. z88dk lists every bank: at 0 bytes it is empty."""
        for b in (9, 10, 11):
            line = "__BANK_%d_size                  = $0000 ; const, public, def, , BANK_%d,\n" % (b, b)
            rc, _, err = run(MAP + line)
            self.assertEqual(rc, 0, err)
            line = "__BANK_%d_size                  = $0010 ; const, public, def, , BANK_%d,\n" % (b, b)
            rc, _, err = run(MAP + line)
            self.assertEqual(rc, 1)
            self.assertIn("BANK_%d: the install buffer (banks 9 to 11) is in the map" % b, err)

    def test_fd_nex(self):
        """__z_fd_nex (main.c _z_fd_nex) must be in the map: appmake writes its address into the NEX header (bytes
        140-141) only then, and the NEX loader writes the handle of the open file there (spec row 208)."""
        rc, out, err = run(MAP)
        self.assertEqual(rc, 0, err)
        self.assertIn("__z_fd_nex at 0xBC8C", out)
        rc, _, err = run("\n".join(line for line in MAP.splitlines() if "__z_fd_nex" not in line))
        self.assertEqual(rc, 1)
        self.assertIn("__z_fd_nex is not in the map", err)

    def test_limit_option(self):
        """--limit BANK=BYTES sets another limit for one of the banks with their own (25, 31 to 36); the others
        keep theirs."""
        size = "__BANK_33_size                  = "
        rc, out, err = run(MAP.replace(size + "$1800", size + "$2000"), "--limit", "33=8192")
        self.assertEqual(rc, 0, err)
        self.assertIn("BANK_33: 8192 bytes, 0 free", out)
        rc, _, err = run(MAP.replace(size + "$1800", size + "$2001"), "--limit", "33=8192")
        self.assertEqual(rc, 1)
        self.assertIn("BANK_33: 8193 bytes is over 8192", err)
        size = "__BANK_31_size                  = "
        rc, _, err = run(MAP.replace(size + "$1000", size + "$2001"), "--limit", "33=8192")
        self.assertEqual(rc, 1)
        self.assertIn("BANK_31: 8193 bytes is over 8192", err)
        self.assertEqual(run(MAP, "--limit", "30=9000")[0], 2)            # not a bank of its own limit
        self.assertEqual(run(MAP, "--limit", "33=16385")[0], 2)           # more than a bank
        self.assertEqual(run(MAP, "--limit")[0], 2)

    def test_bank30_16k_ok(self):
        size = "__BANK_30_size                  = "
        rc, out, err = run(MAP.replace(size + "$0800", size + "$4000"))   # 16,384 bytes: a full bank
        self.assertEqual(rc, 0, err)
        self.assertIn("BANK_30: 16384 bytes, 0 free", out)
        rc, _, err = run(MAP.replace(size + "$0800", size + "$4001"))
        self.assertEqual(rc, 1)
        self.assertIn("BANK_30", err)

    def test_page_over(self):
        rc, _, err = run(MAP.replace("$380A00", "$381010"))
        self.assertEqual(rc, 1)
        self.assertIn("PAGE_56", err)

    def test_page_not_at_org_0(self):
        # CRT_ORG_PAGE_56 left at the z88dk default (0xC000): the page would not run in MMU slot 0
        text = MAP.replace("$380000 ; const, public", "$38C000 ; const, public").replace("$380A00", "$38CA00")
        rc, _, err = run(text)
        self.assertEqual(rc, 1)
        self.assertIn("PAGE_56", err)

    def test_stack(self):
        # REGISTER_SP left at the z88dk default, or set by a #pragma output in a source compiled on its own
        rc, _, err = run(MAP.replace("$6000 ; const, local", "$FF58 ; const, local"))
        self.assertEqual(rc, 1)
        self.assertIn("stack: __register_sp 0xFF58, not 0x6000", err)
        rc, _, err = run("\n".join(line for line in MAP.splitlines() if "__register_sp" not in line))
        self.assertEqual(rc, 1)
        self.assertIn("__register_sp is not in the map", err)

    def test_missing_symbol(self):
        rc, _, err = run("\n".join(line for line in MAP.splitlines() if "__BSS_END_tail" not in line))
        self.assertEqual(rc, 1)
        self.assertIn("__BSS_END_tail", err)

    def test_symbols_drop_module_and_file(self):
        a = "_f = $8123 ; addr, public, def, mod_a, CODE, /tmp/a/x.c:10\n"
        b = "_f = $8123 ; addr, public, def, mod_b, CODE, /var/q/y.c:99\n"
        self.assertEqual(mapcheck.symbols(a), mapcheck.symbols(b))
        self.assertEqual(mapcheck.symbols(a), ["_f 8123 addr public def CODE"])

    def test_symbols_keep_value_scope_section(self):
        text = (
            "__BANK_24_head = $C000 ; const, public, def, , BANK_24,\n"
            "_x = $c001 ; const, local, def, m1, BANK_24,\n"
            "_x = $c001 ; const, local, def, m2, BANK_24,\n"
            "garbage line\n"
        )
        self.assertEqual(mapcheck.symbols(text), [
            "__BANK_24_head C000 const public def BANK_24",
            "_x C001 const local def BANK_24",
            "_x C001 const local def BANK_24",
        ])

    def test_symbols_sorted(self):
        text = "_b = $2 ; const, public, def, , CODE,\n_a = $9 ; const, public, def, , CODE,\n"
        self.assertEqual(mapcheck.symbols(text), ["_a 9 const public def CODE", "_b 2 const public def CODE"])

    def test_symbols_cli(self):
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "app.map")
            with open(path, "w") as f:
                f.write(MAP)
            buf = io.StringIO()
            with redirect_stdout(buf):
                rc = mapcheck.main(["mapcheck.py", "--symbols", path])
        out = buf.getvalue()
        self.assertEqual(rc, 0)
        self.assertIn("__BANK_24_head 30C000 const public def BANK_24\n", out)
        self.assertEqual(out.splitlines(), sorted(out.splitlines()))


if __name__ == "__main__":
    unittest.main()
