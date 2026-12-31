#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Read the reports of vivado/ooc.tcl and vivado/build.tcl.

usage: read_reports.py [FOLDER ...] [--paths N] [--no-limits]

FOLDER holds utilization.rpt and timing_*.rpt, or subfolders that do
(reports/ooc). Default: reports/ooc and reports/impl. Prints LUT, FF, DSP, BRAM
and URAM with their share of the chip, the slack, and the worst paths. Exit code
1: something is above the limits of section 4.7 of the task list or too slow.
"""
import argparse
import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
# The whole XCK26 and the part that the complete design may use.
CHIP = {"LUT": 117120, "FF": 234240, "DSP": 1248, "BRAM": 144, "URAM": 64}
LIMIT = {"LUT": 0.70 * 117120, "DSP": 0.50 * 1248, "BRAM": 0.70 * 144, "URAM": 60}
ROWS = {"CLB LUTs": "LUT", "CLB Registers": "FF", "DSPs": "DSP", "Block RAM Tile": "BRAM", "URAM": "URAM"}


def utilization(text):
    found = {}
    for line in text.splitlines():
        cells = [c.strip() for c in line.strip().strip("|").split("|")]
        name = cells[0].rstrip("*").strip()
        if len(cells) > 4 and name in ROWS and ROWS[name] not in found:
            found[ROWS[name]] = float(cells[1])
    return found


def summary(text):
    """WNS, TNS and WHS of the design timing summary in ns; None without constraints."""
    lines = text.splitlines()
    for i, line in enumerate(lines):
        if "WNS(ns)" in line and "TNS(ns)" in line and "WHS(ns)" in line:
            names = re.findall(r"[A-Z]+\(ns\)|[A-Z]+ (?:Failing|Total) Endpoints", line)
            values = lines[i + 2].split()
            row = dict(zip(names, values))
            return {k: None if row[f"{k}(ns)"] == "NA" else float(row[f"{k}(ns)"]) for k in ("WNS", "TNS", "WHS")}
    return None


def paths(text):
    result = []
    for part in re.split(r"(?m)^Slack ", text)[1:]:
        def field(name, pattern=r"(\S+)"):
            found = re.search(rf"^\s*{name}:\s*{pattern}", part, re.M)
            return found.groups() if found else ("?",) * (re.compile(pattern).groups)
        slack = re.search(r":\s*(-?[\d.]+)ns", part.split("\n", 1)[0])
        if not slack:
            continue
        delay = field("Data Path Delay", r"([\d.]+)ns\s+\(logic ([\d.]+)ns.*?route ([\d.]+)ns")
        result.append({"slack": float(slack.group(1)), "from": field("Source")[0], "to": field("Destination")[0],
                       "levels": field("Logic Levels", r"(\d+)")[0], "delay": delay[0], "logic": delay[1], "route": delay[2]})
    return sorted(result, key=lambda p: p["slack"])


def read(folder):
    def text(name):
        path = folder / name
        return path.read_text(errors="replace") if path.exists() else ""
    return {"used": utilization(text("utilization.rpt")), "timing": summary(text("timing_summary.rpt")),
            "paths": paths(text("timing_paths.rpt"))}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("folder", nargs="*", type=Path)
    parser.add_argument("--paths", type=int, default=10)
    parser.add_argument("--no-limits", action="store_true")
    args = parser.parse_args()
    folders = []
    for top in args.folder or [REPO / "reports/ooc", REPO / "reports/impl"]:
        if (top / "utilization.rpt").exists():
            folders.append(top)
        else:
            folders += sorted(p.parent for p in top.glob("*/utilization.rpt"))
    if not folders:
        sys.exit("no utilization.rpt found")

    bad = []
    print(f"{'design':18}" + "".join(f"{k:>16}" for k in CHIP) + f"{'WNS ns':>9}{'TNS ns':>10}{'WHS ns':>8}")
    reports = {}
    for folder in folders:
        name = folder.name
        reports[name] = r = read(folder)
        line = f"{name:18}"
        for kind, all_of_it in CHIP.items():
            used = r["used"].get(kind)
            line += f"{'?':>16}" if used is None else f"{used:>9g} {100 * used / all_of_it:4.1f} %"
            if used is None:
                bad.append(f"{name}: no {kind} in the report")
            elif kind in LIMIT and used > LIMIT[kind] and not args.no_limits:
                bad.append(f"{name}: {used:g} {kind}, limit {LIMIT[kind]:g}")
        timing = r["timing"]
        for key, width in (("WNS", 9), ("TNS", 10), ("WHS", 8)):
            value = timing[key] if timing else None
            line += f"{'?' if value is None else format(value, '.3f'):>{width}}"
        if not timing or timing["WNS"] is None:
            bad.append(f"{name}: no setup times in the report")
        elif timing["WNS"] < 0:
            bad.append(f"{name}: {-timing['WNS']:.3f} ns too slow")
        print(line)
    for name, r in reports.items():
        if not r["paths"] or not args.paths:
            continue
        print(f"\n{name}: worst paths (slack, delay = logic + route, levels, from -> to)")
        for p in r["paths"][:args.paths]:
            print(f"  {p['slack']:7.3f}  {p['delay']} = {p['logic']} + {p['route']}  {p['levels']:>2}  {p['from']} -> {p['to']}")
    if bad:
        print("\n" + "\n".join("PROBLEM " + b for b in bad))
    else:
        print("\nWithin all limits.")
    return int(bool(bad))


if __name__ == "__main__":
    sys.exit(main())
