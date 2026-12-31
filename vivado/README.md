# Vivado scripts

For Vivado 2024.1. The scripts use only Tcl and work on Windows and Linux. The project and the bitstream are not stored in the repository.

## Synthesis of single modules

```sh
vivado -mode batch -source vivado/ooc.tcl -tclargs all

# Only two modules, with place and route: slower, but the timing is real
vivado -mode batch -source vivado/ooc.tcl -tclargs kv_tex kv_frag -route
```

This builds each module alone, without pins and processor ("out of context"), and shows early which one is too large or too slow. Reports go to `reports/ooc/MODULE/`, with one line per module in `reports/ooc/summary.txt`. `timing_list.rpt` lists the 300 slowest paths.

## Complete design

```sh
# Quick check: only build and validate the block design
vivado -mode batch -source vivado/build.tcl -tclargs -stop bd

# Everything, with up to 4 jobs. Each needs several GB of memory
vivado -mode batch -source vivado/build.tcl -tclargs -jobs 4
```

The result is `build/vivado/kvgpu.bit.bin`, with reports in `reports/impl/`. If timing fails, the script writes the reports and stops with an error instead of making a bitstream.

- On Windows, add `-dir C:/kv`, because long paths can fail.
- The script says so if the board files are missing. Install them in Vivado under **Tools > Vivado Store > Boards** (Kria KV260).

## Larger GPU

`-pipes 2 -units 2` builds two pixel pipelines and two vertex units. Without them you get the small GPU.

```sh
# Size and timing first
vivado -mode batch -source vivado/ooc.tcl -tclargs kvgpu_top -pipes 2 -units 2 -route -out reports/ooc2

# Complete design in its own folder, so the small bitstream stays
vivado -mode batch -source vivado/build.tcl -tclargs -pipes 2 -units 2 -dir C:/kv2 -out reports/impl2
```

Both have the same registers and commands. Driver, overlay and `libkvgpu` work with either.

## Reading the reports

```sh
python3 tools/read_reports.py                          # reports/ooc and reports/impl
python3 tools/read_reports.py reports/impl --paths 20  # with the 20 slowest paths
```

It prints resources, timing and the slowest paths, and compares them with our limits: 70 % LUT, 50 % DSP, 70 % BRAM, 60 URAM.

## Differences from AMD's examples

Compared with `k26_base_starter_kit` and `kv260_ispMipiRx_vcu_DP` in the 2023.2 branch of `kria-vitis-platforms` (there is no branch for 2024.1).

| | AMD | Here | Reason |
|---|---|---|---|
| Processor settings | Board preset plus hundreds of manual lines | Board preset plus the changes | DDR4, clocks and DisplayPort come from the preset |
| Clock | 100 MHz `pl_clk0` and `clk_wiz` | 200 MHz `pl_clk0` | One clock is enough |
| Control bus | `M_AXI_HPM0_LPD`, `axi_interconnect` | `M_AXI_HPM0_FPD`, SmartConnect | Registers at `0xA0000000` |
| Memory bus | HP0, HP2, HPC0, lower 2 GB | HP0, lower and upper 2 GB | The GPU uses 40-bit addresses |
| Output | Extensible `.xsa` for Vitis | `.bit.bin` and fixed `.xsa` | Vitis is not used |

Board part, carrier connection and fan control are the same.

## Testing without Vivado

`vivado/tests/test_scripts.tcl` runs the scripts with fake Vivado commands. It checks syntax, paths, options and the flow, for example that a design that is too slow gives no bitstream.
