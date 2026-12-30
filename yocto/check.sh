#!/usr/bin/env bash
# Checks the layer against the layers of PetaLinux 2024.1, without PetaLinux.
#
# usage: check.sh WORK [parse|build [RECIPE ...]]
#   WORK   gets the layers and the build
#   parse  every recipe is understood and all its tasks can be ordered (minutes)
#   build  also compiles driver and self test for the KV260, from the compiler
#          up when no prebuilt parts are offered (hours, 50 GB). With names it
#          builds only those recipes.
set -euo pipefail
repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
work=$1 what=${2:-parse}
mkdir -p "$work"; cd "$work"
layer() { [[ -d ${1##*/} ]] || git clone -q --depth 1 -b "$2" "https://github.com/$1"; }
layer yoctoproject/poky langdale
layer Xilinx/meta-xilinx rel-v2024.1
layer Xilinx/meta-kria rel-v2024.1

# The security updates of tar in Ubuntu 22.04 call openat2(), which the pseudo of
# this Yocto release does not know: do_package then ends with "Cannot mkdir: Bad
# address". The tar that Ubuntu 22.04 came with does not call it. It stays inside
# the work directory, the system keeps its own. For parse as well, because the
# first run of bitbake links the programs that all later runs use.
if grep -q '^VERSION_ID="22.04"' /etc/os-release; then
  if [[ ! -x tar/bin/tar ]]; then
    apt-get download -qq tar=1.34+dfsg-1build3
    dpkg -x tar_1.34+dfsg-1build3_*.deb tar
  fi
  export PATH="$work/tar/bin:$PATH"
fi

# Recipes that wait for a file get an empty one.
mkdir -p made board/conf
: > made/kvgpu.bit.bin
tar -cJf made/kvgpu-oyun.tar.xz -T /dev/null
cat > board/conf/bblayers.conf <<EOF
POKY_BBLAYERS_CONF_VERSION = "2"
BBPATH = "\${TOPDIR}"
BBFILES ?= ""
BBLAYERS = "$work/poky/meta $work/poky/meta-poky \\
  $work/meta-xilinx/meta-xilinx-core $work/meta-xilinx/meta-xilinx-bsp \\
  $work/meta-xilinx/meta-xilinx-standalone $work/meta-xilinx/meta-xilinx-vendor \\
  $work/meta-kria $repo/yocto/meta-kvgpu"
EOF
cat > board/conf/local.conf <<EOF
CONF_VERSION = "2"
MACHINE = "k26-smk-kv"
DISTRO = "poky"
DL_DIR = "$work/downloads"
SSTATE_DIR = "$work/sstate"
INHERIT += "rm_work"
PATCHRESOLVE = "noop"
CONNECTIVITY_CHECK_URIS = ""
KVGPU_BITSTREAM = "$work/made/kvgpu.bit.bin"
KVGPU_GAME_PACKAGE = "$work/made/kvgpu-oyun.tar.xz"
# What the distribution of PetaLinux sets.
XILINX_VER_MAIN = "2024.1"
XILINX_VER_UPDATE = "release"
BB_DANGLINGAPPENDS_WARNONLY = "1"
# Boot files that petalinux-build makes from the hardware description.
ASSUME_PROVIDED += "virtual/dtb virtual/fsbl virtual/pmu-firmware virtual/boot-bin"
EOF
if [[ $what == build ]]; then
  # The public server for equivalent hashes does not answer everywhere, and
  # bitbake then waits for it without end. The mirror alone gives fewer hits.
  cat >> board/conf/local.conf <<'EOF'
BB_SIGNATURE_HANDLER = "OEBasicHash"
BB_HASHSERVE = ""
SSTATE_MIRRORS = "file://.* http://sstate.yoctoproject.org/all/PATH;downloadfilename=PATH"
EOF
fi
set +eu
# shellcheck disable=SC1091
source poky/oe-init-build-env "$work/board" > /dev/null
set -eu

made=$(bitbake -e packagegroup-kvgpu | sed -n 's/^RDEPENDS:packagegroup-kvgpu="\(.*\)"/\1/p')
echo "The package group installs: $made"
for package in kvgpu-mod kvgpu-selftest kvgpu kvgpu-game; do
  [[ " $made " == *" $package "* ]] || { echo "$package is missing" >&2; exit 1; }
done
bitbake -n --quiet kvgpu-mod kvgpu-tools kvgpu kvgpu-game packagegroup-kvgpu
echo "All recipes parsed, all tasks ordered."
[[ $what == build ]] || exit 0
shift 2
if [[ $# -gt 0 ]]; then
  bitbake "$@"
  exit
fi
bitbake kvgpu-mod kvgpu-tools
find tmp/deploy/ipk tmp/deploy/rpm -name 'kvgpu-selftest*' -o -name 'kernel-module-kvgpu*' 2>/dev/null
