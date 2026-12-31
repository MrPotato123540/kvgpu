# SPDX-License-Identifier: Apache-2.0
SUMMARY = "Everything for the kvgpu GPU on the KV260"
PACKAGE_ARCH = "${MACHINE_ARCH}"
inherit packagegroup

# Bitstream and game are left out while their files are missing.
def kvgpu_made(d, variable, package):
    return package if os.path.exists(d.getVar(variable) or "") else ""

RDEPENDS:${PN} = " \
    kvgpu-mod \
    kvgpu-selftest \
    ${@kvgpu_made(d, 'KVGPU_BITSTREAM', 'kvgpu')} \
    ${@kvgpu_made(d, 'KVGPU_GAME_PACKAGE', 'kvgpu-game')} \
    "
