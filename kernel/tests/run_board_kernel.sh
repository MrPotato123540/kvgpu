#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Runs tools/board/kur.sh and dene.sh with the kernel of the board itself in a
# virtual ZynqMP, before anything touches the card.
#
# usage: run_board_kernel.sh IMAGE PACKAGE.zip BUSYBOX [WORK]
#   IMAGE       arch/arm64/boot/Image of the board's system
#   PACKAGE     from tools/board_package.sh
#   BUSYBOX     a static one for ARM64
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
image=$(realpath "$1") package=$(realpath "$2") busybox=$(realpath "$3") work=${4:-$(mktemp -d)}
root=$work/root
rm -rf "$root"; mkdir -p "$root"/{bin,sbin,usr/bin,usr/sbin,proc,sys,dev,tmp,opt,etc}
unzip -q "$package" -d "$root"
release=$(cat "$root/kvgpu-kart/kernel/release")
mkdir -p "$root/lib/modules/$release"
: > "$root/lib/modules/$release/modules.order"
: > "$root/lib/modules/$release/modules.builtin"
rm -rf "$root"/kvgpu-kart/kvgpu-oyun/{lib,licenses} # not needed to load a driver
head -c 2000000 /dev/zero > "$root/kvgpu-kart/kvgpu.bit.bin"
cp "$busybox" "$root/bin/busybox"
cat > "$root/init" <<'I'
#!/bin/busybox sh
/bin/busybox --install -s
export PATH=/bin:/sbin:/usr/bin:/usr/sbin
mount -t proc proc /proc; mount -t sysfs sys /sys; mount -t devtmpfs dev /dev
exec > /dev/ttyPS0 2>&1
cd /kvgpu-kart
sh kur.sh; echo "kur.sh: $?"
sh dene.sh /tmp/report; echo "dene.sh: $?"
cat /tmp/report
sh /opt/kvgpu/kaldir.sh; echo "kaldir.sh: $?"
find /opt /lib/firmware /usr/bin/kvgpu* 2> /dev/null
echo "BOARD KERNEL TEST ENDED"
poweroff -f
I
chmod +x "$root/init"
(cd "$root" && find . | cpio --quiet -o -H newc | gzip -1) > "$work/initrd"
dtc -q -I dts -O dtb -o "$work/board.dtb" "$here/zynqmp-qemu.dts"
timeout "${KVGPU_QEMU_TIMEOUT:-900}" qemu-system-aarch64 -M xlnx-zcu102 -m 2G -smp 4 -display none -serial stdio -no-reboot \
  -kernel "$image" -dtb "$work/board.dtb" -initrd "$work/initrd" \
  -append "console=ttyPS0,115200 earlycon=cdns,mmio,0xff000000,115200n8 cma=900M panic=-1" < /dev/null |
  sed -u 's/\r$//' | tee "$work/console.log"
for wanted in 'kur.sh: 0' 'dene.sh: 0' 'DRIVER TEST PASSED' 'kaldir.sh: 0'; do
  grep -q "^$wanted" "$work/console.log" || { echo "missing: $wanted" >&2; exit 1; }
done
echo "BOARD KERNEL TEST PASSED"
