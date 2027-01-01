#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Run the game on the board, drawn by the GPU in the FPGA.
#
# usage: kvgpu-oyun --game DIR [--program NAME] [--out DIR] [--bench MAP[,MAP...]] [--frames N]
#                   [--seconds N] [--no-screen] [--count]
#   --game       your own copy of the game; nothing in it is changed
#   --program    amnesia-the-dark-descent or amnesia-a-machine-for-pigs (default:
#                seen from the game directory)
#   --out        directory for measurements and log (default: rapor)
#   --bench      play nothing, measure these maps, for example maps/main/ch01/A.map
#   --frames     measured pictures per map with --bench (default: 900)
#   --seconds    with --bench: start the list of maps again until this time is over
#   --no-screen  draw without a monitor, not held back by its picture rate
#   --count      also count triangles, pixels and textures (oyun.json); waits for
#                the GPU after every step, so the game runs slower
#
# Keyboard and mouse come from /dev/input, so this wants root or the group
# "input". Settings and saves go to ~/.local/share/kvgpu-oyun. Runs with busybox sh.
set -u
here=$(cd "$(dirname "$(readlink -f "$0")")" && pwd)
game='' program='' out=rapor bench='' frames=900 seconds=0 count=0
while [ $# -gt 0 ]; do
  case $1 in
    --game) game=$2; shift 2 ;;
    --program) program=$2; shift 2 ;;
    --out) out=$2; shift 2 ;;
    --bench) bench=$2; shift 2 ;;
    --frames) frames=$2; shift 2 ;;
    --seconds) seconds=$2; shift 2 ;;
    --no-screen) export KVGPU_SCREEN=0; shift ;;
    --count) count=1; shift ;;
    -h|--help) sed -n '3,/^set /s/^# \{0,1\}//p' "$0"; exit 0 ;;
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
# shellcheck disable=SC1091
. "$here/which_game.sh"
mkdir -p "$out" && out=$(cd "$out" && pwd) || exit 1
case $out in *" "*) echo "The --out path must not contain spaces: $out" >&2; exit 2 ;; esac
export KVGPU_DEVICE LC_ALL=C LD_LIBRARY_PATH="$here/lib" SDL_VIDEODRIVER="${SDL_VIDEODRIVER:-evdev}"
# PetaLinux has no settings for the sound library. The game refuses to start
# without sound, so without a sound card it plays into nothing.
[ -f /usr/share/alsa/alsa.conf ] || [ ! -d "$here/alsa" ] || export ALSA_CONFIG_DIR="$here/alsa"
[ -n "${ALSOFT_DRIVERS:-}" ] || [ -e /dev/snd/controlC0 ] || export ALSOFT_DRIVERS=null
export HOME="$HOME/.local/share/kvgpu-oyun"
[ $count -eq 0 ] || export KVGPU_REPORT="$out/oyun.json"
mkdir -p "$HOME"
cd "$game" || exit 1
play() {
  if [ -n "$bench" ]; then
    "$here/bin/$program" -cwd --bench "$bench" --frames "$frames" --seconds "$seconds" --csv "$out/kareler.csv" > "$out/oyun.txt" 2>&1
  else
    KVGPU_STATS_CSV="$out/kareler.csv" "$here/bin/$program" -cwd > "$out/oyun.txt" 2>&1
  fi
  code=$?
  log=$(find "$HOME" -name hpl.log | head -n 1)
  [ -n "$log" ] && cp "$log" "$out/oyun.log"
}
play
if [ $code -ne 0 ] && [ -z "${ALSOFT_DRIVERS:-}" ] && grep -q "Check your OpenAL installation" "$out/oyun.log" 2>/dev/null; then
  echo "The sound card does not work (see ses.txt). Starting without sound."
  mv "$out/oyun.txt" "$out/ses.txt"
  export ALSOFT_DRIVERS=null
  play
fi
[ $code -eq 0 ] || echo "Exit code $code. Last lines of the output:" >&2
[ $code -eq 0 ] || tail -n 5 "$out/oyun.txt" >&2
echo "Report: $out"
exit $code
