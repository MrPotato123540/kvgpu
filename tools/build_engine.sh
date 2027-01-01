#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Configure and build the engine inside the development environment.
#
# usage: build_engine.sh x64|arm64 kvgpu|desktop BUILD_DIR [ninja arguments...]
set -euo pipefail
repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
arch=$1 backend=$2 build=$3; shift 3
mkdir -p "$build"
flags=(-G Ninja -DCMAKE_BUILD_TYPE=Release -DUSERDIR_RESOURCES=ON
  -DHPL2_BUILD_LEGACY_DEPENDENCIES=ON -DHPL2_USE_SYSTEM_LIBRARIES=ON -DHPL2_USE_SYSTEM_SDL2=ON
  -DHPL2_BUILD_TOOLS=OFF -DHPL2_BUILD_LAUNCHER=OFF)
if command -v ccache >/dev/null; then
  flags+=(-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache)
fi
shaderc=${KVGPU_SHADERC:-/opt/shaderc-$arch}
case $arch in
  x64) export PKG_CONFIG_PATH=$shaderc/lib/pkgconfig ;;
  arm64)
    # The packaged SDL2 CMake file names the target's own /usr; pkg-config
    # honours the sysroot.
    flags+=("-DCMAKE_TOOLCHAIN_FILE=$repo/tools/dev/toolchain-aarch64.cmake" -DCMAKE_DISABLE_FIND_PACKAGE_SDL2=ON
      "-DHPL2_SHADERC_INCLUDE_DIR=$shaderc/include" "-DHPL2_SHADERC_LIBRARY=$shaderc/lib/libshaderc_combined.a") ;;
  *) echo "unknown architecture: $arch" >&2; exit 2 ;;
esac
case $backend in
  kvgpu) flags+=(-DHPL2_ENABLE_KVGPU=ON "-DHPL2_KVGPU_GL_REFERENCE=${KVGPU_GL_REFERENCE:-OFF}") ;;
  desktop) ;;
  *) echo "unknown backend: $backend" >&2; exit 2 ;;
esac
cmake -S "$repo/engine/amnesia-the-dark-descent/src" -B "$build" "${flags[@]}" > "$build.configure.log" 2>&1 ||
  { tail -40 "$build.configure.log"; exit 1; }
if [[ $# -eq 0 ]]; then set -- Amnesia; fi
exec ninja -C "$build" "$@"
