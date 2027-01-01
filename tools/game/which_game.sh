# SPDX-License-Identifier: Apache-2.0
# Read by the start scripts: sets "program" to the program for the folder "game",
# unless --program already named one. Runs with busybox sh.
# shellcheck shell=sh disable=SC2154,SC2012
if [ -z "$program" ]; then
  program=amnesia-the-dark-descent
  if { basename "$game"; ls "$game"; cat "$game/config/main_init.cfg"; } | grep -qi 'aamfp\|pigs'; then
    program=amnesia-a-machine-for-pigs
  fi
fi
[ -x "$here/bin/$program" ] || { echo "Unknown program: $program. There is: $(ls "$here/bin" | tr '\n' ' ')" >&2; exit 2; }
echo "Program: $program"
