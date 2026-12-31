#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# One-command development environment, no root needed.
#
# Needs a Debian or Ubuntu host with apt, dpkg-deb, tar and unprivileged user
# namespaces. Everything goes into KVGPU_DEV_ROOT and can be deleted as a
# directory. Without user namespaces, use the Dockerfile instead.
#
# usage: setup.sh [--with-shaderc]
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
root=${KVGPU_DEV_ROOT:-$HOME/.local/share/kvgpu-dev}
# shellcheck disable=SC1091
. /etc/os-release
case ${KVGPU_DEV_DISTRO:-$ID} in
  debian) distro=debian suite=${KVGPU_DEV_SUITE:-bookworm} ;;
  # Ubuntu 22.04 has glibc 2.35, older than the 2.36 of the board image.
  ubuntu) distro=ubuntu suite=${KVGPU_DEV_SUITE:-jammy} ;;
  *) echo "Debian or Ubuntu host needed (or use the Dockerfile)." >&2; exit 1 ;;
esac
if [[ ! -e $root/.packages ]]; then
  "$here/mkrootfs.sh" "$distro" "$suite" amd64 "$here/packages-host.txt" "$root"
fi
if [[ ! -e $root/opt/sysroot-arm64/.packages ]]; then
  "$here/mkrootfs.sh" "$distro" "$suite" arm64 "$here/packages-arm64.txt" "$root/opt/sysroot-arm64"
fi
tools=()
[[ -x $root/opt/kvgpu/bin/sv2v ]] || tools+=(sv2v)
[[ -x $root/opt/kvgpu/bin/verilator ]] || tools+=(verilator)
[[ -x $root/opt/kvgpu/bin/yosys ]] || tools+=(yosys)
if [[ ${1:-} == --with-shaderc ]]; then
  [[ -e $root/opt/shaderc-x64 ]] || tools+=(shaderc-x64)
  [[ -e $root/opt/shaderc-arm64 ]] || tools+=(shaderc-arm64)
fi
if [[ ${#tools[@]} -gt 0 ]]; then
  "$here/run.sh" tools/dev/install_tools.sh /opt/kvgpu "${tools[@]}"
fi
"$here/run.sh" tools/dev/check_env.sh
