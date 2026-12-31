# SPDX-License-Identifier: Apache-2.0
SUMMARY = "Library and self test of the kvgpu GPU"
LICENSE = "Apache-2.0"
LIC_FILES_CHKSUM = "file://${COMMON_LICENSE_DIR}/Apache-2.0;md5=89aea4e17d99a7cacdbeed46a0096b10"

FILESEXTRAPATHS:prepend := "${KVGPU_REPO}:"
SRC_URI = "file://CMakeLists.txt \
           file://libkvgpu \
           file://model \
           file://spec \
           file://kernel/kvgpu_drm.h \
           "
S = "${WORKDIR}"
B = "${WORKDIR}/build"

inherit cmake

EXTRA_OECMAKE = "-DKVGPU_TESTS=OFF"

PACKAGES =+ "kvgpu-selftest"
FILES:kvgpu-selftest = "${bindir}/kvgpu-selftest"
# Only the static library and its headers are left, for ${PN}-staticdev and ${PN}-dev.
ALLOW_EMPTY:${PN} = "1"
