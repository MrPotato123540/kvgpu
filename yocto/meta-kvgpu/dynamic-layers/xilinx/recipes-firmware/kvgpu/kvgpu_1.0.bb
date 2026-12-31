# SPDX-License-Identifier: Apache-2.0
SUMMARY = "Bitstream and device tree overlay of the kvgpu GPU for the KV260"
DESCRIPTION = "Installs /lib/firmware/xilinx/kvgpu, which \"xmutil loadapp kvgpu\" loads."
# The RTL is Apache-2.0 and the overlay GPL-2.0-only, but the bitstream also
# holds blocks that Vivado generates under AMD's terms.
LICENSE = "CLOSED"

FILESEXTRAPATHS:prepend := "${KVGPU_REPO}/kernel/overlay:"
SRC_URI = "file://kvgpu.dtso \
           file://kvgpu-board.h \
           file://shell.json \
           "

python __anonymous() {
    path = d.getVar("KVGPU_BITSTREAM")
    if not os.path.exists(path):
        raise bb.parse.SkipRecipe("no bitstream at %s, make it with vivado/build.tcl or set KVGPU_BITSTREAM" % path)
    if not path.endswith("/kvgpu.bit.bin"):
        raise bb.parse.SkipRecipe("KVGPU_BITSTREAM must name a file kvgpu.bit.bin, the overlay asks for that name")
}
# By its name alone: with a path, the file is unpacked into the same path below
# WORKDIR, where the class does not find it.
FILESEXTRAPATHS:prepend := "${@os.path.dirname(d.getVar('KVGPU_BITSTREAM'))}:"
SRC_URI += "file://kvgpu.bit.bin"

inherit dfx_user_dts

# The class looks for .dts and .dtsi only; kvgpu.dtso becomes this file.
USER_DTS_FILE = "kvgpu"
COMPATIBLE_MACHINE:zynqmp = ".*"

RDEPENDS:${PN} += "kvgpu-mod"
