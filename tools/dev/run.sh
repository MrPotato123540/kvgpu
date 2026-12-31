#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Run a command inside the development root, with the repository at /work.
#
# usage: run.sh COMMAND [ARGUMENTS...]      (no arguments: interactive shell)
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
repo=$(cd "$here/../.." && pwd)
root=${KVGPU_DEV_ROOT:-$HOME/.local/share/kvgpu-dev}
[[ -d $root/usr ]] || { echo "Run tools/dev/setup.sh first." >&2; exit 1; }
[[ $# -gt 0 ]] || set -- bash
export KVGPU_RUN_ROOT=$root KVGPU_RUN_REPO=$repo
# shellcheck disable=SC2016
exec unshare --user --map-root-user --mount --propagation private -- /bin/bash -c '
  set -e
  r=$KVGPU_RUN_ROOT
  for d in dev proc sys tmp; do mount --rbind /$d "$r/$d"; done
  mount --rbind "$KVGPU_RUN_REPO" "$r/work"
  mkdir -p "$r/etc/ssl/certs" "$r/ca" "$r/home"
  for f in resolv.conf hosts passwd group nsswitch.conf; do
    [[ -e /etc/$f ]] && { [[ -e $r/etc/$f ]] || : > "$r/etc/$f"; mount --bind "$(readlink -f /etc/$f)" "$r/etc/$f"; }
  done
  ca=${SSL_CERT_FILE:-/etc/ssl/certs/ca-certificates.crt}
  if [[ -r $ca ]]; then
    : > "$r/etc/ssl/certs/ca-certificates.crt"
    mount --bind "$ca" "$r/etc/ssl/certs/ca-certificates.crt"
  fi
  pass=()
  for v in TERM https_proxy HTTPS_PROXY no_proxy NO_PROXY KVGPU_JOBS SOURCE_DATE_EPOCH; do
    [[ -n ${!v:-} ]] && pass+=("$v=${!v}")
  done
  exec chroot "$r" /usr/bin/env -i HOME=/home LC_ALL=C.UTF-8 "${pass[@]}" \
    SSL_CERT_FILE=/etc/ssl/certs/ca-certificates.crt GIT_SSL_CAINFO=/etc/ssl/certs/ca-certificates.crt \
    KVGPU_ARM64_SYSROOT=/opt/sysroot-arm64 PATH=/opt/kvgpu/bin:/usr/sbin:/usr/bin:/sbin:/bin \
    /bin/bash -c "cd /work && exec \"\$@\"" run "$@"
' run "$@"
