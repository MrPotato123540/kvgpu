#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Pack the driver, the self test and the engine for a KV260 that already runs
# PetaLinux 2024.1: the scripts of tools/board copy them into that system.
#
# usage: board_package.sh KERNEL_BUILD GAME_PACKAGE OUTPUT.zip
#   KERNEL_BUILD  output folder of the board's kernel: linux-xlnx at the commit
#                 of the image, with the options from its /proc/config.gz
#   GAME_PACKAGE  kvgpu-oyun.tar.xz from tools/package.sh
# CC_ARM64: the compiler, best the same main version as the kernel's (12)
set -euo pipefail
repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
kernel=$(cd "$1" && pwd) game=$(realpath "$2") output=$(realpath -m "$3")
cc=${CC_ARM64:-aarch64-linux-gnu-gcc}
cxx=${cc/gcc/g++}
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
p=$tmp/kvgpu-kart
mkdir -p "$p"/{kernel,bin,test,firmware} "$tmp/module"
cp "$repo"/tools/board/*.sh "$p/"
cp "$repo/LICENSE" "$p/LICENSE-Apache-2.0.txt"
cp "$repo/kernel/LICENSE" "$p/kernel/LICENSE-GPL-2.0.txt"

make -s -C "$repo/kernel/overlay"
cp "$repo/kernel/overlay/"{kvgpu.dtbo,shell.json} "$p/firmware/"

# A build of the Image alone leaves the exported symbols under another name.
[[ -s $kernel/Module.symvers ]] || cp "$kernel/vmlinux.symvers" "$kernel/Module.symvers"
cp "$repo"/kernel/{Makefile,*.c,*.h} "$tmp/module/"
make -C "$kernel" M="$tmp/module" ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- CC="$cc" modules > "$tmp/log" 2>&1 ||
  { cat "$tmp/log" >&2; exit 1; }
if grep -E 'warning:|undefined!' "$tmp/log"; then echo "the module does not fit this kernel build" >&2; exit 1; fi
aarch64-linux-gnu-strip --strip-debug "$tmp/module/kvgpu.ko" -o "$p/kernel/kvgpu.ko"
cat "$kernel/include/config/kernel.release" > "$p/kernel/release"

# The build notes every option that the module or a header of it asks for. One
# of them different on the board can mean other sizes and places of the
# kernel's data. The version text of the tools is no such option.
grep -oh 'include/config/[A-Za-z0-9_]*' "$tmp/module"/.kvgpu*.cmd | sed 's|.*/|CONFIG_|' | sort -u |
  grep -vE '^CONFIG_(CC_VERSION_TEXT|PAHOLE_.*)$' > "$tmp/asked"
sed -n 's/^\(CONFIG_[A-Za-z0-9_]*\)=.*/\1/p' "$kernel/.config" > "$tmp/set"
grep '^CONFIG_' "$kernel/.config" | awk -F= 'NR == FNR { asked[$1]; next } $1 in asked' "$tmp/asked" - > "$p/kernel/options_set"
grep -Fxv -f "$tmp/set" "$tmp/asked" > "$p/kernel/options_unset"
[[ $(wc -l < "$p/kernel/options_set") -gt 100 ]] || { echo "no options found" >&2; exit 1; }

"$cc" -static -O2 -Wall -pthread -I"$repo/kernel" "$repo/kernel/tests/kvgpu_test.c" -o "$p/test/kvgpu_test"
lib=$repo/libkvgpu
common=(-static -O2 -std=c++17 -ffp-contract=off -DKVGPU_WITH_DRM -I"$lib" -I"$repo/spec/gen"
  "$lib"/{kvgpu,effects,backend_model,backend_drm,screen,tests/scenes}.cpp "$repo"/model/{gpu,kvmodel,refgpu}.cpp)
"$cxx" "${common[@]}" "$lib/tests/drm_test.cpp" -o "$p/test/drm_test" &
"$cxx" "${common[@]}" "$lib/tests/selftest.cpp" -o "$p/bin/kvgpu-selftest" &
wait -n; wait -n
aarch64-linux-gnu-strip "$p"/test/* "$p"/bin/*

tar -C "$p" -xJf "$game"
[[ -x $p/kvgpu-oyun/bin/amnesia-the-dark-descent ]] || { echo "$game is not the game package" >&2; exit 1; }
{
  echo "kvgpu $(git -c safe.directory='*' -C "$repo" rev-parse --short HEAD 2>/dev/null || echo unknown)"
  echo "kernel $(cat "$p/kernel/release"), $("$cc" --version | head -1)"
  echo "engine $(cat "$p/kvgpu-oyun/BUILD")"
} > "$p/BUILD"
chmod 755 "$p"/*.sh
rm -f "$output"
(cd "$tmp" && zip -q -r -X -9 "$output" kvgpu-kart)
cat "$p/BUILD"; ls -lh "$output"
