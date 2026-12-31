#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Print the tool versions and prove that both compilers produce working code.
set -euo pipefail
verilator --version
yosys -V
sv2v --version
gcc --version | head -1
aarch64-linux-gnu-gcc --version | head -1
qemu-aarch64-static --version | head -1
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
cat > "$t/a.cpp" <<'C'
#include <cstdio>
#include <gnu/libc-version.h>
#include <string>
int main() { std::string s = gnu_get_libc_version(); std::printf("%s-bit program runs, glibc %s\n", sizeof(void*) == 8 ? "64" : "32", s.c_str()); }
C
g++ -O2 "$t/a.cpp" -o "$t/x64" && "$t/x64"
sysroot=${KVGPU_ARM64_SYSROOT:-/opt/sysroot-arm64}
aarch64-linux-gnu-g++ -O2 --sysroot="$sysroot" "$t/a.cpp" -o "$t/arm64"
qemu-aarch64-static -L "$sysroot" "$t/arm64"
printf 'module m(input logic [1:0] a, output logic y); always_comb y = ^a; endmodule\n' > "$t/m.sv"
verilator --lint-only -Wall "$t/m.sv"
sv2v "$t/m.sv" > "$t/m.v"
yosys -q -p "read_verilog $t/m.v; synth -top m"
python3 -c 'import numpy, yaml; print("numpy", numpy.__version__)'
ls /usr/lib/x86_64-linux-gnu/dri/swrast_dri.so >/dev/null && echo "llvmpipe driver present"
echo "environment OK"
