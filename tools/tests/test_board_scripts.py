#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Runs the install scripts for the board against a made-up system folder."""
import gzip
import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

TOOLS = Path(__file__).resolve().parents[1]
RELEASE = "6.6.10-test"
SET = ["CONFIG_SMP=y", "CONFIG_HZ=250", 'CONFIG_NAME="a b"']


class BoardScripts(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.top = Path(folder.name)
        self.package, self.root = self.top / "kvgpu-kart", self.top / "root"
        shutil.copytree(TOOLS / "board", self.package)
        for name in ("kernel/kvgpu.ko", "firmware/kvgpu.dtbo", "firmware/shell.json", "bin/kvgpu-selftest", "test/drm_test",
                     "test/kvgpu_test", "kvgpu-oyun/bin/amnesia-the-dark-descent", "kvgpu-oyun/kvgpu-oyun.sh", "kvgpu-oyun/kvgpu-dayaniklilik.sh"):
            path = self.package / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
            path.chmod(0o644)  # as after an unpacking on Windows
        (self.package / "kernel/release").write_text(RELEASE + "\n")
        (self.package / "kernel/options_set").write_text("\n".join(SET) + "\n")
        (self.package / "kernel/options_unset").write_text("CONFIG_MEMCG\nCONFIG_XEN\n")
        (self.package / "kvgpu.bit.bin").write_bytes(bytes(1000001))
        (self.root / "lib/modules" / RELEASE).mkdir(parents=True)
        (self.root / "usr/bin").mkdir(parents=True)
        (self.root / "usr/bin/other").touch()

    def run_script(self, name, options=(), config=(), release=RELEASE):
        path = self.top / "config.gz"
        lines = [*SET, "# CONFIG_MEMCG is not set", "CONFIG_MEMCG_OTHER=y", *config]
        path.write_bytes(gzip.compress(("\n".join(lines) + "\n").encode()))
        environment = {"PATH": os.environ["PATH"], "KVGPU_ROOT": str(self.root), "KVGPU_CONFIG": str(path), "KVGPU_RELEASE": release}
        return subprocess.run(["sh", str(self.package / name), *options], env=environment, capture_output=True, text=True, timeout=60)

    def files(self):
        return sorted(str(p.relative_to(self.root)) for p in self.root.rglob("*") if not p.is_dir() or p.is_symlink())

    def refused(self, text, **arguments):
        done = self.run_script("kur.sh", **arguments)
        self.assertEqual(done.returncode, 1, done.stdout)
        self.assertIn(text, done.stderr)
        self.assertEqual(self.files(), ["usr/bin/other"])

    def test_install_twice_and_remove(self):
        for _ in range(2):
            done = self.run_script("kur.sh")
            self.assertEqual(done.returncode, 0, done.stderr)
        files = self.files()
        for name in ("lib/modules/%s/updates/kvgpu.ko" % RELEASE, "lib/firmware/xilinx/kvgpu/kvgpu.bit.bin",
                     "lib/firmware/xilinx/kvgpu/kvgpu.dtbo", "lib/firmware/xilinx/kvgpu/shell.json", "opt/kvgpu/bin/amnesia-the-dark-descent",
                     "opt/kvgpu/bin/kvgpu-selftest", "opt/kvgpu/test/drm_test", "opt/kvgpu/kaldir.sh", "usr/bin/kvgpu-oyun"):
            self.assertIn(name, files)
        self.assertFalse([name for name in files if ".new" in name])
        for name in ("bin/amnesia-the-dark-descent", "bin/kvgpu-selftest", "test/kvgpu_test", "kvgpu-oyun.sh"):
            self.assertTrue(os.access(self.root / "opt/kvgpu" / name, os.X_OK), name)
        self.assertEqual(os.readlink(self.root / "usr/bin/kvgpu-selftest"), "/opt/kvgpu/bin/kvgpu-selftest")
        self.assertEqual(self.run_script("kaldir.sh").returncode, 0)
        self.assertEqual(self.files(), ["usr/bin/other"])

    def test_update(self):
        self.assertEqual(self.run_script("guncelle.sh").returncode, 1)
        self.assertEqual(self.files(), ["usr/bin/other"])
        self.assertEqual(self.run_script("kur.sh").returncode, 0)
        before = self.files()
        (self.package / "kvgpu.bit.bin").unlink()
        (self.package / "kvgpu-oyun/bin/amnesia-the-dark-descent").write_text("newer")
        done = self.run_script("guncelle.sh")
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(self.files(), before)
        game = self.root / "opt/kvgpu/bin/amnesia-the-dark-descent"
        self.assertEqual(game.read_text(), "newer")
        self.assertTrue(os.access(game, os.X_OK))

    def test_check_changes_nothing(self):
        done = self.run_script("kur.sh", options=["--check"])
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(self.files(), ["usr/bin/other"])

    def test_other_kernel(self):
        self.refused("6.6.11", release="6.6.11")

    def test_option_that_the_module_does_not_know(self):
        self.refused("does not know CONFIG_XEN\n", config=["CONFIG_XEN=y"])

    def test_option_with_another_value(self):
        with open(self.package / "kernel/options_set", "a") as file:
            file.write("CONFIG_NR_CPUS=8\n")
        self.refused("wants CONFIG_NR_CPUS=8", config=["CONFIG_NR_CPUS=256"])
        self.assertIn("CONFIG_NR_CPUS=256", (self.package / "cekirdek-ayarlari.txt").read_text())

    def test_bitstream(self):
        (self.package / "kvgpu.bit.bin").write_bytes(b"short")
        self.refused("not complete")
        (self.package / "kvgpu.bit.bin").unlink()
        self.refused("put kvgpu.bit.bin")


if __name__ == "__main__":
    unittest.main()
