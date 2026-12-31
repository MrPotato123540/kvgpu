#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Install the driver, the bitstream, the self test and the engine on a running
# PetaLinux 2024.1 system of the KV260, without a new image.
#
# usage: sudo sh kur.sh [--check]
#   --check  only compare the kernel, change nothing
#
# Put your bitstream kvgpu.bit.bin beside this script first. kaldir.sh removes
# everything again. Runs with busybox sh.
#
# A module that was built for a kernel with other options would write to wrong
# places in memory, and this kernel does not notice that by itself. So the
# script compares every option that the module's headers ask for with the
# options of the running kernel, and stops at the first difference.
set -u
here=$(cd "$(dirname "$0")" && pwd)
root=${KVGPU_ROOT:-}                       # another place than /, for tests
config=${KVGPU_CONFIG:-/proc/config.gz}
release=${KVGPU_RELEASE:-$(uname -r)}
check=0
case ${1:-} in
  '') ;;
  --check) check=1 ;;
  *) sed -n '3,/^set /s/^# \{0,1\}//p' "$0"; exit 2 ;;
esac
fail() { echo "NOT INSTALLED: $*" >&2; exit 1; }
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT

built_for=$(cat "$here/kernel/release")
[ "$release" = "$built_for" ] || fail "this kernel is $release, the module is for $built_for"
if [ ! -e "$config" ]; then modprobe configs 2> /dev/null; fi
gzip -dc "$config" > "$tmp/config" 2> /dev/null
[ -s "$tmp/config" ] || fail "cannot read $config"
grep '^CONFIG_' "$tmp/config" > "$tmp/set"
sed 's/=.*//' "$tmp/set" > "$tmp/names"
grep -Fxv -f "$tmp/set" "$here/kernel/options_set" | sed 's/^/  the module wants /' > "$tmp/differences"
grep -Fx -f "$here/kernel/options_unset" "$tmp/names" | sed 's/^/  the module does not know /' >> "$tmp/differences"
if [ -s "$tmp/differences" ]; then
  cp "$tmp/config" "$here/cekirdek-ayarlari.txt" 2> /dev/null && sync
  cat "$tmp/differences" >&2
  fail "the kernel has other options. Send the file cekirdek-ayarlari.txt."
fi
echo "Kernel: $release, all options that matter are the same."
[ $check -eq 0 ] || exit 0

[ -n "$root" ] || [ "$(id -u)" -eq 0 ] || fail "run it with sudo"
bitstream=$here/kvgpu.bit.bin
[ -f "$bitstream" ] || fail "put kvgpu.bit.bin into $here first"
size=$(wc -c < "$bitstream")
[ "$size" -gt 1000000 ] || fail "kvgpu.bit.bin has only $size bytes, the copy is not complete"
[ ! -e "$root/sys/module/kvgpu" ] || fail "the driver is in use: sudo xmutil unloadapp; sudo rmmod kvgpu"

# Everything is copied beside its place first, so a full disk leaves nothing half done.
modules=$root/lib/modules/$release
firmware=$root/lib/firmware/xilinx
[ -d "$modules" ] || fail "$modules does not exist"
mkdir -p "$modules/updates" "$firmware" "$root/opt" "$root/usr/bin" || fail "cannot write"
rm -rf "$root/opt/kvgpu.new" "$root/opt/kvgpu-firmware.new"
if ! { mkdir "$root/opt/kvgpu.new" "$root/opt/kvgpu-firmware.new" &&
  cp -R "$here/kvgpu-oyun/." "$root/opt/kvgpu.new/" &&
  cp -R "$here/test" "$here/kaldir.sh" "$root/opt/kvgpu.new/" &&
  cp "$here/bin/kvgpu-selftest" "$root/opt/kvgpu.new/bin/" &&
  cp "$bitstream" "$here/firmware/kvgpu.dtbo" "$here/firmware/shell.json" "$root/opt/kvgpu-firmware.new/" &&
  cp "$here/kernel/kvgpu.ko" "$modules/updates/kvgpu.ko.new"; }; then
  rm -rf "$root/opt/kvgpu.new" "$root/opt/kvgpu-firmware.new" "$modules/updates/kvgpu.ko.new"
  fail "copying failed, is the card full?"
fi
# An unpacking on Windows loses these.
chmod 755 "$root/opt/kvgpu.new" "$root/opt/kvgpu.new"/bin/* "$root/opt/kvgpu.new"/test/* "$root/opt/kvgpu.new"/*.sh "$root/opt/kvgpu-firmware.new"
chmod 644 "$root/opt/kvgpu-firmware.new"/* "$modules/updates/kvgpu.ko.new"
rm -rf "$root/opt/kvgpu" "$firmware/kvgpu"
mv "$root/opt/kvgpu.new" "$root/opt/kvgpu"
mv "$root/opt/kvgpu-firmware.new" "$firmware/kvgpu"
mv "$modules/updates/kvgpu.ko.new" "$modules/updates/kvgpu.ko"
ln -sf /opt/kvgpu/bin/kvgpu-selftest "$root/usr/bin/kvgpu-selftest"
ln -sf /opt/kvgpu/kvgpu-oyun.sh "$root/usr/bin/kvgpu-oyun"
ln -sf /opt/kvgpu/kvgpu-dayaniklilik.sh "$root/usr/bin/kvgpu-dayaniklilik"
sync
[ -z "$root" ] || { echo "Installed below $root."; exit 0; }

depmod -a "$release" || fail "depmod did not work"
modinfo kvgpu > /dev/null 2>&1 || fail "modprobe does not find the driver"
# The daemon behind xmutil reads the list of applications when it starts.
if command -v systemctl > /dev/null 2>&1; then systemctl try-restart dfx-mgr.service 2> /dev/null; fi
cma=$(sed -n 's/^CmaTotal: *\([0-9]*\) kB/\1/p' /proc/meminfo)
echo "Memory for the GPU: $((${cma:-0} / 1024)) MB"
[ "${cma:-0}" -ge 700000 ] || echo "WARNING: less than 700 MB, see docs/PETALINUX.md about cma=" >&2
echo "Installed. Next: sudo sh $here/dene.sh"
