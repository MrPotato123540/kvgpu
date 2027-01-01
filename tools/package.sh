#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Pack both games with their libraries, licences, the generated scenes and a script.
#
# usage: package.sh bench|game|preview ENGINE_BUILD_DIR OUTPUT.tar.xz
#   bench    ARM64, measures the CPU on the board      (tools/bench)
#   game     ARM64, plays on the board with the GPU    (tools/game)
#   preview  x86-64, draws with the GPU model on a PC  (tools/preview)
set -euo pipefail
repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
kind=$1 build=$2 output=$3
case $kind in
  bench|game)
    name=$([[ $kind == bench ]] && echo kv260-bench || echo kvgpu-oyun)
    cross=aarch64-linux-gnu- loader=ld-linux-aarch64
    root=${KVGPU_ARM64_SYSROOT:-/opt/sysroot-arm64}
    max_glibc=${KVGPU_MAX_GLIBC:-2.36} ;; # PetaLinux 2024.1
  preview)
    name=kvgpu-onizleme cross='' loader=ld-linux-x86-64
    root=''
    max_glibc=${KVGPU_MAX_GLIBC:-2.35} ;; # Ubuntu 22.04
  *) echo "unknown package: $kind" >&2; exit 2 ;;
esac
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
p=$tmp/$name
mkdir -p "$p/bin" "$p/lib" "$p/licenses"
games=(amnesia-the-dark-descent amnesia-a-machine-for-pigs)
queue=()
for game in "${games[@]}"; do
  cp "$build/$game" "$p/bin/"
  "${cross}strip" "$p/bin/$game"
  queue+=("$p/bin/$game")
done

# Everything the program needs except glibc itself, which must match the system.
glibc="^($loader|libc|libm|libdl|libpthread|librt|libresolv|libutil|libnss_.*|libanl)\.so"
while [[ ${#queue[@]} -gt 0 ]]; do
  file=${queue[0]}; queue=("${queue[@]:1}")
  while read -r lib; do
    [[ $lib =~ $glibc || -e $p/lib/$lib ]] && continue
    found=$(find "$root/usr/lib" "$root/lib/" -name "$lib" -not -path '*-linux-gnux32/*' 2>/dev/null | head -1)
    [[ -n $found ]] || { echo "missing library: $lib (needed by $file)" >&2; exit 1; }
    cp -L "$found" "$p/lib/$lib"
    queue+=("$p/lib/$lib")
    echo "$lib $(basename "$(readlink -f "$found")")" >> "$p/licenses/libraries.txt"
  done < <("${cross}readelf" -d "$file" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p')
done
if [[ $kind == game ]]; then
  # SDL before 2.0.22 can read keyboard and mouse only together with a window system.
  grep -qa 'dummy video driver with evdev' "$p/lib/libSDL2-2.0.so.0" ||
    { echo "this SDL has no \"evdev\" driver: no keyboard and mouse on the board" >&2; exit 1; }
  cp -rL "$root/usr/share/alsa" "$p/alsa"
fi
for doc in "$root"/usr/share/doc/lib*/copyright; do
  [[ -e $doc ]] && cp "$doc" "$p/licenses/$(basename "$(dirname "$doc")").txt"
done
cp "$repo/engine/LICENSE" "$p/licenses/engine-GPL-3.0.txt"
cp "$repo/LICENSE" "$p/licenses/kvgpu-Apache-2.0.txt"

needed=$(find "$p/bin" "$p/lib" -type f -exec "${cross}objdump" -T {} + 2>/dev/null |
  grep -oE 'GLIBC_[0-9.]+' | sort -uV | tail -1)
echo "highest glibc symbol version: $needed (limit $max_glibc)"
[[ $(printf '%s\n' "${needed#GLIBC_}" "$max_glibc" | sort -V | tail -1) == "$max_glibc" ]] ||
  { echo "too new for the target system" >&2; exit 1; }

if [[ $kind != game ]]; then
  python3 "$repo/tools/testgame/make_testgame.py" "$p/testgame"
  python3 "$repo/tools/testgame/make_testgame.py" "$p/testgame-pigs" amnesia-a-machine-for-pigs
fi
cp "$repo/tools/$kind"/* "$p/"
cp "$repo/tools/game/which_game.sh" "$p/"
echo "$(git -c safe.directory='*' -C "$repo" rev-parse --short HEAD 2>/dev/null || echo unknown) $needed" > "$p/BUILD"
tar -C "$tmp" --sort=name --owner=0 --group=0 --numeric-owner -cf - "$name" | xz -T0 -6 > "$output"
ls -lh "$output"
