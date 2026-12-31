#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Write the engine's scene programs as GLSL files for the OpenGL reference device.

usage: write_glsl.py DIRECTORY
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from engine_shaders import GUI, PROGRAMS, EngineShaders  # noqa: E402


def main():
    out = Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    shaders = EngineShaders()
    for program in PROGRAMS:
        (out / f"{program}.vert").write_text(shaders.glsl(program, "vertex"))
        (out / f"{program}.frag").write_text(shaders.glsl(program, "fragment"))
    for program in ("GuiColor", "GuiTexture"):
        (out / f"{program}.vert").write_text(GUI["vertex"])
        (out / f"{program}.frag").write_text(GUI[program])


if __name__ == "__main__":
    main()
