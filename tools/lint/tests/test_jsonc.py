import contextlib
import io
import json
import os
import tempfile
import unittest

from jsonc import main, strip as strip_jsonc

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))


class JsoncTests(unittest.TestCase):
    def test_line_comment_removed(self):
        self.assertEqual(json.loads(strip_jsonc('{"a": 1 // c\n}')), {"a": 1})

    def test_block_comment_removed(self):
        self.assertEqual(json.loads(strip_jsonc('{/* c */ "a": 1}')), {"a": 1})

    def test_slashes_inside_string_kept(self):
        self.assertEqual(json.loads(strip_jsonc('{"u": "https://x//y"}')), {"u": "https://x//y"})

    def test_escaped_quote_in_string(self):
        self.assertEqual(json.loads(strip_jsonc('{"q": "a\\"//b"}')), {"q": 'a"//b'})

    def test_trailing_commas_removed(self):
        self.assertEqual(json.loads(strip_jsonc('{"a": [1, 2,],}')), {"a": [1, 2]})

    def test_main_reports_file_and_line(self):
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "bad.json")
            with open(path, "w") as f:
                f.write('{\n"x": 1,\n"a": ,\n"b": 2\n}\n')
            err = io.StringIO()
            with contextlib.redirect_stderr(err):
                rc = main([path])
            self.assertEqual(rc, 1)
            self.assertIn(path + ":3:", err.getvalue())

    def test_repo_vscode_files_pass(self):
        old = os.getcwd()
        os.chdir(ROOT)
        try:
            self.assertEqual(main([".vscode/launch.json", ".vscode/tasks.json"]), 0)
        finally:
            os.chdir(old)


if __name__ == "__main__":
    unittest.main()
