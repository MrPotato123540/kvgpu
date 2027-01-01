# Decisions

Why things are the way they are, newest first.

## 31 December 2026

- **Everything in the repository is in English.** The documents were Turkish before.
- **Our own code is Apache-2.0.** It includes a patent grant, which helps for hardware, and it is compatible with the engine's GPL-3.0. `kernel/` stays GPL-2.0-only and `engine/` GPL-3.0-or-later.
- **The board gets a package, not a new image.** It already runs PetaLinux 2024.1 and only our files are missing. A new image needs a PetaLinux build of 50 GB or more and would erase the SD card. The Yocto layer remains for those who want an image.
- **The package refuses a kernel with other options.** The kernel has `CONFIG_MODVERSIONS` off, so it would load a module that does not fit and corrupt memory. PetaLinux switches on options such as `CONFIG_MEMCG` that change the size of kernel structures. The installer compares every option that the module's headers use; the list comes from the build itself.

## 1 January 2027

- **Both games share one engine.** About 150 files differ between the two copies of HPL2, but the game code only needs additions. Where the behaviour differs, `GameRules.h` holds a switch. A second copy would mean fixing everything twice.
- **Code that both games use is in `engine/game-common/`.** That is the benchmark and four small headers. The rest of each game stays in its own folder.
- **Programs are named after their folders:** `amnesia-the-dark-descent` and `amnesia-a-machine-for-pigs`. The start scripts choose by the game folder (`aamfp` or `pigs` in a file name, the folder's name or `main_init.cfg`); `--program` overrides it.
- **Colour grading works per channel.** The GPU has a table for each color channel, used for the sepia tone. The 3D table of the game is read along its grey diagonal into three curves. A real 3D table would need new hardware.
- **Light falloff is a power of the attenuation.** It needs no new hardware, because the GPU reads the attenuation from a texture. The formula is an assumption until it is compared with the real game.
- **The report also lists every frame.** `each_frame` holds draws, triangles and pixels, so single heavy frames can be found.

## 30 December 2026

- **The second pixel pipeline shares the screen by columns.** Giving each pixel to the next free pipeline would need extra work to keep triangles in order, and more ports than URAM has. The price: narrow triangles split unevenly, and texture blocks are read into two caches (8–16 % more memory traffic).
- **The vertex unit is doubled as well.** With two pixel pipelines, waiting for vertices became the largest part. A vertex takes 16 clocks and a heavy frame has over 150,000.
- **Triangles are reordered when a mesh loads.** The GPU remembers the last 32 vertices, and the new order reuses them more often. Blended draws keep the order of the file because it changes the picture. `KVGPU_TRIANGLES=file` restores the old order.
- **Solid objects are drawn front to back, not sorted by state.** Changing state costs a few command words; reading the texture of a hidden pixel costs more. `KVGPU_SORT=state` restores the old order.
- **The engine does not use the system's locale.** Small images have no UTF-8 locale, and a Turkish locale changes how `i` and `I` compare. The engine tries `C.UTF-8` and falls back to `C`.
- **The tile memory names every URAM.** As one large memory, Vivado chained eight URAMs and spent most of a clock in the chain.
- **Work goes straight to `main`, without pull requests.** `tools/check_all.sh` must pass before every push.
- **The Yocto check uses the original `tar` of Ubuntu 22.04.** The updated one calls `openat2`, which the `pseudo` of this Yocto release does not know, and `do_package` fails.
- **The Yocto image from CI does not boot the board.** The boot loaders need a hardware description from Vivado, which CI does not have.
- **Newton keeps its scalar solver.** A NEON version was written and works, but the solver that the game uses did not get faster (1.45 ms against 1.54 ms, measured on x86). More threads gained little as well.
- **Physics stays at 60 Hz.** At 30 Hz a stack of boxes never came to rest, and the test scene became slower.
- **Skinning is vectorized, not threaded.** 6001 vertices take 0.024 ms instead of 0.068 ms on one core (measured, x86).
- **Game logic and draw preparation stay on one core.** Both use the same scene data without locks.
- **The engine's own map cache is used, not the one for the PS Vita.** It already worked on Linux and only wrote to the wrong place. It is now in `~/.cache/hpl2`.

## 29 December 2026

- **One run compares all devices.** The engine sorts some lists by memory address, so two runs may draw in a different order. `KVGPU_DEVICE=gl+ref+model` gives the same draws to three devices.
- **Addresses, clock and interrupt are defined once,** in `spec/board.yaml`. `gen_spec.py` makes the files for Vivado and the device tree.
- **The driver copies and checks every command list.** The SMMU is off on the board, so nothing else stops a wrong address.
- **The display uses the kernel's KMS interface directly.** `libdrm` was not worth it for a few calls.
- **The self test runs the model on the board** instead of reading stored checksums. It can then name the pixels that differ.
- **The Yocto recipe installs a finished engine package.** Several of its libraries are missing or different in this Yocto release.
- **No extra setting for contiguous memory.** The Kria boot script already reserves 900 MB on the K26.
- **A packet that writes state waits for the draws before it.** Copies of the state in every unit would cost registers and wiring.
- **With `KILL` on, hidden pixels read their texture too.** The hardware must do the depth test last in that case, and the model follows it.
- **No separate mode for vertices transformed on the CPU.** An identity matrix does the same.
- **No 2×2 pixel groups.** They would only serve to choose the mip level. We compute it from the triangle's plane equations, so no helper pixels are wasted at the edges.
- **Screen effects are ordinary draws at 640×360.** A grid with one node every 8 pixels carries the distortion in its texture coordinates, three added draws make the blur, and one draw per color channel with its own gamma table makes the sepia tone. Before 31 December the CPU did this, but it had to wait for the GPU first and then needed about 20 ms. The limit for the effects scene is 35 dB instead of 45 dB, because image trails write 8-bit pictures over themselves and rounding adds up.
- **The engine keeps the mouse pointer on the screen itself (31 December).** Without a window system SDL does not know the edges, and a fast movement carried the pointer away for good.
- **Three pictures for the monitor, and a thread that changes them (31 December).** The kernel takes one change at a time. The third picture costs 3.7 MB and lets the GPU draw on while a finished picture waits for the monitor.
- **Every new frame starts black.** The tile memory still holds the previous tile, which showed through in menus. A draw that covers the screen skips the clear.
- **PC packages are built on Ubuntu 22.04, board packages on Debian 12.** That matches the oldest glibc of each (2.35 and 2.36).
- **The class is still called `cRendererVitaForward`.** Renaming it would make updates from Handyman harder.
- **`--bench` makes its camera path from the map:** start points and path nodes.
- **`LuxVitaInstallCompactorTest` fails on Ubuntu 22.04 with the original code too.** It only tests the Vita version and was left alone.
- **`dependencies.zip` of Handyman is not included.** It contains the Autodesk FBX SDK. See [`UPSTREAM.md`](UPSTREAM.md).
- **ARM64 libraries are in a separate sysroot.** Some Debian development packages cannot be installed for two architectures side by side.
