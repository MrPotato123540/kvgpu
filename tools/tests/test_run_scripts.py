#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Runs the scripts of the packages with a made-up game and a program that only
writes down how it was called."""
import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

TOOLS = Path(__file__).resolve().parents[1]
MAPS = ["ch01/00_a", "ch01/01_b", "ch01/02_c", "ch02/10_d", "ch02/11_e", "ch03/20_f", "ch03/21_g", "ch03/22_h"]
FAKE = """#!/bin/sh
echo "$LC_ALL ${0##*/} $*" >> "$CALLS"
while [ $# -gt 0 ]; do [ "$1" = --bench ] && list=$2; shift; done
for map in $(echo "$list" | tr , ' '); do [ -f "$map" ] || exit 1; echo "bench: map=$map load_ms=1 memory_mb=2"; done
"""


class RunScripts(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.game = self.root / "The Game"
        (self.game / "config").mkdir(parents=True)
        (self.game / "config/main_init.cfg").touch()
        for name in MAPS:  # the game keeps its maps one folder deeper than the test scenes
            path = self.game / "maps/main" / (name + ".map")
            path.parent.mkdir(parents=True, exist_ok=True)
            path.touch()

    def run_script(self, kind, script, *options, program="amnesia-the-dark-descent"):
        package = self.root / kind
        shutil.copytree(TOOLS / kind, package)
        (package / "bin").mkdir()
        shutil.copy(TOOLS / "game/which_game.sh", package)
        for name in ("amnesia-the-dark-descent", "amnesia-a-machine-for-pigs"):
            (package / "bin" / name).write_text(FAKE)
            (package / "bin" / name).chmod(0o755)
        calls = self.root / "calls"
        environment = {"PATH": os.environ["PATH"], "HOME": str(self.root), "CALLS": str(calls), "KVGPU_DEVICE": "null"}
        done = subprocess.run(["sh", str(package / script), "--game", str(self.game), "--out", str(self.root / "out"), *options],
                              env=environment, capture_output=True, text=True, timeout=60)
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        self.assertNotIn("locale", done.stderr)
        lines = calls.read_text().splitlines()
        # "C" exists on every system, C.UTF-8 does not exist on PetaLinux.
        self.assertTrue(all(line.startswith("C %s " % program) for line in lines), lines)
        return [line.split("--bench ")[1].split()[0] for line in lines]

    def test_bench(self):
        four = ["maps/main/%s.map" % MAPS[i] for i in (0, 2, 4, 6)]
        self.assertEqual(self.run_script("bench", "run_bench.sh"), four)

    def test_preview(self):
        four = ["maps/main/%s.map" % MAPS[i] for i in (0, 2, 4, 6)]
        self.assertEqual(self.run_script("preview", "onizleme.sh", "--tour", "5"), four)

    def test_endurance(self):
        lists = self.run_script("game", "kvgpu-dayaniklilik.sh", "--minutes", "0")
        self.assertEqual(lists, [",".join("maps/main/%s.map" % name for name in MAPS)])

    def test_program_is_seen_from_the_folder(self):
        (self.game / "aamfp.exe").touch()
        for kind, script, options in (("bench", "run_bench.sh", ()), ("preview", "onizleme.sh", ("--tour", "5")),
                                      ("game", "kvgpu-dayaniklilik.sh", ("--minutes", "0"))):
            with self.subTest(script):
                self.run_script(kind, script, *options, program="amnesia-a-machine-for-pigs")
                (self.root / "calls").unlink()

    def test_program_by_name(self):
        name = "amnesia-a-machine-for-pigs"
        self.run_script("preview", "onizleme.sh", "--tour", "5", "--program", name, program=name)


if __name__ == "__main__":
    unittest.main()
