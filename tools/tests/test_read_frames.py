#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Checks read_frames.py on made-up frames."""
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import read_frames as rf  # noqa: E402

GPU = ["cycles", "busy", "vertices", "tri_in", "tri_setup", "raster", "fragments", "shaded", "written", "texels", "tex_miss",
       "stall_tex", "stall_geom", "axi_read", "axi_write"]


def frame(**values):
    row = {z + "_us": 0 for z in rf.CPU_ZONES}
    row.update({"gpu_" + c: 0 for c in GPU})
    row.update(frame=0, frame_us=0, gpu_wait_us=0, screen_wait_us=0)
    row.update(values)
    return row


def write(rows, folder, tail=""):
    path = Path(folder) / "kareler.csv"
    names = list(rows[0])
    path.write_text(",".join(names) + "\n" + "".join(",".join(str(r[n]) for n in names) + "\n" for r in rows) + tail)
    return path


class ReadFrames(unittest.TestCase):
    def test_gpu_limited(self):
        row = frame(frame_us=25000, logic_us=5000, backend_us=19000, other_us=1000, gpu_wait_us=15000, gpu_cycles=5000000, gpu_busy=4800000,
                    gpu_raster=4000000, gpu_stall_tex=1000000, gpu_stall_geom=300000, gpu_texels=2000, gpu_tex_miss=100, gpu_axi_read=1000000)
        with tempfile.TemporaryDirectory() as folder:
            result = rf.analyse(rf.load(write([row] * 10, folder)), 200)
        self.assertEqual(result["limits"], {"CPU": 0, "GPU": 1, "monitor": 0, "nothing": 0})
        self.assertAlmostEqual(result["zones"]["backend"], 4)
        self.assertAlmostEqual(sum(result["zones"].values()), 25)
        self.assertAlmostEqual(result["explained"], 0.96)
        self.assertAlmostEqual(result["gpu"]["busy_ms"], 24)
        self.assertAlmostEqual(sum(result["gpu"]["parts"].values()), 24)
        self.assertAlmostEqual(result["gpu"]["parts"]["clearing, loading, storing tiles"], 2.5)
        self.assertAlmostEqual(result["gpu"]["read_mb"], 16)

    def test_cpu_and_monitor(self):
        rows = [frame(frame_us=30000, physics_us=29000, other_us=1000), frame(frame_us=16667, logic_us=4000, backend_us=12667, screen_wait_us=12000)]
        with tempfile.TemporaryDirectory() as folder:
            result = rf.analyse(rf.load(write(rows, folder)), 200)
        self.assertEqual(result["limits"], {"CPU": 0.5, "GPU": 0, "monitor": 0.5, "nothing": 0})
        self.assertNotIn("gpu", result)

    def test_loads_and_cut_lines_are_left_out(self):
        rows = [frame(frame_us=4e6), frame(frame_us=20000, logic_us=20000)]
        with tempfile.TemporaryDirectory() as folder:
            self.assertEqual(len(rf.load(write(rows, folder, tail="1,2,3"))), 1)


if __name__ == "__main__":
    unittest.main()
