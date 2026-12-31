#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Builds and runs the RTL test benches with Verilator.
#
# usage: tb/run.sh [lint|BENCH ...] [+count=N]     without names: all of them
#   KVGPU_TB_BUILD   build folder, default build/tb
#   KVGPU_PIPES=2    whole GPU (top, random, load) with two pixel pipelines
#   KVGPU_UNITS=2    and with two vertex units
set -euo pipefail
root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
build=${KVGPU_TB_BUILD:-$root/build/tb}
cd "$root"
export OBJCACHE=${OBJCACHE:-}
packages=(rtl/kvgpu_pkg.sv rtl/kv_fp_pkg.sv rtl/kv_types_pkg.sv rtl/kv_mini_pkg.sv)
names=(); options=()
for a in "$@"; do case $a in +*) options+=("$a") ;; *) names+=("$a") ;; esac; done
if [[ ${#names[@]} -eq 0 ]]; then
  # load measures speed only, it runs when it is named
  names=(lint); for f in tb/tb_*.cpp; do f=${f##*/tb_}; [[ $f == load.cpp ]] || names+=("${f%.cpp}"); done
fi
for name in "${names[@]}"; do
  if [[ $name == lint ]]; then
    for f in rtl/*.sv; do
      module=$(basename "$f" .sv)
      [[ $module == *_pkg ]] && continue
      verilator --lint-only -Wall --timing -y rtl rtl/lint.vlt "${packages[@]}" "$f" --top-module "$module" > /dev/null
    done
    verilator --lint-only -Wall --timing -y rtl rtl/lint.vlt "${packages[@]}" rtl/kvgpu_top.sv --top-module kvgpu_top -GPIPES=2 -GUNITS=2 > /dev/null
    echo "lint: clean"
    continue
  fi
  folder=$build/$name; parameters=()
  top=tb_$name; source=tb/tb_$name.sv; flags="-O2 -std=c++17 -I$root -I$root/libkvgpu -I$root/spec/gen"
  files=("$root/tb/tb_$name.cpp" "$root/model/gpu.cpp" "$root/model/kvmodel.cpp")
  scenes=("$root/model/refgpu.cpp" "$root"/libkvgpu/{kvgpu,effects,backend_model}.cpp "$root/libkvgpu/tests/scenes.cpp")
  case $name in
    pixel) files+=("${scenes[@]}") ;;
    top|random)
      top=kvgpu_top; source=rtl/kvgpu_top.sv; flags+=" -DKVGPU_WITH_VERILATOR"
      files+=("${scenes[@]}" "$root/tb/rtl_gpu.cpp") ;;
    load)
      top=kvgpu_top; source=rtl/kvgpu_top.sv; flags+=" -DKVGPU_WITH_VERILATOR"
      files+=("${scenes[@]:0:4}" "$root/tb/rtl_gpu.cpp") ;;
  esac
  if [[ $top == kvgpu_top ]]; then
    pipes=${KVGPU_PIPES:-1} units=${KVGPU_UNITS:-1}
    [[ $pipes$units == 11 ]] || folder+=$pipes$units
    parameters=("-GPIPES=$pipes" "-GUNITS=$units")
  fi
  mkdir -p "$folder"
  verilator --cc --exe --build -j 0 -O3 -Wall -y rtl -y tb rtl/lint.vlt "${packages[@]}" "$source" --top-module "$top" \
    ${parameters[@]+"${parameters[@]}"} --Mdir "$folder" -CFLAGS "$flags" "${files[@]}" > "$folder.log" 2>&1 ||
    { grep -A5 -E '%|error' "$folder.log" >&2; exit 1; }
  "$folder/V$top" ${options[@]+"${options[@]}"}
done
