#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Build a root filesystem tree from Debian/Ubuntu packages without root.
#
# Uses the host's apt only as a dependency solver and downloader, with a
# private state directory, then unpacks every package into DEST. Maintainer
# scripts do not run: the tree is for compiling, not for booting.
#
# usage: mkrootfs.sh DISTRO SUITE ARCH PACKAGE_LIST_FILE DEST
set -euo pipefail

distro=$1 suite=$2 arch=$3 list=$4 dest=$5
mkdir -p "$dest"; dest=$(cd "$dest" && pwd)
state=$(mktemp -d); trap 'rm -rf "$state"' EXIT
mkdir -p "$state"/{lists/partial,cache/archives/partial,etc/apt.conf.d,etc/preferences.d,etc/sources.list.d}
: > "$state/status"

case $distro in
  debian)
    mirror=${KVGPU_DEBIAN_MIRROR:-https://deb.debian.org/debian}
    security=${KVGPU_DEBIAN_SECURITY_MIRROR:-https://deb.debian.org/debian-security}
    key=/usr/share/keyrings/debian-archive-keyring.gpg
    { echo "deb [signed-by=$key] $mirror $suite main"
      echo "deb [signed-by=$key] $mirror $suite-updates main"
      echo "deb [signed-by=$key] $security $suite-security main"; } > "$state/etc/sources.list" ;;
  ubuntu)
    key=/usr/share/keyrings/ubuntu-archive-keyring.gpg
    if [[ $arch == amd64 ]]; then mirror=${KVGPU_UBUNTU_MIRROR:-https://archive.ubuntu.com/ubuntu}
    else mirror=${KVGPU_UBUNTU_PORTS_MIRROR:-https://ports.ubuntu.com/ubuntu-ports}; fi
    for s in "$suite" "$suite-updates" "$suite-security"; do
      echo "deb [signed-by=$key] $mirror $s main universe"
    done > "$state/etc/sources.list" ;;
  *) echo "unknown distro: $distro" >&2; exit 2 ;;
esac
[[ -r $key ]] || { echo "missing archive key: $key" >&2; exit 1; }

apt_opts=(-qq -y
  -o "Dir::State=$state" -o "Dir::State::status=$state/status" -o "Dir::State::lists=$state/lists"
  -o "Dir::Cache=$state/cache" -o "Dir::Etc=$state/etc"
  -o "APT::Architecture=$arch" -o "APT::Architectures::=$arch"
  -o APT::Install-Recommends=false -o APT::Sandbox::User= -o Acquire::Languages=none
  -o Acquire::Retries=5 -o Debug::NoLocking=true)
[[ ! -s /run/ca.crt ]] || apt_opts+=(-o Acquire::https::CAInfo=/run/ca.crt)
[[ $distro != debian ]] || apt_opts+=(-o Acquire::Check-Valid-Until=false)

mapfile -t packages < <(sed 's/#.*//; s/[[:space:]]//g; /^$/d' "$list")
apt-get "${apt_opts[@]}" update
apt-get "${apt_opts[@]}" --download-only install "${packages[@]}"

# Merged /usr: create the links first and keep them while unpacking.
mkdir -p "$dest/usr"/{bin,sbin,lib,lib64}
for d in bin sbin lib lib64; do [[ -e $dest/$d ]] || ln -s "usr/$d" "$dest/$d"; done
for deb in "$state"/cache/archives/*.deb; do
  dpkg-deb --fsys-tarfile "$deb" |
    tar -x --keep-directory-symlink --no-same-owner --delay-directory-restore -C "$dest" --exclude='./dev/*'
  basename "$deb"
done | sort > "$dest/.packages"
mkdir -p "$dest"/{proc,sys,dev,tmp,work,etc}

# Absolute library links would point outside the tree: make them relative.
while IFS= read -r link; do
  target=$(readlink "$link")
  [[ -e $dest$target || -L $dest$target ]] && ln -sfnr "$dest$target" "$link"
done < <(find "$dest/usr/lib" -type l -lname '/*')
# What the skipped maintainer scripts would have set up.
[[ -e $dest/usr/bin/sh ]] || ln -s dash "$dest/usr/bin/sh"
[[ -e $dest/usr/bin/awk ]] || ln -s gawk "$dest/usr/bin/awk"
for library in "$dest"/usr/lib/*/{blas/libblas,lapack/liblapack}.so.3; do # for numpy
  [[ ! -e $library ]] || ln -sf "${library#"$(dirname "$(dirname "$library")")"/}" "$(dirname "$(dirname "$library")")/"
done
echo "$distro $suite $arch: $(wc -l < "$dest/.packages") packages in $dest"
