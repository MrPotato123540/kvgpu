#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Remove everything that kur.sh installed. The game and its saves stay.
# usage: sudo sh /opt/kvgpu/kaldir.sh
set -u
root=${KVGPU_ROOT:-}
if [ -z "$root" ]; then
  [ "$(id -u)" -eq 0 ] || { echo "Run it with sudo." >&2; exit 1; }
  if [ -e /sys/module/kvgpu ]; then
    xmutil unloadapp
    rmmod kvgpu || { echo "The driver is still in use, nothing was removed. Close the game or restart the board." >&2; exit 1; }
  fi
fi
for file in "$root"/lib/modules/*/updates/kvgpu.ko; do
  if [ -e "$file" ]; then
    rm -f "$file"
    rmdir "$(dirname "$file")" 2> /dev/null
  fi
done
rm -f "$root/usr/bin/kvgpu-selftest" "$root/usr/bin/kvgpu-oyun" "$root/usr/bin/kvgpu-dayaniklilik"
rm -rf "$root/lib/firmware/xilinx/kvgpu" "$root/opt/kvgpu"
[ -n "$root" ] || depmod -a
sync
echo "Removed."
