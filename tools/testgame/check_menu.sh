#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Walk the main menu, once with the keyboard and once with the mouse, and leave
# through "Exit". The mouse first runs far past the corner of the screen.
#
# usage: check_menu.sh GAME_PROGRAM TESTGAME_DIR script|evdev
#   script  the engine puts the input into SDL's queue (menu_keys.txt, menu_mouse*.txt)
#   evdev   the input comes from a virtual kernel keyboard and mouse; needs
#           /dev/uinput, /dev/input and an SDL with the evdev driver
set -uo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
game=$(realpath "$1") root=$(realpath "$2") mode=$3
cd "$root" || exit 2
export ALSOFT_DRIVERS=null

walk() { # INPUT FOCUS: play the input file, expect this order of selected items
  local input=$here/$1 want=$2 home code=0 got log player=
  home=$(mktemp -d)
  export HOME=$home KVGPU_INPUT_SCRIPT=$input SDL_VIDEODRIVER=dummy
  if [[ $mode == evdev ]]; then
    unset SDL_VIDEODRIVER # the program must choose evdev itself
    export KVGPU_INPUT_SCRIPT=/dev/null # only turns the focus log on
    python3 "$here/uinput_keys.py" "$input" "$home" "GUI focus: 'New Player'" & player=$!
    sleep 2 # let the kernel devices appear before SDL looks for them
  fi
  timeout -k 5 60 "$game" -cwd > "$home/out.txt" 2>&1 || code=$?
  [[ -z $player ]] || wait "$player" || code=99
  log=$(find "$home" -name hpl.log | head -1)
  got=$(sed -n "s/^GUI focus: '\(.*\)'$/\1/p" "$log" | grep -v '^$' | uniq | tr '\n' ',')
  echo "$1: video driver $(sed -n "s/.*video driver '\([^']*\)'.*/\1/p" "$log" | head -1), focus $got exit code $code"
  if [[ $code -ne 0 || $got != *"$want"* ]]; then
    echo "FAILED: expected exit code 0 and focus sequence $want" >&2; tail -20 "$log"; exit 1
  fi
  rm -rf "$home"
}
second="Custom Map" mouse=menu_mouse.txt
# The menu of A Machine for Pigs has no custom maps: "Options" comes second, "Exit" is one line higher.
[[ $game != *machine-for-pigs ]] || { second=Options; mouse=menu_mouse_pigs.txt; }
walk menu_keys.txt "Start Game,$second,Start Game,Exit,Yes,"
walk $mouse "Start Game,Exit,Yes,"
