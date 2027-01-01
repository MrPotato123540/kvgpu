#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Measure the CPU cost of a frame with graphics switched off.
#
# usage: run_bench.sh [--game DIR] [--program NAME] [--out DIR] [--frames N] [--maps "A.map B.map"]
#   --game    game directory (default: the packaged test scenes)
#   --program  amnesia-the-dark-descent or amnesia-a-machine-for-pigs (default: seen
#             from the game directory)
#   --out     result directory (default: rapor)
#   --frames  measured frames per map (default: 900)
#   --maps    map paths below the game directory, separated by spaces
#             (default: up to four maps spread over the game's own list)
#
# Runs with busybox sh. Only DIR given with --out is written to; the game's own
# settings and saves are not touched.
set -u
here=$(cd "$(dirname "$0")" && pwd)
game=$here/testgame program='' out=rapor frames=900 maps=
while [ $# -gt 0 ]; do
  case $1 in
    --game) game=$2; shift 2 ;;
    --program) program=$2; shift 2 ;;
    --out) out=$2; shift 2 ;;
    --frames) frames=$2; shift 2 ;;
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
case $out in *" "*) echo "The --out path must not contain spaces: $out" >&2; exit 2 ;; esac

if [ -z "$maps" ]; then
  # Four maps spread evenly over the sorted list of story maps.
  dir=maps; [ -d "$game/maps/main" ] && dir=maps/main
  all=$(cd "$game" && find "$dir" -name '*.map' | sort)
  count=$(echo "$all" | grep -c .)
  i=0
  for map in $all; do
    # With six maps or fewer take all, otherwise numbers 0, n/4, n/2 and 3n/4.
    if [ "$count" -le 6 ] || [ "$i" -eq 0 ] || [ "$i" -eq $((count / 4)) ] ||
       [ "$i" -eq $((count / 2)) ] || [ "$i" -eq $((count * 3 / 4)) ]; then
      maps="$maps $map"
    fi
    i=$((i + 1))
  done
fi
[ -n "$maps" ] || { echo "No .map file found below $game/maps." >&2; exit 1; }

{
  echo "date: $(date -u +%Y-%m-%dT%H:%M:%SZ)"
  echo "kernel: $(uname -srm)"
  echo "cpus: $(grep -c ^processor /proc/cpuinfo)"
  echo "cpu_part: $(sed -n 's/^CPU part[^:]*: //p' /proc/cpuinfo | sort -u | tr '\n' ' ')"
  for f in /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor /sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq \
           /sys/devices/system/cpu/cpu0/cpufreq/scaling_max_freq; do
    [ -r "$f" ] && echo "$(basename "$f"): $(cat "$f")"
  done
  echo "memory_kb: $(sed -n 's/^MemTotal: *\([0-9]*\).*/\1/p' /proc/meminfo)"
  echo "build: $(cat "$here/BUILD" 2>/dev/null)"
} > "$out/system.txt"

# The packaged loader and libraries keep the program independent of the image.
export HOME="$out/home" ALSOFT_DRIVERS=null SDL_VIDEODRIVER=dummy LC_ALL=C
export LD_LIBRARY_PATH="$here/lib"
mkdir -p "$HOME"
cd "$game" || exit 1
failed=0
: > "$out/summary.txt"
for map in $maps; do
  name=$(basename "$map" .map)
  echo "== $map"
  if "$here/bin/$program" -cwd --bench "$map" --frames "$frames" --csv "$out/$name.csv" > "$out/$name.txt" 2>&1; then
    tail -n 13 "$out/$name.txt" | tee -a "$out/summary.txt"
  else
    echo "FAILED: $map (see $name.txt and $name.log)" | tee -a "$out/summary.txt"
    failed=1
  fi
  log=$(find "$HOME" -name hpl.log | head -n 1)
  [ -n "$log" ] && cp "$log" "$out/$name.log"
done
rm -rf "$HOME"
echo "Results: $out"
exit $failed
