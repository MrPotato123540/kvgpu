# RTL

The GPU in SystemVerilog. The result of a command list is bit-exact with `model/kvmodel.cpp`; [`docs/SPEC.md`](../docs/SPEC.md) defines the behaviour.

One clock, synchronous reset, no Xilinx primitives. The synthesis tool infers DSP, BRAM and URAM, so the same source works in Verilator, Yosys and Vivado.

## Data path

```
AXI4-Lite - kv_csr - kv_cmd -+- kv_geom ------------- kv_pixel ------------- kv_fbmem (URAM)
                             |  indices, vertices,    coverage, depth,          |
                             |  clipping, setup       texture, light, blending  |
                             +- kv_tile ------------- clear / load / store -----+
AXI4 (128 bits) -- kv_axi_read (5 clients), kv_axi_write
```

1. **Commands (`kv_cmd`).** Reads packets from the ring, checks them and starts the work. A packet that writes state (SET, LUT) waits until earlier draws are finished, so no unit needs a copy of the state. Errors are reported in order: the error code always belongs to the first bad packet.
2. **Geometry (`kv_geom`).** Reads and transforms vertices, clips and sets up triangles. A few floating point units are shared clock by clock. `tools/gen_geom.py` computes that schedule (`kv_prog_*.sv`). One vertex and one triangle every 16 clocks.
3. **Pixels (`kv_pixel`, `kv_pipe`).** `kv_raster` finds up to one covered pixel per clock, `kv_ztest` drops hidden ones, `kv_interp` interpolates, `kv_tex` reads textures, `kv_frag` computes the color and `kv_rop` blends into the tile memory.
4. **Tiles (`kv_tile`).** Clears the tile memory, loads it from DDR4 or stores it there.

## The larger GPU

Two parameters of `kvgpu_top`, both 1 by default. The picture stays the same.

- **`PIPES = 2`: two pixel pipelines (`kv_pipe`).** They share the screen by columns: 0, 1, 4, 5... and 2, 3, 6, 7... A pixel always uses the same pipeline, so triangles stay in order. Each pipeline has one half of the tile memory to itself, and no more URAM is needed. Each has its own texture unit and cache.
- **`UNITS = 2`: two vertex units (`kv_vertex`).** One fills the even entries of the vertex cache, the other the odd ones.

## Design rules

- **Long pipelines never stall.** `kv_interp` takes 48 clocks and `kv_frag` 69. A stall signal to every register would hurt timing. Instead, a pixel only enters when the queue at the end has room for it.
- **The texture cache works on during a miss.** The missing block is requested, the pixel waits in a queue and later pixels are looked up. Answers come back in order.
- **Overlapping pixels.** Reading the tile memory takes 5 clocks. `kv_hazard` holds a pixel back until an earlier one at the same place is written.
- **Reset leaves no transfer open.** `CTRL.RESET` stops new memory requests, waits for all answers and then resets the units.

## Debugging

- `kvgpu_top #(.ILA(1))` marks 32 signals with `mark_debug` for Vivado's logic analyzer (ILA).
- To rule out the vertex math, transform the vertices on the CPU and set `MATRIX_CLIP` to the identity matrix. The `triangles` scene in `libkvgpu/tests/scenes.cpp` does this.

## Tests

```sh
tb/run.sh lint                 # verilator --lint-only -Wall for every module
tb/run.sh                      # lint and all tests, takes hours
tb/run.sh +count=20000         # shorter: number of random inputs
tb/run.sh random +count=1000   # only random command lists

# Lists 400 to 450 of the run above, to look for an error
KVGPU_FROM=400 tb/run.sh random +count=450

# The larger GPU
KVGPU_PIPES=2 KVGPU_UNITS=2 tb/run.sh top random +count=100

# Clocks per frame for artificial frames as heavy as the real game's.
# +layers=1: one layer on the screen, +vertices=2: vertices per triangle
KVGPU_SIM_LATENCY=250 tb/run.sh load
```

The tests give RTL and model the same input and compare the output. `top` and `random` drive the whole GPU through the `verilator` back end of `libkvgpu` with random memory delays. The engine can use it too: `cmake -DKVGPU_VERILATOR=ON` and `KVGPU_DEVICE=verilator`.
