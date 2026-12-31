#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Build and run every unit test of the engine in a configured build directory.
#
# usage: run_engine_tests.sh BUILD_DIR
set -uo pipefail
build=$1
mapfile -t tests < <(ninja -C "$build" -t targets all | sed -n 's/^\([A-Za-z0-9]*Test\)\.bin[^/:]*: .*/\1/p' | sort -u |
  grep -vx SimpleTest) # an audio player demo, not a test
[[ ${#tests[@]} -gt 0 ]] || { echo "no test targets in $build" >&2; exit 2; }
failed=()
ninja -C "$build" -k 0 "${tests[@]}" > "$build.tests.log" 2>&1
for t in "${tests[@]}"; do
  exe=$(find "$build" -maxdepth 3 -name "$t.bin*" -type f | head -1)
  if [[ -z $exe ]]; then echo "NOT BUILT $t"; failed+=("$t"); continue; fi
  if out=$(cd "$build" && timeout 120 "$exe" 2>&1); then echo "ok        $t"
  else echo "FAILED    $t"; tail -5 <<< "$out"; failed+=("$t"); fi
done
echo "${#tests[@]} tests, ${#failed[@]} failed"
[[ ${#failed[@]} -eq 0 ]]
