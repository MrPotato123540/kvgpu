#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Replace only the programs in /opt/kvgpu: game, self test and their scripts.
# Driver and bitstream stay loaded, so this is enough after a change to the
# software. usage: sudo sh guncelle.sh
set -u
here=$(cd "$(dirname "$0")" && pwd)
root=${KVGPU_ROOT:-}
fail() { echo "NOT UPDATED: $*" >&2; exit 1; }
[ -n "$root" ] || [ "$(id -u)" -eq 0 ] || fail "run it with sudo"
[ -x "$root/opt/kvgpu/bin/kvgpu-selftest" ] || fail "nothing is installed yet, run kur.sh"
rm -rf "$root/opt/kvgpu.new"
if ! { mkdir "$root/opt/kvgpu.new" && cp -R "$here/kvgpu-oyun/." "$root/opt/kvgpu.new/" &&
  cp -R "$here/test" "$here/kaldir.sh" "$root/opt/kvgpu.new/" &&
  cp "$here/bin/kvgpu-selftest" "$root/opt/kvgpu.new/bin/"; }; then
  rm -rf "$root/opt/kvgpu.new"
  fail "copying failed, is the card full?"
fi
# An unpacking on Windows loses these.
chmod 755 "$root/opt/kvgpu.new" "$root/opt/kvgpu.new"/bin/* "$root/opt/kvgpu.new"/test/* "$root/opt/kvgpu.new"/*.sh
rm -rf "$root/opt/kvgpu"
mv "$root/opt/kvgpu.new" "$root/opt/kvgpu"
sync
echo "Updated. Build: $(cat "$root/opt/kvgpu/BUILD" 2> /dev/null)"
