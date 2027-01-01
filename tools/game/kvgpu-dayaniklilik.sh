#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Load every map, then keep the game running for a long time and record heat
# and memory.
#
# usage: kvgpu-dayaniklilik --game DIR [--program NAME] [--out DIR] [--minutes N] [--frames N] [--maps "A.map B.map"]
#   --game     your own copy of the game; nothing in it is changed
#   --program  amnesia-the-dark-descent or amnesia-a-machine-for-pigs (default: seen
#              from the game directory)
#   --out      directory for the results (default: dayaniklilik)
#   --minutes  length of the long run (default: 30, 0: only load the maps)
#   --frames   pictures per map (default: 120)
#   --maps     maps below the game directory, separated by spaces (default: all
#              story maps)
#
# Step 1 loads the maps one after the other in one program. After a crash it
# names the map and goes on with the next one. Step 2 goes through all maps that
# loaded, again and again, until the time is over. sicaklik.csv gets a line
# every five seconds. Runs with busybox sh.
set -u
here=$(cd "$(dirname "$(readlink -f "$0")")" && pwd)
game='' program='' out=dayaniklilik minutes=30 frames=120 maps=''
while [ $# -gt 0 ]; do
  case $1 in
    --game) game=$2; shift 2 ;;
    --program) program=$2; shift 2 ;;
    --out) out=$2; shift 2 ;;
    --minutes) minutes=$2; shift 2 ;;
    --frames) frames=$2; shift 2 ;;
    --maps) maps=$2; shift 2 ;;
    -h|--help) sed -n '3,/^set /s/^# \{0,1\}//p' "$0"; exit 0 ;;
    *) echo "Unknown option: $1" >&2; exit 2 ;;
  esac
done
[ -f "$game/config/main_init.cfg" ] || { echo "No game found: use --game DIR." >&2; exit 1; }
# shellcheck disable=SC1091
. "$here/which_game.sh"
mkdir -p "$out" && out=$(cd "$out" && pwd) || exit 1
case $out in *" "*) echo "The --out path must not contain spaces: $out" >&2; exit 2 ;; esac
if [ -z "$maps" ]; then
  dir=maps; [ -d "$game/maps/main" ] && dir=maps/main
  maps=$(cd "$game" && find "$dir" -name '*.map' | sort | tr '\n' ' ')
fi
[ -n "$maps" ] || { echo "No .map file found below $game/maps." >&2; exit 1; }
total=$(echo "$maps" | wc -w)
result=$out/sonuc.txt
: > "$result"
say() { echo "$*" | tee -a "$result"; }

# Every sensor that the kernel knows, in thousandths of a degree.
sensors=''
for f in /sys/class/hwmon/hwmon*/temp*_input /sys/bus/iio/devices/iio:device*/in_temp*_raw /sys/class/thermal/thermal_zone*/temp; do
  [ -r "$f" ] && sensors="$sensors $f"
done
degrees() { # file
  case $1 in
    *_raw) # millidegrees = (raw + offset) * scale
      raw=$(cat "$1"); offset=$(cat "${1%_raw}_offset" 2>/dev/null || echo 0); scale=$(cat "${1%_raw}_scale" 2>/dev/null || echo 1)
      awk "BEGIN { printf \"%.0f\", ($raw + $offset) * $scale }" ;;
    *) cat "$1" ;;
  esac
}
watch_heat() { # process
  {
    printf 'seconds,cpu_mhz,free_mb,game_mb'
    for f in $sensors; do printf ',%s' "$(echo "$f" | sed 's,^/sys/,,; s,/,:,g')"; done
    echo
    start=$(date +%s)
    while kill -0 "$1" 2>/dev/null; do
      mhz=$(cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq 2>/dev/null || echo 0)
      free=$(sed -n 's/^MemAvailable: *\([0-9]*\).*/\1/p' /proc/meminfo)
      game_kb=$(for p in $(pidof "$program" 2>/dev/null); do sed -n 's/^VmRSS:[^0-9]*\([0-9]*\).*/\1/p' "/proc/$p/status" 2>/dev/null; done | head -n 1)
      printf '%s,%s,%s,%s' $(($(date +%s) - start)) $((mhz / 1000)) $((free / 1024)) $((${game_kb:-0} / 1024))
      for f in $sensors; do printf ',%s' "$(degrees "$f" 2>/dev/null)"; done
      echo
      sleep 5
    done
  } > "$out/sicaklik.csv"
}
watch_heat $$ & watcher=$!
trap 'kill $watcher 2>/dev/null' EXIT

run() { # name, comma separated maps, further options
  name=$1 list=$2; shift 2
  "$here/kvgpu-oyun.sh" --game "$game" --program "$program" --out "$out/$name" --bench "$list" --frames "$frames" "$@" > "$out/$name.txt" 2>&1
}

say "Step 1: $total maps"
good='' bad=0 round=0
while [ -n "$(echo "$maps" | tr -d ' ')" ]; do
  round=$((round + 1))
  run "yukleme$round" "$(echo "$maps" | sed 's/^ *//; s/ *$//; s/  */,/g')"
  code=$?
  finished=$(grep -c '^bench: map=' "$out/yukleme$round/oyun.txt" 2>/dev/null)
  rest='' i=0
  for map in $maps; do
    i=$((i + 1))
    if [ $i -le "${finished:-0}" ]; then good="$good $map"
    elif [ $i -eq $((${finished:-0} + 1)) ] && [ $code -ne 0 ]; then
      say "FAILED: $map, exit code $code, see yukleme$round"; bad=$((bad + 1))
    else rest="$rest $map"
    fi
  done
  [ $code -eq 0 ] && rest=''
  maps=$rest
done
say "Loaded $((total - bad)) of $total maps."
sed -n 's/^bench: map=\([^ ]*\).* load_ms=\([0-9]*\) memory_mb=\([0-9]*\).*/  \1: \2 ms, \3 MB/p' "$out"/yukleme*/oyun.txt >> "$result"

if [ "$minutes" -gt 0 ] && [ -n "$good" ]; then
  say "Step 2: $minutes minutes"
  run uzun "$(echo "$good" | sed 's/^ *//; s/  */,/g')" --seconds $((minutes * 60))
  code=$?
  loads=$(grep -c '^bench: map=' "$out/uzun/oyun.txt" 2>/dev/null)
  [ $code -eq 0 ] || bad=$((bad + 1))
  say "Long run: exit code $code after ${loads:-0} map loads."
  say "Memory of the game at the first and the last map: $(sed -n 's/.* memory_mb=\([0-9]*\).*/\1/p' "$out/uzun/oyun.txt" | sed -n '1p;$p' | tr '\n' ' ')MB"
fi
errors=$(cat "$out"/*/oyun.log 2>/dev/null | grep -c '^ERROR.*kvgpu')
say "GPU errors in the logs: $errors"
[ "$bad" -eq 0 ] && [ "$errors" -eq 0 ] && { say "PASSED"; exit 0; }
say "FAILED"; exit 1
