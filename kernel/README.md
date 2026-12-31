# Linux driver

`kvgpu.ko` is a small DRM driver that offers the GPU to Linux as `/dev/dri/renderD*`. Licence: GPL-2.0-only.

| File | Purpose |
|---|---|
| `kvgpu_drm.h` | Interface for programs (ioctls) |
| `kvgpu_drv.c` | Finding the device, allocating and sharing buffers |
| `kvgpu_job.c` | Command ring, interrupt, timeout and reset |
| `kvgpu_check.c` | Checks command lists |
| `kvgpu_fake.c` | Test device without hardware (`fake=1`) |
| `kvgpu_regs.h` | Generated from `spec/kvgpu.yaml` |

## Why every list is checked

The SMMU, which could limit the GPU's memory access, is off by default on this board. A wrong address could overwrite kernel memory. So the driver:

1. copies the list, and the lists it calls, into its own memory. A program cannot change it after the check;
2. follows the state registers like the GPU does and computes the widest address range each `DRAW`, `LOAD` and `STORE` can touch;
3. rejects the list with `EINVAL` unless every range lies inside one buffer of that program.

When another program used the GPU before, the driver clears the tile memory and restores state and curve tables first. Programs cannot see each other's pictures.

If a job takes longer than 3 seconds or the GPU reports an error, the driver resets the GPU. Waiting jobs end with `EIO`, later jobs run normally.

## Build and test

```sh
# KERNEL_SRC is the output folder of a finished kernel build (make O=...)
make -C kernel KERNEL_SRC=/path/linux-build ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu-

# Load the module with the fake device in an ARM64 virtual machine.
# The kernel's lock, memory and DMA checks are on (tests/kernel.config), and a warning fails the test
kernel/tests/run_qemu.sh /path/linux-build
```

`run_board_kernel.sh` does the same with the board's own kernel and the install package, see [`docs/PETALINUX.md`](../docs/PETALINUX.md).

`check_fuzz` sends random lists through the check, runs the accepted ones on the GPU model and makes sure that none reaches outside its buffers. It runs in CI.
