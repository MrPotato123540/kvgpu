# Installing on the KV260

There are two ways, and both install the same files:

- **Into a running system.** If the board already runs PetaLinux 2024.1, this adds only our files. No PetaLinux build is needed and the SD card keeps its contents. Try this first.
- **As a new image.** The layer `yocto/meta-kvgpu` builds the whole SD card. AMD asks for at least 50 GB of disk space.

## Into a running system

`tools/board_package.sh` makes `kvgpu-kart.zip`:

| File | Purpose |
|---|---|
| `kernel/kvgpu.ko` | Driver, built for kernel `6.6.10-xilinx-v2024.1-g3af4295e00ef` |
| `kernel/options_*` | The kernel options it was built with |
| `firmware/` | Device tree overlay and `shell.json` |
| `bin/`, `test/` | Self test and driver test, statically linked |
| `kvgpu-oyun/` | Engine and its libraries, no game data |
| `kur.sh`, `dene.sh`, `kaldir.sh` | Install, try without the FPGA, remove |
| `guncelle.sh` | Replace only the game and the self test |

The bitstream is not included. Unpack the archive on the board and put your own `kvgpu.bit.bin` into the `kvgpu-kart` folder. Then:

```sh
cd kvgpu-kart
sudo sh kur.sh     # checks the kernel, then installs
sudo sh dene.sh    # tries the driver on a fake GPU in memory
```

The last line must be `DRIVER TEST PASSED`; details are in `kvgpu-deneme.txt`. Continue with [loading the GPU](#load-and-test).

With a newer package, `sudo sh guncelle.sh` replaces only the game and the self test. It needs no bitstream, and the driver stays loaded. To remove everything again:

```sh
sudo sh /opt/kvgpu/kaldir.sh
```

### Why the installer checks the kernel

A module uses the kernel's data structures directly, and their size depends on the kernel's options. This kernel has `CONFIG_MODVERSIONS` off, so it would load a module that does not fit and corrupt memory. `kur.sh` therefore compares all options that the module's headers use with `/proc/config.gz`.

If one differs, it installs nothing and writes the board's options to `cekirdek-ayarlari.txt`. Build the module again with that file.

### Building the package

You need the linux-xlnx source at commit `3af4295e00ef` and GCC 12, like PetaLinux 2024.1.

```sh
# Options of the kernel in AMD's KV260 package, or cekirdek-ayarlari.txt from the board
cp kernel/kv260_2024.1_defconfig /path/build/.config

# LOCALVERSION must give the same version name as on the board
make -C /path/linux-xlnx O=/path/build ARCH=arm64 LOCALVERSION=-g3af4295e00ef \
  CROSS_COMPILE=aarch64-linux-gnu- CC=aarch64-linux-gnu-gcc-12 olddefconfig Image

CC_ARM64=aarch64-linux-gnu-gcc-12 tools/board_package.sh /path/build kvgpu-oyun.tar.xz kvgpu-kart.zip

# Install, test and remove it in a virtual machine with the board's own kernel.
# Image: from pre-built/linux/images of the BSP. busybox: a static one for ARM64
kernel/tests/run_board_kernel.sh Image kvgpu-kart.zip busybox
```

## As a new image

The layer brings these packages:

| Package | Contents |
|---|---|
| `kvgpu-mod` | Kernel driver |
| `kvgpu` | `/lib/firmware/xilinx/kvgpu`: bitstream, overlay and `shell.json` |
| `kvgpu-selftest` | Self test |
| `kvgpu-game` | Engine and libraries in `/opt/kvgpu`, no game data |
| `packagegroup-kvgpu` | All of them |

Put the bitstream at `build/vivado/kvgpu.bit.bin` and the engine package at `build/kvgpu-oyun.tar.xz`. The Engine workflow builds the engine package (Actions > Engine > Run workflow > `packages`). If a file is missing, its package is left out.

```sh
source /opt/petalinux/2024.1/settings.sh
petalinux-create project -s xilinx-kv260-starterkit-v2024.1-05230256.bsp -n kv260
cd kv260

# Add the layer. Keep it inside this repository, it takes the sources from here
sed -i 's|^CONFIG_USER_LAYER_0=.*|CONFIG_USER_LAYER_0="/path/kvgpu/yocto/meta-kvgpu"|' project-spec/configs/config
petalinux-config --silentconfig

echo 'IMAGE_INSTALL:append = " packagegroup-kvgpu"' >> project-spec/meta-user/conf/petalinuxbsp.conf
petalinux-build
petalinux-package --wic --bootfiles "ramdisk.cpio.gz.u-boot boot.scr Image system.dtb system-zynqmp-sck-kv-g-revB.dtb" --disk-name "sda"
```

The result is `images/linux/petalinux-sdimage.wic`. If packaging misses a file, compare the names with `ls images/linux`. In the menu, the layer is under Yocto Settings > User Layers. These steps have not been run with PetaLinux itself yet; the layer was tested with AMD's public Yocto layers.

### "Cannot mkdir: Bad address" in `do_package`

The updated `tar` of Ubuntu 22.04 uses a kernel call that the `pseudo` in PetaLinux 2024.1 does not know. Put the original version into a folder of its own; the system keeps its `tar`:

```sh
mkdir -p ~/old-tar && cd ~/old-tar
apt-get download tar=1.34+dfsg-1build3
dpkg -x tar_*.deb .
export PATH="$HOME/old-tar/bin:$PATH"   # for this terminal only

cd /path/kv260
rm build/tmp/hosttools/tar              # the build links the older tar again
petalinux-build
```

## Load and test

```sh
sudo xmutil unloadapp         # remove the application that is loaded now
sudo xmutil loadapp kvgpu     # load bitstream and overlay; the driver follows by itself
ls -l /dev/dri/               # two cards: the display controller and kvgpu
sudo kvgpu-selftest --all --out report
```

The self test runs the steps T0 to T5 and stops at the first failure. It also shows the pictures on the monitor. Without a 1280×720 mode, or while a desktop runs, it says so and goes on without the monitor. To stop a desktop:

```sh
sudo systemctl stop weston 2>/dev/null; sudo xmutil desktop_disable
```

Without `xmutil`, `fpgautil` does the same:

```sh
cd /lib/firmware/xilinx/kvgpu
sudo fpgautil -b kvgpu.bit.bin -o kvgpu.dtbo   # load
sudo fpgautil -R                               # remove
```

If a step fails, see [`DEBUGGING.md`](DEBUGGING.md).

## Memory

The GPU needs physically contiguous memory, which Linux reserves at boot (CMA). The Kria boot script sets `cma=900M` for the K26, so nothing has to change. Check it with `grep -i cma /proc/meminfo`. Below 700 MB, change `cma=` in the `bootargs` of the boot script.

### Testing 40-bit addresses (T1)

The upper half of the 4 GB starts at `0x8_0000_0000`. The reserved memory is normally in the lower half, and the self test then says "no address above 4 GiB". To test the upper half once, boot with:

```
cma=900M@0x800000000-0x880000000
```

Go back to the old value afterwards. Some devices cannot reach the upper half, for example the SD card or the network.

## Play

```sh
# Your own copy of the game; nothing in it is changed
kvgpu-oyun --game "/home/petalinux/Amnesia The Dark Descent" --out report

# Measure one map without playing
kvgpu-oyun --game "/home/petalinux/Amnesia The Dark Descent" --bench maps/main/ch01/MAP.map --frames 900

# Load every map, then run for 30 minutes
kvgpu-dayaniklilik --game "/home/petalinux/Amnesia The Dark Descent" --out endurance --minutes 30
```

- The package holds *The Dark Descent* and *A Machine for Pigs*. The script sees from the folder which program to start; `--program` chooses by hand. The second game has not been tried on the board yet.
- `--count` also writes triangles, pixels and texture reads to `oyun.json`. It waits for the GPU after every step, so the game runs slower.
- `kareler.csv` splits the time of every frame into the parts of the engine, waiting for the GPU and waiting for the display.
- The endurance run also writes `sonuc.txt` (maps, load times, memory) and `sicaklik.csv` (temperature, clock and memory every five seconds).
- The first load of a map is slow. Later loads use files in `~/.local/share/kvgpu-oyun/.cache`.
- Keyboard and mouse are read from `/dev/input`. Use `sudo` unless your user is in the groups `input`, `video` and `render`.

## Testing the layer without PetaLinux

```sh
yocto/check.sh /big/folder parse   # reads the recipes and orders all tasks
yocto/check.sh /big/folder build   # also builds driver and self test, takes hours
yocto/check.sh /big/folder image   # installs all packages into a small image that does not boot
```
