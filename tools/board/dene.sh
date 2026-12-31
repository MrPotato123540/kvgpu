#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Try the driver on this kernel without the FPGA: it makes a device in memory,
# and two programs use it. usage: sudo sh dene.sh [REPORT]
#
# If the board hangs here, switch it off and on: nothing loads by itself.
set -u
report=${1:-kvgpu-deneme.txt}
tests=/opt/kvgpu/test
[ "$(id -u)" -eq 0 ] || { echo "Run it with sudo." >&2; exit 1; }
[ -x "$tests/kvgpu_test" ] || { echo "Run kur.sh first." >&2; exit 1; }
[ ! -e /sys/module/kvgpu ] || { echo "The driver is in use: sudo xmutil unloadapp; sudo rmmod kvgpu" >&2; exit 1; }
{ uname -a; cat /proc/version /proc/cmdline; grep Cma /proc/meminfo; modinfo kvgpu; } > "$report" 2>&1
before=$(dmesg | wc -l)
sync
echo "The test also makes jobs fail on purpose, so the kernel prints a few errors."
bad=0
if modprobe kvgpu fake=1 >> "$report" 2>&1; then
  for program in drm_test kvgpu_test; do
    echo "== $program" >> "$report"; sync
    "$tests/$program" >> "$report" 2>&1 || { echo "$program: FAILED"; bad=1; }
  done
  rmmod kvgpu >> "$report" 2>&1 || { echo "rmmod: FAILED"; bad=1; }
else
  echo "modprobe: FAILED"; bad=1
fi
dmesg | tail -n "+$((before + 1))" > /tmp/kvgpu-dmesg
{ echo "== kernel log"; cat /tmp/kvgpu-dmesg; } >> "$report"
if grep -E 'BUG:|WARNING:|Oops|Unable to handle|Unknown symbol' /tmp/kvgpu-dmesg; then bad=1; fi
rm -f /tmp/kvgpu-dmesg; sync
[ $bad -eq 0 ] && echo "DRIVER TEST PASSED" || echo "DRIVER TEST FAILED"
echo "Report: $report"
exit $bad
