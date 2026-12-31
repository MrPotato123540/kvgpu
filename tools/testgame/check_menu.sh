#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Walk the main menu with the keyboard only and leave through "Exit".
#
# usage: check_menu.sh GAME_PROGRAM TESTGAME_DIR script|evdev
#   script  key presses are put into SDL's queue by the engine (menu_keys.txt)
#   evdev   key presses come from a virtual kernel keyboard; needs /dev/uinput,
#           /dev/input and an SDL with the evdev driver
set -uo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
game=$(realpath "$1") root=$(realpath "$2") mode=$3
home=$(mktemp -d); trap 'rm -rf "$home"' EXIT
export HOME=$home ALSOFT_DRIVERS=null KVGPU_INPUT_SCRIPT=$here/menu_keys.txt SDL_VIDEODRIVER=dummy
if [[ $mode == evdev ]]; then
  unset SDL_VIDEODRIVER # the program must choose evdev itself
  export KVGPU_INPUT_SCRIPT=/dev/null # only turns the focus log on
  python3 "$here/uinput_keys.py" "$here/menu_keys.txt" "$home" "GUI focus: 'New Player'" & keys=$!
  sleep 2 # let the kernel device appear before SDL looks for keyboards
fi
cd "$root" || exit 2
timeout 60 "$game" -cwd > "$home/out.txt" 2>&1; code=$?
[[ $mode == evdev ]] && { wait "$keys" || code=99; }
log=$(find "$home" -name hpl.log | head -1)
want="Start Game,Custom Map,Start Game,Exit,Yes,"
got=$(sed -n "s/^GUI focus: '\(.*\)'$/\1/p" "$log" | grep -v '^$' | uniq | tr '\n' ',')
echo "video driver: $(sed -n "s/.*video driver '\([^']*\)'.*/\1/p" "$log" | head -1)"
echo "focus: $got"
echo "exit code: $code"
if [[ $code -ne 0 || $got != *"$want"* ]]; then
  echo "FAILED: expected exit code 0 and focus sequence $want" >&2; tail -20 "$log"; exit 1
fi
