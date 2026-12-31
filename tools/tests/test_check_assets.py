# SPDX-License-Identifier: Apache-2.0
import pathlib
import sys
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent))
from check_assets import problem  # noqa: E402


class Problem(unittest.TestCase):
    def test_game_extensions_are_refused(self):
        for ext in "dds dae msh map ent mat hps ogg lang ps".split():
            self.assertIsNotNone(problem(f"engine/x.{ext}", b"text"), ext)
            self.assertIsNotNone(problem(f"docs/X.{ext.upper()}", b"text"), ext)

    def test_renamed_assets_are_refused(self):
        self.assertIn("DDS", problem("docs/notes.txt", b"DDS |\0\0\0" + b"\0" * 120))
        self.assertIn("COLLADA", problem("a.xml", b'\xef\xbb\xbf<?xml version="1.0"?>\n<COLLADA xmlns="x">'))
        self.assertIn("binary", problem("a.txt", b"abc\0def"))

    def test_sources_and_generated_scenes_pass(self):
        self.assertIsNone(problem("rtl/kv_tex.sv", b"module kv_tex;\n"))
        self.assertIsNone(problem("a.txt", b"BMW is not a bitmap, only two letters"))
        self.assertIsNone(problem("scenes/out/room.map", b"<Level>"))


if __name__ == "__main__":
    unittest.main()
