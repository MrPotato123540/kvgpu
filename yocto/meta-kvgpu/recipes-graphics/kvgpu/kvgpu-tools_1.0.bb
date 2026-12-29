SUMMARY = "Library and self test of the kvgpu GPU"
# The licence of rtl/, model/ and libkvgpu/ is not chosen yet, see LICENSES.md.
LICENSE = "CLOSED"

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
