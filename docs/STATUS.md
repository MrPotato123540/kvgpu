# Status

Last change: 1 January 2027. "Measured" and "estimated" say where a number comes from.

| Step | State |
|---|---|
| Models, library, RTL | Done and bit-exact with each other |
| Bitstream (small GPU) | Built, meets 200 MHz |
| Driver and install package | Installed on the board, the driver test passes |
| Self test on the board | Passes: all 8 scenes are the same as the model's |
| Game on the board | Runs with keyboard, mouse, sound and monitor. Maps of the first chapter take 27 to 49 ms per frame |
| Larger GPU (two pixel pipelines, two vertex units) | Built, meets 200 MHz. Not measured on the board yet |
| *A Machine for Pigs* | Runs in the PC preview with generated scenes. Not tried with the real game yet, not planned for the board before that |

## Timing and size

Small GPU at 200 MHz in Vivado 2024.1, RTL of commit `af60515` (measured). The worst path has 0.184 ns to spare. Vivado estimates 4.4 W for the whole chip.

| Resource | GPU alone, synthesis | Complete design, routed |
|---|---|---|
| LUT | 45,148 (38.5 %) | 46,724 (39.9 %) |
| FF | 38,372 (16.4 %) | 42,119 (18.0 %) |
| DSP | 169 (13.5 %) | 165 (13.2 %) |
| BRAM | 26.5 (18.4 %) | 26.5 (18.4 %) |
| URAM | 60 (93.8 %) | 60 (93.8 %) |

The slowest paths were long wires from the command reader and the reset register. Each unit now has its own copy of both. The gain will show in the next Vivado run.

For the larger GPU the estimate is 61 % LUT, 26 % DSP, 36 % BRAM and the same 60 URAM.

## GPU time per frame

Estimated: RTL simulation of artificial frames with the draw calls, triangles and pixels that the real game reported, 200 MHz, 100 clocks of memory latency, with the extra layer of a screen fade.

| Frame | Small GPU | Two pixel pipelines | Two vertex units as well |
|---|---|---|---|
| Tour, average | 20.7 ms | 15.3 ms | 12.9 ms |
| Tour, heavy | 29.3 ms | 23.6 ms | 18.4 ms |
| Played, average | 23.8 ms | 16.9 ms | 14.7 ms |
| Played, heavy | 37.5 ms | 27.0 ms | 22.8 ms |

30 FPS leaves 33 ms, 20 FPS leaves 50 ms. With 250 clocks of latency the heaviest frame takes 31 ms on the larger GPU.

## CPU time per frame

Measured on the KV260 (4 × Cortex-A53, 1333 MHz, PetaLinux 2024.1) with graphics switched off:

| Map | Mean | Median | 95th percentile |
|---|---|---|---|
| `00_rainy_hall` | 10.8 ms | 8.8 ms | 19.9 ms |
| `08_cellar_maze` | 16.5 ms | 16.8 ms | 21.6 ms |
| `15_prison_south` | 10.7 ms | 9.9 ms | 17.3 ms |
| `23_torture_transept` | 11.1 ms | 10.3 ms | 17.0 ms |

Physics (2.6–6.5 ms) and game logic (2.3–4.3 ms) are the largest parts. CPU and GPU work at the same time, so the longer of the two sets the frame time. Not included: preparing the draws, the driver's check of the command lists, and both sharing the memory.

## Game on the board

Measured on 31 December 2026 with the small GPU, a 60 Hz monitor and no sound, 600 frames per map. Means per frame:

| Map | Frame, `bc0f078` | Frame, `4f24d14` | 95 % are below | GPU busy | Draws | Triangles |
|---|---|---|---|---|---|---|
| `00_rainy_hall` | 41.9 ms | not measured | | 25.8 ms | 262 | 57,100 |
| `01_old_archives` | 30.7 ms | 30.4 ms | 50.0 ms | 21.6 ms | 274 | 57,300 |
| `02_entrance_hall` | 26.8 ms | 26.8 ms | 33.4 ms | 19.3 ms | 195 | 55,400 |
| `03_archives` | 85.3 ms | 49.0 ms | 83.9 ms | 36.6 ms | 651 | 163,600 |
| `04_wine_cellar_lab` | 60.5 ms | 38.4 ms | 50.0 ms | 27.4 ms | 109 | 84,400 |

GPU busy, draws and triangles are from `bc0f078`. The newer version draws the screen effects on the GPU, which used to wait for the CPU, and prepares draws faster. The two light maps gained nothing, because the GPU had to wait for the monitor: with two pictures in memory it could not start before the last one was shown, so every frame took a whole number of 16.7 ms steps.

There are three pictures now, and the GPU goes on drawing. On a virtual 60 Hz monitor, 60 pictures of 21.7 ms each took 79 refreshes instead of 120 (measured with a timer in place of the GPU). The gain on the board is not measured yet.

## Self test on the board

Measured on the KV260 on 31 December 2026: small GPU, PetaLinux 2024.1, no monitor connected.

| Step | Result |
|---|---|
| T0 identity and interrupt | 100 command lists, 100 interrupts |
| T1 memory | No errors in 32 MB. 1590 MB/s read and as much written |
| T2 clearing | 4 colors, 0 wrong pixels |
| T3 to T5, all 8 scenes | Every picture has the checksum of the bit-exact model |

The memory test reads and writes in turn, together 3180 MB/s. The GPU's port can move 3200 MB/s in each direction at 200 MHz, so memory bandwidth is not the limit here. The test did not use addresses above 4 GiB.

In this run the "clocks" of a scene also counted about 231 ms in which the CPU compared the pictures, so they do not say how long the GPU needs. The self test now prints only the clocks in which the GPU was busy. Frame times of the game were never affected: they come from a different counter and the CPU's clock.

## A Machine for Pigs on a PC

Measured on 1 January 2027 on a PC with the bit-exact GPU model. Generated scenes, 160 frames each, means per frame:

| Scene | Draws | Triangles | Pixels |
|---|---|---|---|
| `t01_room` | 6.6 | 4,430 | 1.16 million |
| `t02_rooms` | 21.0 | 38,352 | 1.31 million |
| `t03_translucent` | 9.1 | 6,717 | 1.24 million |
| `t04_outdoor` | 13.2 | 57,247 | 1.08 million |
| `t05_dynamic` | 21.5 | 20,196 | 1.16 million |
| `t06_stress` | 56.0 | 77,295 | 1.27 million |
| `t07_effects` | 10.1 | 17,369 | 1.79 million |
| `t08_grading` | 7.0 | 7,979 | 2.08 million |

Pixels are all that were written, 230,400 for one layer of the scene and 921,600 for the picture on the screen.

*The Dark Descent* has the same numbers on the first six scenes, within 1 %.

These scenes are much lighter than the real game, so they only show that the program works and counts. The numbers that matter come from the real maps.

All 8 scenes run without an error or a memory leak. Against the engine's own shaders the picture reaches at least 54 dB PSNR, 36 dB in the scene with image trails. The menu passes with keyboard and mouse.

## What has been tested

All measured.

- **RTL against the model:** 0 different pixels in 8 scenes, 0 differences in 4000 random command lists. The larger GPU: 0 differences in 560 lists.
- **Model against the engine's shaders:** at least 54.3 dB PSNR for `refgpu` in 6 scenes. The bit-exact model is at least 57.3 dB from `refgpu`.
- **Tiles:** drawing in four tiles or one gives the same picture, pixel for pixel.
- **Driver:** 583,152 of 3 million random command lists passed its check, and none of them reached outside its buffers. Loading, errors, timeouts, sharing and removal pass on AMD's 6.6.10 kernel in QEMU.
- **Install package:** installing, testing and removing pass on the same kernel. The overlay applies to the board's device tree.
- **Display:** page flips on a virtual monitor show the GPU's memory without a copy, and drawing does not wait for them.
- **Self test:** all steps pass on the simulated RTL.
- **Game on a PC:** a tour of four maps and a played session ran on the GPU model without an unsupported draw.
- **Yocto:** all packages of the layer install together into a small image.
- **Endurance script:** 1833 map loads in a minute on a PC without graphics, no crash.

## Not known yet

- Every map of the game on the board, and a run of 30 minutes.
- Memory latency of the board.
- Addresses above 4 GiB.
- Frame times and resources of the larger GPU.
- *A Machine for Pigs* with its real files: whether it loads, how the picture looks, and its load on the GPU.
