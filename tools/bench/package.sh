#!/usr/bin/env bash
# Pack the ARM64 benchmark: program, libraries, generated scenes, script.
#
# usage: package.sh ENGINE_BUILD_DIR OUTPUT.tar.xz
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
repo=$(cd "$here/../.." && pwd)
build=$1 output=$2
sysroot=${KVGPU_ARM64_SYSROOT:-/opt/sysroot-arm64}
max_glibc=${KVGPU_MAX_GLIBC:-2.36} # PetaLinux 2024.1
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
p=$tmp/kv260-bench
mkdir -p "$p/bin" "$p/lib" "$p/licenses"
cp "$build"/Amnesia.bin.* "$p/bin/kvgpu-game"
aarch64-linux-gnu-strip "$p/bin/kvgpu-game"

# Everything the program needs except glibc itself, which must match the image.
glibc='^(ld-linux-aarch64|libc|libm|libdl|libpthread|librt|libresolv|libutil|libnss_.*|libanl)\.so'
queue=("$p/bin/kvgpu-game")
while [[ ${#queue[@]} -gt 0 ]]; do
  file=${queue[0]}; queue=("${queue[@]:1}")
  while read -r lib; do
    [[ $lib =~ $glibc || -e $p/lib/$lib ]] && continue
    found=$(find "$sysroot/usr/lib" "$sysroot/lib/" -name "$lib" | head -1)
    [[ -n $found ]] || { echo "missing library: $lib (needed by $file)" >&2; exit 1; }
    cp -L "$found" "$p/lib/$lib"
    queue+=("$p/lib/$lib")
    owner=$(basename "$(readlink -f "$found")")
    echo "$lib $owner" >> "$p/licenses/libraries.txt"
  done < <(aarch64-linux-gnu-readelf -d "$file" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p')
done
for doc in "$sysroot"/usr/share/doc/lib*/copyright; do
  [[ -e $doc ]] && cp "$doc" "$p/licenses/$(basename "$(dirname "$doc")").txt"
done
cp "$repo/engine/LICENSE" "$p/licenses/engine-GPL-3.0.txt"

needed=$(find "$p/bin" "$p/lib" -type f -exec aarch64-linux-gnu-objdump -T {} + 2>/dev/null |
  grep -oE 'GLIBC_[0-9.]+' | sort -uV | tail -1)
echo "highest glibc symbol version: $needed (limit $max_glibc)"
[[ $(printf '%s\n' "${needed#GLIBC_}" "$max_glibc" | sort -V | tail -1) == "$max_glibc" ]] ||
  { echo "too new for the board image" >&2; exit 1; }

python3 "$repo/tools/testgame/make_testgame.py" "$p/testgame"
cp "$here/run_bench.sh" "$p/"; cp "$here/BENI_OKU.md" "$p/"
echo "$(git -C "$repo" rev-parse --short HEAD 2>/dev/null || echo unknown) $needed" > "$p/BUILD"
tar -C "$tmp" --sort=name --owner=0 --group=0 --numeric-owner -cf - kv260-bench | xz -T0 -6 > "$output"
ls -lh "$output"
