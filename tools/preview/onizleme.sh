#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Run the game in a window, drawn by the exact software model of the GPU.
#
# usage: onizleme.sh [--game DIR] [--program NAME] [--out DIR] [--tour FRAMES] [--maps "A.map B.map"]
#   --game  game directory (default: the packaged test scenes)
#   --program  amnesia-the-dark-descent or amnesia-a-machine-for-pigs (default: seen
#           from the game directory)
#   --out   directory for the report (default: rapor)
#   --tour  do not wait for a player: show up to four maps, FRAMES pictures each
#   --maps  maps of the tour, below the game directory
#
# Only the --out directory is written to: own settings, no access to your saves.
set -u
here=$(cd "$(dirname "$0")" && pwd)
game=$here/testgame program='' out=rapor tour=0 maps=
while [ $# -gt 0 ]; do
  case $1 in
    --game) game=$2; shift 2 ;;
    --program) program=$2; shift 2 ;;
    --out) out=$2; shift 2 ;;
    --tour) tour=$2; shift 2 ;;
    --maps) maps=$2; shift 2 ;;
    -h|--help) sed -n '3,/^set /s/^# \{0,1\}//p' "$0"; exit 0 ;;
    *) echo "Unknown option: $1" >&2; exit 2 ;;
  esac
done
[ -f "$game/config/main_init.cfg" ] || { echo "No game found: $game/config/main_init.cfg is missing." >&2; exit 1; }
game=$(cd "$game" && pwd)
# shellcheck disable=SC1091
. "$here/which_game.sh"
mkdir -p "$out" && out=$(cd "$out" && pwd) || exit 1

export LD_LIBRARY_PATH="$here/lib" KVGPU_DEVICE=model LC_ALL=C
# Without a sound card the game would refuse to start.
if [ -z "${ALSOFT_DRIVERS:-}" ] && [ ! -S "${XDG_RUNTIME_DIR:-/run/user/$(id -u)}/pulse/native" ] && [ ! -e /dev/snd/controlC0 ]; then
  export ALSOFT_DRIVERS=null
fi
# Window and sound servers are found through the real home directory.
export XAUTHORITY="${XAUTHORITY:-$HOME/.Xauthority}" PULSE_COOKIE="${PULSE_COOKIE:-$HOME/.config/pulse/cookie}"
export HOME="$out/home/$program"
mkdir -p "$HOME"
cd "$game" || exit 1

run() { # NAME ARGUMENTS...: writes NAME.json and NAME.log
  name=$1; shift
  KVGPU_REPORT="$out/$name.json" "$here/bin/$program" -cwd "$@" > "$out/$name.txt" 2>&1
  code=$?
  # The log names game files, so it stays apart from the report.
  mkdir -p "$out/gunluk"
  log=$(find "$HOME" -name hpl.log | head -n 1)
  [ -n "$log" ] && cp "$log" "$out/gunluk/$name.log"
  mv "$out/$name.txt" "$out/gunluk/$name.txt"
  [ $code -eq 0 ] || echo "Exit code $code, see $out/gunluk/$name.log" >&2
  return $code
}

if [ "$tour" -eq 0 ]; then
  run oyun
  code=$?
else
  if [ -z "$maps" ]; then
    dir=maps; [ -d "$game/maps/main" ] && dir=maps/main
    all=$(find "$dir" -name '*.map' | sort)
    count=$(echo "$all" | grep -c .)
    i=0
    for map in $all; do
      if [ "$count" -le 7 ] || [ "$i" -eq 0 ] || [ "$i" -eq $((count / 4)) ] ||
         [ "$i" -eq $((count / 2)) ] || [ "$i" -eq $((count * 3 / 4)) ]; then
        maps="$maps $map"
      fi
      i=$((i + 1))
    done
  fi
  code=0 n=0
  for map in $maps; do
    n=$((n + 1))
    echo "Map $n: $map"
    run "tur$n" --bench "$map" --frames "$tour" --warmup 0 || code=1
  done
fi
echo "Report: $out (*.json)"
exit $code
