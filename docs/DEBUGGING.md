# Debugging on the board

Each step builds on the one before, so start with the **first** step that fails. This report is enough in most cases:

```sh
sudo kvgpu-selftest --all --out report && tar -czf report.tar.gz report
```

`selftest.txt` is the log, `system.txt` has the kernel version, memory and driver messages, and the `.ppm` files are the test pictures of the GPU and the model.

## Loading

| Symptom | Likely cause | Look at |
|---|---|---|
| `xmutil loadapp` fails | `shell.json`, `.dtbo` or `.bit.bin` is missing, or another application is loaded | `ls -l /lib/firmware/xilinx/kvgpu`, `sudo xmutil listapps`, `dmesg \| tail -30` |
| The board freezes while loading | The control bus does not answer: no PL clock or reset, wrong AXI width | Last lines on the serial console, `reports/impl` |
| The fan stops | The bitstream does not drive the fan pin | Switch the board off, then `reports/impl` |

The driver test `dene.sh` makes jobs fail on purpose. Its kernel messages "job ... failed" and "the GPU does not reset" are expected.

## T0: identity and interrupt

| Symptom | Likely cause | Look at |
|---|---|---|
| No `/dev/dri/renderD*` | The driver is not loaded or could not read the identity | `dmesg \| grep -i kvgpu`, `lsmod \| grep kvgpu` |
| Identity is `0xffffffff` or `0` | Wrong register address, or the GPU is still in reset | `selftest.txt`, `sudo cat /proc/iomem \| grep -i kvgpu` |
| "empty list did not finish" | No interrupt, or the command ring cannot be read | `grep kvgpu /proc/interrupts` twice, `dmesg \| grep kvgpu` |

## T1: memory

| Symptom | Likely cause | Look at |
|---|---|---|
| Two of every four words are wrong | Port HP0 is still 64 bits wide, the AFI setting of the overlay did not apply | The "bits" value in `selftest.txt` |
| A few wrong words in random places | Timing, or the CPU cache is not synchronized | `selftest.txt`, `reports/impl/timing_summary.rpt` |
| Only addresses above 4 GB are wrong | The upper address bits get lost | T1 with both memory settings, see [`PETALINUX.md`](PETALINUX.md#testing-40-bit-addresses-t1) |
| Below 500 MB/s | Narrow path, or competition with the display controller | `selftest.txt`, `sudo cat /sys/kernel/debug/clk/clk_summary \| grep pl0` |

## T2: plain colors

| Symptom | Likely cause | Look at |
|---|---|---|
| Numbers are right, screen is black | Another program holds the display, or the monitor has no 1280×720 mode | First lines of the test, `modetest -M xlnx -c` |
| Red and blue are swapped | Wrong display format | Photo of the test screen |
| Tearing | The page flip does not wait for the vertical blank | `system.txt` |
| Horizontal lines or a shifted picture | Wrong stride | `T2_*.ppm` |

## T3: one triangle

| Symptom | Likely cause | Look at |
|---|---|---|
| No triangle on a correct background | Reading vertices or indices | `T3_*.ppm`, `dmesg \| grep kvgpu` |
| Only edge pixels differ | A DSP path in the vertex math is too slow | `T3_*.ppm`, worst timing paths |
| "GPU error" | A bad command list or a hang; the message says why and where | The whole message |

## T4: textured cube

| Symptom | Likely cause | Look at |
|---|---|---|
| Texture wrong, light right | Texture cache or block decoder | `T4_*.ppm` |
| Texture right, light wrong or banded | Curve tables not loaded, or the light path is too slow | `T4_*.ppm` |
| Different pixels are wrong in every run | Memory order or timing | Three runs of the test |

## T5: all scenes

| Symptom | Likely cause | Look at |
|---|---|---|
| One scene is wrong | A feature that only this scene uses | Its `_gpu` and `_model` pictures |
| "timeout" in one scene | The texture unit waits for memory; the driver resets the GPU after 3 seconds | `dmesg \| grep kvgpu` |
| Errors after a long run | Heat or power | `sudo xmutil xlnx_platformstats` |

## Game: menu

| Symptom | Likely cause | Look at |
|---|---|---|
| The game closes at the start | Upper or lower case in a file name, or a missing library | `oyun.txt` |
| Menu is there, keyboard and mouse are dead | No access to `/dev/input` | `ls -l /dev/input`, `id` |
| Broken text or empty boxes | Loading the font texture | `oyun.json` |

## Game: maps

| Symptom | Likely cause | Look at |
|---|---|---|
| Out of memory while a map loads | The contiguous memory is full | `grep -i cma /proc/meminfo`, `oyun.log` |
| Low frame rate | CPU or GPU; `tools/read_frames.py` tells which | `kareler.csv` from `kvgpu-oyun --bench ... --no-screen` |
| Freeze, crash or slowdown after a while | Heat, a memory leak or one map | `sonuc.txt` and `sicaklik.csv` from `kvgpu-dayaniklilik` |
| Flickering surfaces | Depth range or memory order | Which object and when, `oyun.json` |
| One surface is black or too bright | A material type is translated wrongly | `oyun.json` (`--count` writes it) |

Do not share screenshots of the game. `oyun.json` holds only numbers.

## Is it the GPU or the engine?

Draw the same map with the software model. It takes seconds per frame:

```sh
KVGPU_DEVICE=model kvgpu-oyun --game "..." --bench maps/main/ch01/MAP.map --frames 5 --no-screen
```

In test builds, `KVGPU_DEVICE=gl+ref` runs two devices side by side, and `KVGPU_TRACE="1 60"` logs the first draw in these frames where their pictures differ.
