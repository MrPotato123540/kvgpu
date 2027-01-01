# kvgpu

A small fixed-function GPU for the FPGA of the Kria KV260 board, and everything needed to use it: specification, C++ models, SystemVerilog, Linux driver, Yocto layer and a port of the HPL2 game engine that draws with it.

The goal is to render a 640×360 scene at 30 FPS or more with a 200 MHz clock and show it at 1280×720.

> This repository contains no game files. The tests use scenes that our own code generates. To play the game you need your own copy.

## Status

*Amnesia: The Dark Descent* runs on the board with picture, sound, keyboard and mouse. *A Machine for Pigs* runs in the PC preview with generated scenes and has not been tried with the real game yet. Current numbers are in [`docs/STATUS.md`](docs/STATUS.md).

| Part | Status |
|---|---|
| Specification and C++ models | Done. At least 54 dB PSNR against the engine's own shaders |
| RTL | Done. Bit-exact with the model on 4000 random command lists |
| Vivado | Meets 200 MHz with 0.18 ns to spare, 40 % of the LUTs |
| Linux driver | Passes its tests in a virtual machine, on the board's own kernel |
| Board | The self test matches the model, the game runs at 27 to 49 ms per frame in the first chapter |

## How it works

```
engine (engine/)  ->  libkvgpu  ->  kvgpu.ko  ->  GPU (rtl/)  ->  DDR4  ->  DisplayPort
                         |
                         +->  C++ model or simulated RTL (no board needed)
```

The engine hands triangles, textures and light values to `libkvgpu`, which turns them into a command list. The GPU reads the list from memory, transforms the vertices, rasterizes the triangles and computes texture and one light per pixel. The result collects in a tile memory inside the chip. The finished picture goes to DDR4, and the display controller shows it without a copy.

| Folder | Contents |
|---|---|
| `docs/SPEC.md`, `spec/` | Specification, registers and packets |
| `model/` | Bit-exact model (`kvmodel`) and double precision reference (`refgpu`) |
| `rtl/`, `tb/` | The hardware and its Verilator tests |
| `libkvgpu/` | Command list library and board self test |
| `kernel/` | Linux DRM driver and device tree overlay |
| `vivado/` | Synthesis and bitstream scripts |
| `yocto/` | The `meta-kvgpu` layer for PetaLinux 2024.1 |
| `engine/` | HPL2 Handyman with our rendering back end, and the code of both games |
| `tools/` | Development environment, test scenes, packaging |

## Try it on a PC

You need Debian 12 or Ubuntu 22.04 or newer, about 10 GB of disk space, and up to an hour for the first setup. No board and no root access.

```sh
# Install compilers and tools into ~/.local/share/kvgpu-dev
tools/dev/setup.sh

# Build the engine for this PC with our GPU as the renderer
tools/dev/run.sh tools/build_engine.sh x64 kvgpu /work/build/x64

# Pack it with its libraries and the test scenes
tools/dev/run.sh tools/package.sh preview /work/build/x64 /work/build/kvgpu-onizleme.tar.xz

# Open a test scene. For your own copy of either game add: --game "/path/to/game"
tar -xJf build/kvgpu-onizleme.tar.xz -C build && build/kvgpu-onizleme/onizleme.sh
```

`run.sh` runs a command inside the installed environment, where the repository is `/work`. The software model draws the picture, so a frame takes about half a second.

With Docker, `docker build -t kvgpu-dev .` gives the same environment.

## Tests

```sh
# Models, library, self test and the driver's command check (under a minute)
cmake -S . -B build && cmake --build build && (cd build && ctest)

# RTL tests, short version. Without +count they take hours
tools/dev/run.sh tb/run.sh +count=20000
```

## Run it on the board

1. Synthesis and bitstream: [`vivado/README.md`](vivado/README.md)
2. Installation, self test and game: [`docs/PETALINUX.md`](docs/PETALINUX.md)
3. If something goes wrong: [`docs/DEBUGGING.md`](docs/DEBUGGING.md)

## Limits

- One light per object. No shadows, normal maps, specular, bloom or water reflections.
- Bilinear filtering, no blending between mip levels.
- The GPU uses physical addresses. The driver checks every command list before it runs.

## Licence

The licence depends on the folder:

- **Apache-2.0** ([`LICENSE`](LICENSE)): the GPU, its models, the library, the tools and the documents. Copyright 2026 MrPotato123540.
- **GPL-2.0-only** ([`kernel/LICENSE`](kernel/LICENSE)): the Linux driver in `kernel/`.
- **GPL-3.0-or-later** ([`engine/LICENSE`](engine/LICENSE)): the engine and both games in `engine/`, which come from HPL2 Handyman and Frictional Games.

[`LICENSES.md`](LICENSES.md) has the full list, third-party parts included.
