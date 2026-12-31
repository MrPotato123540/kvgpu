# Development environment

One command installs everything needed to build the engine, the models and the RTL. Both ways use the same scripts.

## With Docker (Debian 12)

```sh
docker build -t kvgpu-dev .
docker run --rm -it -v "$PWD:/work" -w /work --user "$(id -u):$(id -g)" kvgpu-dev
```

The Debian packages come from a fixed day of `snapshot.debian.org`, so the image stays the same later.

## Without Docker or root (Debian or Ubuntu)

```sh
tools/dev/setup.sh      # installs into ~/.local/share/kvgpu-dev
tools/dev/run.sh bash   # shell inside the environment, repository at /work
```

Nothing is installed into the system. Delete the folder to remove it.

## Checks

GitHub runs the parts of one script. Run it before a push to `main`:

```sh
tools/check_all.sh                       # content, licences, scripts, unit tests, short RTL tests
tools/check_all.sh engine build/engine   # builds the engine and compares the devices on the test scenes
```

These workflows start by hand on the Actions page ("Run workflow"):

| Workflow | Option | What it does |
|---|---|---|
| Engine | `packages` | Builds the packages for board and PC |
| Engine | `desktop` | Builds the unchanged desktop renderer and its 86 unit tests, about two hours |
| Yocto | `parse`, `build`, `image` | Checks the recipes, builds driver and self test, or installs all packages into an image |
| Development image | | Builds the image from scratch |

## Contents

| Tool | Purpose |
|---|---|
| gcc (x86-64) | PC builds and unit tests |
| aarch64-linux-gnu-gcc, `/opt/sysroot-arm64` | Cross compiling for the board |
| qemu-aarch64-static | Running ARM64 programs on a PC |
| Verilator, sv2v, Yosys | RTL simulation and synthesis checks |
| Mesa llvmpipe | OpenGL without a graphics card |
| Shaderc | The engine's Vulkan path, PC only |

Versions and checksums are in `tools/dev/versions.env`. `tools/dev/check_env.sh` tests the installation. Ubuntu 22.04 has glibc 2.35 and the board 2.36, so programs built with its sysroot also run on the board.
