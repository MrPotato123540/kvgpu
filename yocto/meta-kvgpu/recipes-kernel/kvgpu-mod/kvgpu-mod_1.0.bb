# SPDX-License-Identifier: Apache-2.0
SUMMARY = "Linux DRM driver of the kvgpu GPU"
LICENSE = "GPL-2.0-only"
LIC_FILES_CHKSUM = "file://${COMMON_LICENSE_DIR}/GPL-2.0-only;md5=801f80980d171dd6425610833a22dbe6"

FILESEXTRAPATHS:prepend := "${KVGPU_REPO}:"
SRC_URI = "file://kernel"
S = "${WORKDIR}/kernel"

inherit module

# The driver loads by itself when the overlay of the bitstream appears.
RPROVIDES:${PN} += "kernel-module-kvgpu"
