# SPDX-License-Identifier: Apache-2.0
"""The numbers are invented; the layout is that of Vivado 2024.1."""
import contextlib
import io
import pathlib
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent))
import read_reports  # noqa: E402

UTILIZATION = """
1. CLB Logic
------------

+----------------------------+-------+-------+------------+-----------+-------+
|          Site Type         |  Used | Fixed | Prohibited | Available | Util% |
+----------------------------+-------+-------+------------+-----------+-------+
| CLB LUTs*                  | {lut} |     0 |          0 |    117120 | 41.94 |
|   LUT as Logic             | 41011 |     0 |          0 |    117120 | 35.02 |
| CLB Registers              | 43210 |     0 |          0 |    234240 | 18.45 |
| CARRY8                     |  2201 |     0 |          0 |     14640 | 15.03 |
+----------------------------+-------+-------+------------+-----------+-------+

3. BLOCKRAM
+-------------------+------+-------+------------+-----------+-------+
|     Site Type     | Used | Fixed | Prohibited | Available | Util% |
+-------------------+------+-------+------------+-----------+-------+
| Block RAM Tile    | 26.5 |     0 |          0 |       144 | 18.40 |
|   RAMB36/FIFO*    |   17 |     0 |          0 |       144 | 11.81 |
| URAM              |   60 |     0 |          0 |        64 | 93.75 |
+-------------------+------+-------+------------+-----------+-------+

4. ARITHMETIC
+----------------+------+-------+------------+-----------+-------+
| DSPs           |  238 |     0 |          0 |      1248 | 19.07 |
|   DSP48E2 only |  238 |       |            |           |       |
+----------------+------+-------+------------+-----------+-------+
"""
SUMMARY = """
------------------------------------------------------------------------------------------------
| Design Timing Summary
| ---------------------
------------------------------------------------------------------------------------------------

    WNS(ns)      TNS(ns)  TNS Failing Endpoints  TNS Total Endpoints      WHS(ns)      THS(ns)  THS Failing Endpoints  THS Total Endpoints     WPWS(ns)     TPWS(ns)  TPWS Failing Endpoints  TPWS Total Endpoints
    -------      -------  ---------------------  -------------------      -------      -------  ---------------------  -------------------     --------     --------  ----------------------  --------------------
{wns}     {tns}                     12               123456        0.011        0.000                      0               123456        1.958        0.000                       0                 45678
"""
PATHS = """
Slack (MET) :             0.213ns  (required time - arrival time)
  Source:                 gpu/pixels/a_reg[3]/C
                            (rising edge-triggered cell FDRE clocked by clk_pl_0  {rise@0.000ns fall@2.500ns period=5.000ns})
  Destination:            gpu/pixels/b_reg/D
  Path Group:             clk_pl_0
  Data Path Delay:        4.702ns  (logic 1.203ns (25.585%)  route 3.499ns (74.415%))
  Logic Levels:           9  (CARRY8=2 LUT4=1 LUT6=6)

Slack (VIOLATED) :        -0.187ns  (required time - arrival time)
  Source:                 gpu/geometry/c_reg/C
  Destination:            gpu/geometry/d_reg[7]/D
  Data Path Delay:        5.102ns  (logic 2.000ns (39.200%)  route 3.102ns (60.800%))
  Logic Levels:           14  (CARRY8=4 LUT6=10)
"""


class Reports(unittest.TestCase):
    def run_on(self, lut="49123", wns="0.213", tns="0.000", paths=PATHS):
        with tempfile.TemporaryDirectory() as folder:
            top = pathlib.Path(folder) / "impl"
            top.mkdir()
            (top / "utilization.rpt").write_text(UTILIZATION.replace("{lut}", lut))
            (top / "timing_summary.rpt").write_text(SUMMARY.replace("{wns}", wns).replace("{tns}", tns))
            (top / "timing_paths.rpt").write_text(paths)
            out = io.StringIO()
            with mock.patch.object(sys, "argv", ["read_reports.py", str(top)]), contextlib.redirect_stdout(out):
                code = read_reports.main()
            return code, out.getvalue(), read_reports.paths(paths)

    def test_values(self):
        code, text, paths = self.run_on()
        self.assertEqual(code, 0, text)
        for value in ("49123", "43210", "238", "26.5", "60", "0.213", "0.011"):
            self.assertIn(value, text)
        self.assertEqual([p["slack"] for p in paths], [-0.187, 0.213])
        self.assertEqual((paths[0]["to"], paths[0]["levels"], paths[0]["route"]), ("gpu/geometry/d_reg[7]/D", "14", "3.102"))

    def test_limits(self):
        code, text, _ = self.run_on(lut="90000")
        self.assertEqual(code, 1)
        self.assertIn("90000 LUT, limit 81984", text)
        code, text, _ = self.run_on(wns="-0.187", tns="-3.250")
        self.assertEqual(code, 1)
        self.assertIn("0.187 ns too slow", text)

    def test_missing_numbers_are_a_problem(self):
        code, text, _ = self.run_on(wns="NA", tns="NA")
        self.assertEqual(code, 1)
        self.assertIn("no setup times", text)


if __name__ == "__main__":
    unittest.main()
