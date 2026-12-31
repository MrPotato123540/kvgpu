#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Say where the time of a frame goes, from a kareler.csv of the board.

usage: read_frames.py kareler.csv [...] [--clock MHZ]

Reads what "kvgpu-oyun" writes, played or with --bench. Every microsecond of a
frame belongs to one line of the first table: a part of the engine, waiting for
the GPU or waiting for the monitor. The second table splits the clocks of the
GPU. Frames above a second are map loads and left out.
"""
import argparse
import csv
import sys
from pathlib import Path

CPU_ZONES = ["logic", "physics", "skeleton", "particles", "sound", "visibility", "lights", "draw_prep", "gui", "backend", "idle", "other"]


def percentile(values, part):
    ordered = sorted(values)
    return ordered[int(part * (len(ordered) - 1) + 0.5)] if ordered else 0.0


def load(path):
    with open(path, newline="") as f:
        rows = []
        for row in csv.DictReader(f):
            if None in row or None in row.values():
                continue  # the program ended in the middle of a line
            rows.append({k: float(v) for k, v in row.items()})
    return [r for r in rows if r["frame_us"] < 1e6]


def analyse(rows, clock_mhz):
    """All times in ms per frame. The parts of "cpu" and "gpu" add up to their totals."""
    n = len(rows)
    mean = {k: sum(r[k] for r in rows) / n for k in rows[0]}
    zones = {z: mean[z + "_us"] / 1000 for z in CPU_ZONES}
    waits = {"wait for the GPU": mean["gpu_wait_us"] / 1000, "wait for the monitor": mean["screen_wait_us"] / 1000}
    zones["backend"] = max(0.0, zones["backend"] - sum(waits.values()))
    frame = mean["frame_us"] / 1000
    zones.update(waits)
    zones["outside the frame"] = max(0.0, frame - sum(zones.values()))

    limits = {"CPU": 0, "GPU": 0, "monitor": 0, "nothing": 0}
    for r in rows:
        if r["gpu_wait_us"] > 0.05 * r["frame_us"] and r["gpu_wait_us"] >= r["screen_wait_us"]:
            limits["GPU"] += 1
        elif r["screen_wait_us"] > 0.05 * r["frame_us"]:
            limits["monitor"] += 1
        elif r.get("idle_us", 0) > 0.05 * r["frame_us"]:
            limits["nothing"] += 1
        else:
            limits["CPU"] += 1

    result = {
        "frames": n, "frame_ms": frame, "fps": 1000 / frame if frame else 0,
        "p50": percentile([r["frame_us"] for r in rows], 0.5) / 1000,
        "p95": percentile([r["frame_us"] for r in rows], 0.95) / 1000,
        "p99": percentile([r["frame_us"] for r in rows], 0.99) / 1000,
        "zones": zones, "limits": {k: v / n for k, v in limits.items()},
        "explained": 1 - (zones["other"] + zones["outside the frame"]) / frame if frame else 0,
    }
    if mean["gpu_busy"] > 0:
        def ms(clocks):
            return clocks / (clock_mhz * 1000)
        busy = mean["gpu_busy"]
        pixels = max(0.0, mean["gpu_raster"] - mean["gpu_stall_tex"])
        rest = max(0.0, busy - mean["gpu_raster"] - mean["gpu_stall_geom"])
        result["gpu"] = {
            "busy_ms": ms(busy),
            "parts": {"pixels": ms(pixels), "waiting for texture blocks": ms(mean["gpu_stall_tex"]),
                      "waiting for triangles": ms(mean["gpu_stall_geom"]), "clearing, loading, storing tiles": ms(rest)},
            "misses_per_texel": mean["gpu_tex_miss"] / mean["gpu_texels"] if mean["gpu_texels"] else 0,
            "read_mb": mean["gpu_axi_read"] * 16 / 1e6, "written_mb": mean["gpu_axi_write"] * 16 / 1e6,
            "triangles": mean["gpu_tri_in"], "fragments": mean["gpu_fragments"], "shaded": mean["gpu_shaded"],
        }
    return result


def show(path, r):
    print(f"{path}: {r['frames']} frames, mean {r['frame_ms']:.2f} ms ({r['fps']:.1f} FPS), "
          f"p50 {r['p50']:.2f}, p95 {r['p95']:.2f}, p99 {r['p99']:.2f}")
    print("  limited by: " + ", ".join(f"{k} in {v:.0%} of the frames" for k, v in r["limits"].items()))
    for name, value in sorted(r["zones"].items(), key=lambda z: -z[1]):
        print(f"    {name:34s} {value:8.3f} ms  {value / r['frame_ms']:6.1%}")
    print(f"  explained: {r['explained']:.1%} of the frame (F8.1 asks for 90%)")
    if "gpu" not in r:
        print("  no GPU counters: a software device or the CPU measurement")
        return
    g = r["gpu"]
    print(f"  GPU busy {g['busy_ms']:.2f} ms per frame, {g['busy_ms'] / r['frame_ms']:.0%} of the time")
    for name, value in g["parts"].items():
        print(f"    {name:34s} {value:8.3f} ms  {value / g['busy_ms']:6.1%}")
    print(f"  {g['triangles']:.0f} triangles, {g['fragments']:.0f} fragments, {g['shaded']:.0f} shaded, "
          f"{g['misses_per_texel']:.3f} blocks read per texture sample, {g['read_mb']:.2f} MB read, {g['written_mb']:.2f} MB written")


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("files", nargs="+", type=Path)
    parser.add_argument("--clock", type=float, default=200, help="clock of the GPU in MHz (default: 200)")
    arguments = parser.parse_args()
    for path in arguments.files:
        rows = load(path)
        if not rows:
            print(f"{path}: no frames", file=sys.stderr)
            return 1
        show(path, analyse(rows, arguments.clock))
    return 0


if __name__ == "__main__":
    sys.exit(main())
