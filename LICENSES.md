# Licences

There is no single licence for the whole repository. The [`LICENSE`](LICENSE) file in the root is Apache-2.0 and does **not** cover `engine/` or `kernel/`.

| Path | Licence | Notes |
|---|---|---|
| `rtl/`, `tb/`, `spec/`, `model/`, `libkvgpu/`, `vivado/`, `yocto/`, `tools/`, `docs/`, `reports/`, `.github/`, `.githooks/` and the files in the root | Apache-2.0, text in [`LICENSE`](LICENSE) | Copyright 2026 MrPotato123540 |
| `tools/shaders/dump_sources.cpp` | GPL-3.0-or-later | A small tool that is compiled together with engine code. |
| `scenes/` and the test scenes that `tools/testgame/` generates | CC0-1.0 | Our own content, made by code. |
| `kernel/` | GPL-2.0-only, text in [`kernel/LICENSE`](kernel/LICENSE) | Copyright 2026 MrPotato123540. `kvgpu_drm.h` is the interface for user programs and carries Linux's `Linux-syscall-note` exception, so programs under other licences may use it. |
| `engine/` | GPL-3.0-or-later, text in [`engine/LICENSE`](engine/LICENSE) | A copy of HPL2 Handyman, see [`docs/UPSTREAM.md`](docs/UPSTREAM.md). Our back end in it has the same licence. |
| `engine/amnesia-a-machine-for-pigs/` | GPL-3.0-or-later, text in [`engine/LICENSE`](engine/LICENSE) | Game code of *A Machine for Pigs* by Frictional Games, see [`docs/UPSTREAM.md`](docs/UPSTREAM.md). Only code, no game data. |
| `engine/HPL2/dependencies/OALWrapper/` | zlib | Frictional Games. Text in its `LICENSE` file. |
| `engine/HPL2/dependencies/OALWrapper/include/AL/` | LGPL-2.0-or-later | OpenAL Soft headers. The library is linked dynamically. |
| `engine/HPL2/dependencies/sources/binreloc/` | Public domain | Stated at the top of the file. |
| `engine/HPL2/core/*/impl/tinyXml/` | zlib | Notice at the top of the files. |
| `engine/HPL2/core/sources/impl/script*.cpp` | zlib | AngelScript add-ons. |
| `engine/HPL2/core/include/impl/VitaGxm{Bootstrap,Color,Textured}Shaders.h` | zlib | Vita parts from SDL. Not compiled. |
| `engine/HPL2/core/include/impl/VitaGxmMeshShaders.h` | MIT | From RetroArch. Not compiled. |
| `engine/amnesia-the-dark-descent/src/android/`, `engine/amnesia-the-dark-descent/src/game/platform/vita/` | See the notice files there | Notices and sources only. Not compiled. |

Two headers in `kernel/` (`kvgpu_regs.h` and `overlay/kvgpu-board.h`) are generated from `spec/` and carry GPL-2.0-only like the rest of the driver. `kernel/tests/check_fuzz.cpp` links the driver's checks with the GPU model; it is a test and is not distributed as a binary.

No code is copied from `engine/` into the other folders. `tools/check_copying.py` checks this in CI, and that every file of our own names its licence in an SPDX line.

## Used in builds, not stored here

| Part | Licence | Use |
|---|---|---|
| Newton Dynamics 2.31 | zlib | Downloaded at a fixed commit, linked statically |
| AngelScript 2.35.1 | zlib | Downloaded at a fixed commit, linked statically |
| SDL2, zlib | zlib | Dynamic |
| libogg, libvorbis, libtheora | BSD-3-Clause | Dynamic |
| DevIL, OpenAL Soft | LGPL-2.1 and LGPL-2.0 | Dynamic, so a user can replace them |
| Shaderc, glslang, SPIRV-Tools | Apache-2.0 and BSD | Only for desktop Vulkan |
| Verilator, Yosys, sv2v | LGPL-3.0 or Artistic-2.0, ISC, BSD-3-Clause | Development tools only |
| Vivado's IP blocks | AMD's terms | Generated into the bitstream, never stored here |

## Packages

The packages from `tools/package.sh` contain the engine, the dynamic libraries above and what those need from Ubuntu or Debian. Their `licenses/` folder lists every library with its licence text. Whoever passes a package on must also offer the source of that version (GPL-3.0); the `BUILD` file names the commit. The package from `tools/board_package.sh` also contains the driver, for which GPL-2.0 asks the same.
