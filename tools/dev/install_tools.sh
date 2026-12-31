#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Build the pinned tools (Verilator, Yosys, sv2v, Shaderc for both targets)
# into PREFIX. Runs inside the development root (Docker or run.sh).
#
# usage: install_tools.sh PREFIX [verilator|yosys|sv2v|shaderc-x64|shaderc-arm64 ...]
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
# shellcheck source=versions.env disable=SC1091
source "$here/versions.env"
prefix=$1; shift
tools=("$@"); [[ ${#tools[@]} -gt 0 ]] || tools=(sv2v verilator yosys)
jobs=${KVGPU_JOBS:-$(nproc)}
sysroot=${KVGPU_ARM64_SYSROOT:-/opt/sysroot-arm64}
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
mkdir -p "$prefix/bin"
if [[ -s /run/ca.crt ]]; then
  export CURL_CA_BUNDLE=/run/ca.crt GIT_SSL_CAINFO=/run/ca.crt SSL_CERT_FILE=/run/ca.crt
fi

fetch() { # url sha256 file
  curl --fail --silent --show-error --location --retry 3 --output "$3" "$1"
  echo "$2  $3" | sha256sum --check --strict --quiet
}
build_shaderc() { # destination, extra cmake arguments
  local dest=$1; shift
  if [[ ! -d $work/shaderc ]]; then
    fetch "https://github.com/google/shaderc/archive/refs/tags/$SHADERC_VERSION.tar.gz" "$SHADERC_SHA256" "$work/shaderc.tgz"
    mkdir "$work/shaderc"; tar -xzf "$work/shaderc.tgz" -C "$work/shaderc" --strip-components=1
    (cd "$work/shaderc" && python3 utils/git-sync-deps >/dev/null 2>&1)
  fi
  cmake -S "$work/shaderc" -B "$work/shaderc-build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DSHADERC_SKIP_TESTS=ON -DSHADERC_SKIP_EXAMPLES=ON \
    -DSHADERC_SKIP_EXECUTABLES=ON -DSHADERC_SKIP_COPYRIGHT_CHECK=ON -DSPIRV_SKIP_TESTS=ON \
    -DSHADERC_ENABLE_WERROR_COMPILE=OFF "$@" >/dev/null
  cmake --build "$work/shaderc-build" --target shaderc_combined --parallel "$jobs" >/dev/null
  mkdir -p "$dest/include" "$dest/lib/pkgconfig"
  cp -a "$work/shaderc/libshaderc/include/shaderc" "$dest/include/"
  cp "$work/shaderc-build/libshaderc/libshaderc_combined.a" "$dest/lib/"
  # shellcheck disable=SC2016 # pkg-config expands these, not the shell
  printf 'prefix=%s\nName: shaderc\nDescription: shaderc\nVersion: %s\nLibs: -L${prefix}/lib -lshaderc_combined -lpthread\nCflags: -I${prefix}/include\n' \
    "$dest" "${SHADERC_VERSION#v}" > "$dest/lib/pkgconfig/shaderc.pc"
  rm -rf "$work/shaderc-build"
}

for tool in "${tools[@]}"; do
  echo "== $tool"
  case $tool in
    sv2v)
      fetch "https://github.com/zachjs/sv2v/releases/download/v$SV2V_VERSION/sv2v-Linux.zip" "$SV2V_SHA256" "$work/sv2v.zip"
      python3 -I -c 'import sys,zipfile; z=zipfile.ZipFile(sys.argv[1]); n=[i for i in z.namelist() if i.endswith("/sv2v")][0]; open(sys.argv[2],"wb").write(z.read(n))' \
        "$work/sv2v.zip" "$prefix/bin/sv2v"
      chmod +x "$prefix/bin/sv2v" ;;
    verilator)
      fetch "https://github.com/verilator/verilator/archive/refs/tags/v$VERILATOR_VERSION.tar.gz" "$VERILATOR_SHA256" "$work/v.tgz"
      mkdir "$work/v"; tar -xzf "$work/v.tgz" -C "$work/v" --strip-components=1
      (cd "$work/v" && autoconf && ./configure --prefix="$prefix" >/dev/null && make -j"$jobs" >/dev/null && make install >/dev/null) ;;
    yosys)
      fetch "https://github.com/YosysHQ/yosys/releases/download/$YOSYS_VERSION/yosys.tar.gz" "$YOSYS_SHA256" "$work/y.tgz"
      mkdir "$work/y"; tar -xzf "$work/y.tgz" -C "$work/y"
      dir=$work/y; [[ -f $dir/Makefile ]] || dir=$(echo "$work"/y/*/)
      (cd "$dir" && make config-gcc >/dev/null && make -j"$jobs" PREFIX="$prefix" >/dev/null && make install PREFIX="$prefix" >/dev/null) ;;
    shaderc-x64) build_shaderc /opt/shaderc-x64 ;;
    shaderc-arm64)
      build_shaderc /opt/shaderc-arm64 -DCMAKE_TOOLCHAIN_FILE="$here/toolchain-aarch64.cmake" -DKVGPU_ARM64_SYSROOT="$sysroot" ;;
    *) echo "unknown tool: $tool" >&2; exit 2 ;;
  esac
done
