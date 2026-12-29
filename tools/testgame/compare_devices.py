#!/usr/bin/env python3
"""Draw the test scenes through the engine on several GPU devices and compare the pictures.

usage: compare_devices.py PROGRAM TESTGAME [--glsl DIR] [--map NAME ...] [--frames N] [--every N]
                          [--check A,B,DECIBEL ...] [--out DIR]

Devices are the names KVGPU_DEVICE accepts: "gl" runs the engine's own shaders
on Mesa llvmpipe, "ref" is the double precision model, "model" the bit exact
one.  All of them draw the same run of the game.  A --check fails when the PSNR between A and B is below DECIBEL for any
picture.  The defaults are the limits of F3.1 and F3.2.  Pictures with full
screen effects may differ more from "gl" (EFFECTS_LIMIT): the image trail feeds
an 8-bit picture back into itself, so a different rounding stays visible.
"""
import argparse
import os
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np


EFFECTS_LIMIT = 35


def read_ppm(path):
    data = path.read_bytes()
    head, pixels = data.split(b"\n", 1)
    magic, w, h, _ = head.split()
    assert magic == b"P6"
    return np.frombuffer(pixels, np.uint8).reshape(int(h), int(w), 3).astype(int)


def psnr(a, b):
    mse = ((a - b) ** 2).mean()
    return 99.0 if mse == 0 else 10 * np.log10(255 ** 2 / mse)


def draw(args, name, devices, out):
    for device in devices:
        (out / device).mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, SDL_VIDEODRIVER="dummy", ALSOFT_DRIVERS="null", HOME=str(out), KVGPU_DEVICE="+".join(devices),
               KVGPU_GLSL_DIR=str(args.glsl or ""), KVGPU_DUMP=f"{out} {args.every}", LP_NUM_THREADS="1")
    with open(out / "log.txt", "w") as log:
        code = subprocess.run([str(args.program), "-cwd", "--bench", f"{name}.map", "--frames", str(args.frames), "--warmup", "0",
                               "--csv", str(out / "times.csv")], cwd=args.testgame, env=env, stdout=log, stderr=log).returncode
    if code:
        sys.exit(f"{name}: exit code {code}\n" + (out / "log.txt").read_text()[-2000:])


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("program", type=lambda p: Path(p).resolve())
    parser.add_argument("testgame", type=Path)
    parser.add_argument("--glsl", type=lambda p: Path(p).resolve())
    parser.add_argument("--map", action="append")
    parser.add_argument("--frames", type=int, default=40)
    parser.add_argument("--every", type=int, default=10)
    parser.add_argument("--check", action="append")
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    checks = [c.split(",") for c in args.check or ["ref,gl,45", "model,ref,40"]]
    maps = args.map or sorted(p.stem for p in (args.testgame / "maps").glob("*.map"))
    devices = sorted({d for c in checks for d in c[:2]})
    failed = False
    with tempfile.TemporaryDirectory() as temporary:
        out = (args.out or Path(temporary)).resolve()
        with ThreadPoolExecutor(os.cpu_count()) as pool:
            list(pool.map(lambda m: draw(args, m, devices, out / m), maps))
        for name in maps:
            for a, b, limit in checks:
                files = sorted((out / name / a).glob("*.ppm"))
                assert files, f"{a} drew no pictures of {name}"
                values = [psnr(read_ppm(f), read_ppm(out / name / b / f.name)) for f in files]
                if name.endswith("_effects"):
                    limit = min(float(limit), EFFECTS_LIMIT)
                bad = min(values) < float(limit)
                failed |= bad
                worst = files[values.index(min(values))]
                print(f"{name:16} {a:>6} against {b:6} {len(values)} pictures, PSNR min {min(values):5.1f} mean "
                      f"{sum(values) / len(values):5.1f} dB, limit {limit}{'  FAILED' if bad else ''}")
                if bad:
                    apart = abs(read_ppm(worst) - read_ppm(out / name / b / worst.name)).max(2) > 8
                    rows, columns = np.nonzero(apart)
                    means = [read_ppm(p)[apart].mean(0).round().astype(int).tolist() for p in (worst, out / name / b / worst.name)]
                    print(f"  {worst.name}: {len(rows)} pixels differ by more than 8, x {columns.min()}..{columns.max()}, y {rows.min()}..{rows.max()}, mean {means[0]} and {means[1]}")
                    import base64, io
                    from PIL import Image
                    for d in (a, b):
                        data = io.BytesIO()
                        Image.open(out / name / d / worst.name).resize((640, 360)).save(data, "PNG")
                        print(f"PNG {d} {base64.b64encode(data.getvalue()).decode()}")
                    grid = apart.reshape(18, 40, 64, 20).mean((1, 3))  # where: one character for 20x40 pixels
                    print("\n".join("    " + "".join(" .:+*#"[int(np.ceil(5 * c))] for c in line) for line in grid))
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
