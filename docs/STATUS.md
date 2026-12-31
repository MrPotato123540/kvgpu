# Status

Last change: 31 December 2026. "Measured" and "estimated" say where a number comes from.

| Step | State |
|---|---|
| Models, library, RTL | Done and bit-exact with each other |
| Bitstream (small GPU) | Built, meets 200 MHz |
| Driver and install package | Tested on the board's kernel in a virtual machine |
| Self test on the board | Next |
| Game on the board | After the self test |
| Larger GPU (two pixel pipelines, two vertex units) | Done in simulation, not yet through Vivado |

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

Physics (2.6–6.5 ms) and game logic (2.3–4.3 ms) are the largest parts. CPU and GPU work at the same time, so the longer of the two sets the frame time. Not included: screen effects on the CPU, the driver's check of the command lists, and both sharing the memory.

## What has been tested

All measured.

- **RTL against the model:** 0 different pixels in 8 scenes, 0 differences in 4000 random command lists. The larger GPU: 0 differences in 560 lists.
- **Model against the engine's shaders:** at least 54.3 dB PSNR for `refgpu` in 6 scenes. The bit-exact model is at least 57.3 dB from `refgpu`.
- **Tiles:** drawing in four tiles or one gives the same picture, pixel for pixel.
- **Driver:** 583,152 of 3 million random command lists passed its check, and none of them reached outside its buffers. Loading, errors, timeouts, sharing and removal pass on AMD's 6.6.10 kernel in QEMU.
- **Install package:** installing, testing and removing pass on the same kernel. The overlay applies to the board's device tree.
- **Display:** page flips on a virtual monitor show the GPU's memory without a copy.
- **Self test:** all steps pass on the simulated RTL.
- **Game on a PC:** a tour of four maps and a played session ran on the GPU model without an unsupported draw.
- **Yocto:** all packages of the layer install together into a small image.
- **Endurance script:** 1833 map loads in a minute on a PC without graphics, no crash.

## Not known yet

- Loading the bitstream with `xmutil`, and everything after that, on the real board.
- Real memory latency and bandwidth.
- Timing of the larger GPU.
