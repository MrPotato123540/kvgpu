#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# The checks that GitHub runs, for the own machine. The workflows call the same parts.
#
# usage: tools/check_all.sh [checks|models|rtl|engine BUILD_DIR ...]
#   checks   game content, copied code, licences, scripts, generated files (seconds)
#   models   GPU models and libkvgpu with their unit tests (a minute)
#   rtl      lint and short runs of every test bench (minutes)
#   engine   builds the engine in BUILD_DIR and runs it on the test scenes (minutes)
# Without names: checks, models and rtl. Tools: docs/DEVELOPMENT.md.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."

checks() {
  python3 tools/check_assets.py
  python3 tools/check_assets.py --history
  python3 tools/check_copying.py
  python3 -m unittest discover -s tools/tests
  mapfile -t scripts < <(git ls-files '*.sh' ':!engine')
  if command -v shellcheck > /dev/null; then shellcheck "${scripts[@]}" .githooks/pre-commit
  else echo "shellcheck is not installed: scripts not checked"; fi
  python3 -m compileall -q tools
  python3 tools/gen_spec.py --check
  tclsh vivado/tests/test_scripts.tcl
  make -C kernel/overlay
  # No attribution lines or personal mail addresses outside engine/.
  if git grep -nE '(Co-Authored-By|Claude-Session):|@(gmail|hotmail|outlook)\.' -- . \
    ':!engine' ':!.github' ':!tools/check_all.sh'; then return 1; fi
}

models() {
  build=${KVGPU_CHECK_BUILD:-build/check}
  cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release
  cmake --build "$build"
  ctest --test-dir "$build" --output-on-failure -j "$(nproc)"
  # The screen effects have NEON code.
  aarch64-linux-gnu-g++ -static -O2 -std=c++17 -ffp-contract=off libkvgpu/effects.cpp libkvgpu/tests/effects_test.cpp -o "$build/effects_arm64"
  "$(command -v qemu-aarch64 || command -v qemu-aarch64-static)" "$build/effects_arm64"
}

rtl() { # the long runs are done before a pull request, see rtl/README.md
  python3 tools/gen_geom.py --check
  tb/run.sh lint math raster interp rop texmath tex frag setup geom +count=20000
  tb/run.sh random +count=50
  KVGPU_PIPES=2 KVGPU_UNITS=2 tb/run.sh random +count=50
}

engine() {
  build=$(realpath -m "$1")
  export HOME=$build/home ALSOFT_DRIVERS=null SDL_VIDEODRIVER=dummy
  mkdir -p "$HOME"
  KVGPU_GL_REFERENCE=ON tools/build_engine.sh x64 kvgpu "$build" Amnesia SkinningKernelTest TriangleOrderTest
  for test in SkinningKernelTest TriangleOrderTest; do "$(find "$build" -maxdepth 3 -name "$test.bin*" -type f | head -1)"; done
  python3 tools/testgame/make_testgame.py "$build/testgame"
  game=$(realpath "$build"/Amnesia.bin.*)
  (cd "$build/testgame"; for m in maps/*.map; do "$game" -cwd --bench "$m" --frames 1000 --csv "$build/$(basename "$m").csv"; done)
  python3 tools/shaders/write_glsl.py "$build/glsl"
  tools/testgame/compare_devices.py "$game" "$build/testgame" --glsl "$build/glsl" --out "$build/pictures"
  tools/testgame/check_menu.sh "$game" "$build/testgame" script
}

[[ $# -gt 0 ]] || set -- checks models rtl
while [[ $# -gt 0 ]]; do
  part=$1; shift
  echo "== $part"
  case $part in
    checks|models|rtl) "$part" ;;
    engine) engine "${1:?engine needs a build directory}"; shift ;;
    *) echo "unknown part: $part" >&2; exit 2 ;;
  esac
done
echo "all checks passed"
