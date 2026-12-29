#!/bin/sh
# Run the game on the board, drawn by the GPU in the FPGA.
#
# usage: kvgpu-oyun --game DIR [--out DIR] [--bench MAP] [--frames N] [--no-screen]
#   --game       your own copy of the game; nothing in it is changed
#   --out        directory for report and log (default: rapor)
#   --bench      play nothing, measure this map, for example maps/main/A.map
#   --frames     measured pictures with --bench (default: 900)
#   --no-screen  draw without a monitor
#
# Keyboard and mouse come from /dev/input, so this wants root or the group
# "input". Settings and saves go to ~/.local/share/kvgpu-oyun. Runs with busybox sh.
set -u
here=$(cd "$(dirname "$(readlink -f "$0")")" && pwd)
game='' out=rapor bench='' frames=900
while [ $# -gt 0 ]; do
  case $1 in
    --game) game=$2; shift 2 ;;
    --out) out=$2; shift 2 ;;
    --bench) bench=$2; shift 2 ;;
    --frames) frames=$2; shift 2 ;;
    --no-screen) export KVGPU_SCREEN=0; shift ;;
    -h|--help) sed -n '2,13p' "$0"; exit 0 ;;
    *) echo "Unknown option: $1" >&2; exit 2 ;;
  esac
done
[ -n "$game" ] || { echo "Which game? Use --game DIR." >&2; exit 1; }
[ -f "$game/config/main_init.cfg" ] || { echo "No game found: $game/config/main_init.cfg is missing." >&2; exit 1; }
: "${KVGPU_DEVICE:=drm}"
if [ "$KVGPU_DEVICE" = drm ] && ! ls /dev/dri/renderD* > /dev/null 2>&1; then
  echo "No GPU. Load it first: sudo xmutil unloadapp; sudo xmutil loadapp kvgpu" >&2; exit 1
fi
game=$(cd "$game" && pwd)
mkdir -p "$out" && out=$(cd "$out" && pwd) || exit 1
export KVGPU_DEVICE LC_ALL=C.UTF-8 LD_LIBRARY_PATH="$here/lib" SDL_VIDEODRIVER="${SDL_VIDEODRIVER:-evdev}"
# Without a sound card the game would refuse to start.
[ -n "${ALSOFT_DRIVERS:-}" ] || [ -e /dev/snd/controlC0 ] || export ALSOFT_DRIVERS=null
export HOME="$HOME/.local/share/kvgpu-oyun" KVGPU_REPORT="$out/oyun.json"
mkdir -p "$HOME"
cd "$game" || exit 1
if [ -n "$bench" ]; then
  "$here/bin/kvgpu-game" -cwd --bench "$bench" --frames "$frames" --csv "$out/kareler.csv" > "$out/oyun.txt" 2>&1
else
  "$here/bin/kvgpu-game" -cwd > "$out/oyun.txt" 2>&1
fi
code=$?
log=$(find "$HOME" -name hpl.log | head -n 1)
[ -n "$log" ] && cp "$log" "$out/oyun.log"
[ $code -eq 0 ] || echo "Exit code $code. Last lines of the log:" >&2
[ $code -eq 0 ] || tail -n 5 "$out/oyun.txt" >&2
echo "Report: $out"
exit $code
