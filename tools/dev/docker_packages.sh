#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Image layer: host packages through apt, ARM64 libraries into /opt/sysroot-arm64.
#
# usage: docker_packages.sh [DEBIAN_SNAPSHOT]
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
snapshot=${1:-}
# shellcheck disable=SC1091
. /etc/os-release
if [[ -s /run/ca.crt ]]; then
  echo 'Acquire::https::CAInfo "/run/ca.crt";' > /etc/apt/apt.conf.d/90ca
  # The base image has no TLS bundle yet, and its default mirrors are plain HTTP.
  sed -i 's|http://|https://|g' /etc/apt/sources.list /etc/apt/sources.list.d/* 2>/dev/null || true
fi
if [[ $ID == debian && -n $snapshot ]]; then
  base=http://snapshot.debian.org/archive
  export KVGPU_DEBIAN_MIRROR=$base/debian/$snapshot KVGPU_DEBIAN_SECURITY_MIRROR=$base/debian-security/$snapshot
  echo 'Acquire::Check-Valid-Until "false";' > /etc/apt/apt.conf.d/91snapshot
  echo 'Acquire::Retries "5";' >> /etc/apt/apt.conf.d/91snapshot
  rm -f /etc/apt/sources.list.d/*
  key=/usr/share/keyrings/debian-archive-keyring.gpg
  { echo "deb [signed-by=$key] $KVGPU_DEBIAN_MIRROR bookworm main"
    echo "deb [signed-by=$key] $KVGPU_DEBIAN_MIRROR bookworm-updates main"
    echo "deb [signed-by=$key] $KVGPU_DEBIAN_SECURITY_MIRROR bookworm-security main"; } > /etc/apt/sources.list
elif [[ $ID == debian ]]; then
  export KVGPU_DEBIAN_MIRROR=http://deb.debian.org/debian KVGPU_DEBIAN_SECURITY_MIRROR=http://deb.debian.org/debian-security
fi
mapfile -t packages < <(sed 's/#.*//; s/[[:space:]]//g; /^$/d' "$here/packages-host.txt")
apt-get update -qq
apt-get install -qq -y --no-install-recommends "${packages[@]}" > /dev/null
"$here/mkrootfs.sh" "$ID" "$VERSION_CODENAME" arm64 "$here/packages-arm64.txt" /opt/sysroot-arm64
rm -rf /var/lib/apt/lists/* /etc/apt/apt.conf.d/90ca
