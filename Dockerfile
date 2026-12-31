# syntax=docker/dockerfile:1
# SPDX-License-Identifier: Apache-2.0
# Development image: every tool the repository needs, with pinned versions.
#
#   docker build -t kvgpu-dev .
#   docker run --rm -it -v "$PWD:/work" -w /work --user "$(id -u):$(id -g)" kvgpu-dev
#
# BASE may also be an Ubuntu 22.04 image. The optional secret "ca" adds a
# certificate bundle for networks behind a TLS proxy.
ARG BASE=docker.io/library/debian:12@sha256:b67460dbc208490b4a9bc304fbf64bdbba683ac535343686e2fe5639eeffd9e6
FROM ${BASE} AS packages
# Debian packages come from this day's snapshot. Empty: the current mirrors.
ARG DEBIAN_SNAPSHOT=20261215T000000Z
ENV DEBIAN_FRONTEND=noninteractive LC_ALL=C.UTF-8
COPY tools/dev/docker_packages.sh tools/dev/mkrootfs.sh tools/dev/packages-host.txt tools/dev/packages-arm64.txt /opt/kvgpu-setup/

RUN --mount=type=secret,id=ca,target=/run/ca.crt,mode=0444 /opt/kvgpu-setup/docker_packages.sh "${DEBIAN_SNAPSHOT}"
ENV KVGPU_ARM64_SYSROOT=/opt/sysroot-arm64

# The "packages" stage above is enough to build the engine; CI uses it alone.
FROM packages
ARG JOBS=
# Only what the builds below read: other changes in tools/dev keep their layers.
COPY tools/dev/install_tools.sh tools/dev/versions.env /opt/kvgpu-setup/
RUN --mount=type=secret,id=ca,target=/run/ca.crt,mode=0444 \
    KVGPU_JOBS="${JOBS}" /opt/kvgpu-setup/install_tools.sh /opt/kvgpu sv2v verilator
RUN --mount=type=secret,id=ca,target=/run/ca.crt,mode=0444 \
    KVGPU_JOBS="${JOBS}" /opt/kvgpu-setup/install_tools.sh /opt/kvgpu yosys
COPY tools/dev/toolchain-aarch64.cmake /opt/kvgpu-setup/
RUN --mount=type=secret,id=ca,target=/run/ca.crt,mode=0444 \
    KVGPU_JOBS="${JOBS}" /opt/kvgpu-setup/install_tools.sh /opt/kvgpu shaderc-x64 shaderc-arm64
COPY tools/dev /opt/kvgpu-setup
ENV PATH=/opt/kvgpu/bin:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
RUN /opt/kvgpu-setup/check_env.sh
WORKDIR /work
