#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Builds the module and its tests and runs them in a virtual ARM64 machine.
#
# usage: run_qemu.sh KERNEL_BUILD [WORK]
#   KERNEL_BUILD  output folder of an ARM64 kernel build (Image, headers); see
#                 tests/kernel.config for the options the tests want
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
kernel=$(cd "$1" && pwd); work=${2:-$(mktemp -d)}
cross=${CROSS_COMPILE:-aarch64-linux-gnu-}
mkdir -p "$work/root"
make -s -C "$kernel" M="$here/.." ARCH=arm64 CROSS_COMPILE="$cross" W=1 modules 2>&1 | tee "$work/module.log"
if grep -iE 'warning|error' "$work/module.log"; then exit 1; fi
make -s -C "$kernel" ARCH=arm64 CROSS_COMPILE="$cross" INSTALL_HDR_PATH="$work/usr" headers_install > /dev/null
for program in init kvgpu_test; do
  "${cross}gcc" -static -O2 -Wall -Wextra -pthread -isystem "$work/usr/include" "$here/$program.c" -o "$work/root/$program"
done
declare -A jobs
for program in drm_test screen_test; do
  "${cross}g++" -static -O2 -std=c++17 -pthread -ffp-contract=off -DKVGPU_WITH_DRM -isystem "$work/usr/include" -I"$here/../../libkvgpu" \
    -I"$here/../../spec/gen" "$here"/../../libkvgpu/{kvgpu,effects,backend_model,backend_drm,screen,tests/scenes}.cpp \
    "$here"/../../model/{gpu,kvmodel,refgpu}.cpp "$here/../../libkvgpu/tests/$program.cpp" -o "$work/root/$program" &
  jobs[$!]=$program
done
for job in "${!jobs[@]}"; do wait "$job"; done
cp "$here/../kvgpu.ko" "$work/root/"
(cd "$work/root" && find . | cpio --quiet -o -H newc) > "$work/initrd"
timeout "${KVGPU_QEMU_TIMEOUT:-600}" qemu-system-aarch64 -M virt,gic-version=3 -cpu cortex-a53 -smp 4 -m 1G -nographic -no-reboot -nic none \
  -kernel "$kernel/arch/arm64/boot/Image" -initrd "$work/initrd" -append "console=ttyAMA0 rdinit=/init panic=-1 cma=256M" \
  < /dev/null | tee "$work/console.log" | sed 's/\r$//' | grep -vE '^\[ +[0-9.]+\] ' || true
# The kernel's own checks count too: lockdep, sleeping in atomic context, DMA API.
# vkms never says how long its DMA segments may be, that one is not ours.
if grep -v 'debug_dma_map_sg\|DMA-API: vkms vkms: mapping sg segment longer' "$work/console.log" | grep -E 'BUG:|WARNING:|Oops|DMA-API:.*(error|not|leak)|possible circular|Unable to handle'; then exit 1; fi
grep -q 'QEMU TEST PASSED' "$work/console.log"
