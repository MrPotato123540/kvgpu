#!/usr/bin/env bash
# Builds and runs the RTL test benches with Verilator.
#
# usage: tb/run.sh [lint|BENCH ...] [+count=N]     without names: all of them
#   KVGPU_TB_BUILD   build folder, default build/tb
set -euo pipefail
root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
build=${KVGPU_TB_BUILD:-$root/build/tb}
cd "$root"
export OBJCACHE=${OBJCACHE:-}
packages=(rtl/kvgpu_pkg.sv rtl/kv_fp_pkg.sv rtl/kv_types_pkg.sv rtl/kv_mini_pkg.sv)
names=(); options=()
for a in "$@"; do case $a in +*) options+=("$a") ;; *) names+=("$a") ;; esac; done
if [[ ${#names[@]} -eq 0 ]]; then
  names=(lint); for f in tb/tb_*.cpp; do f=${f##*/tb_}; names+=("${f%.cpp}"); done
fi
for name in "${names[@]}"; do
  if [[ $name == lint ]]; then
    for f in rtl/*.sv; do
      module=$(basename "$f" .sv)
      [[ $module == *_pkg ]] && continue
      verilator --lint-only -Wall --timing -y rtl rtl/lint.vlt "${packages[@]}" "$f" --top-module "$module" > /dev/null
    done
    echo "lint: clean"
    continue
  fi
  extra=(); [[ $name == pixel || $name == top ]] && extra=("$root/model/refgpu.cpp" "$root"/libkvgpu/{kvgpu,effects,backend_model}.cpp "$root/libkvgpu/tests/scenes.cpp")
  mkdir -p "$build/$name"
  verilator --cc --exe --build -j 0 -O3 -Wall -y rtl -y tb rtl/lint.vlt tb/lint.vlt "${packages[@]}" "tb/tb_$name.sv" \
    --top-module "tb_$name" --Mdir "$build/$name" -CFLAGS "-O2 -std=c++17 -I$root -I$root/libkvgpu -I$root/spec/gen" \
    "$root/tb/tb_$name.cpp" "$root/model/gpu.cpp" "$root/model/kvmodel.cpp" ${extra[@]+"${extra[@]}"} > "$build-$name.log" 2>&1 ||
    { grep -A5 -E '%|error' "$build-$name.log" >&2; exit 1; }
  "$build/$name/Vtb_$name" ${options[@]+"${options[@]}"}
done
