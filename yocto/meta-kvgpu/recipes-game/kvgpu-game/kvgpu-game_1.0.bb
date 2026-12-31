# SPDX-License-Identifier: Apache-2.0
SUMMARY = "The engine for the kvgpu GPU, without any game data"
DESCRIPTION = "Installs the package that tools/package.sh makes in the development container. The engine takes its libraries from there, so building it here would need a dozen more recipes."
# Its libraries keep their own licences, see licenses/ in the package.
LICENSE = "GPL-3.0-or-later"
LIC_FILES_CHKSUM = "file://licenses/engine-GPL-3.0.txt;md5=1ebbd3e34237af26da5dc08a4e440464"

python __anonymous() {
    path = d.getVar("KVGPU_GAME_PACKAGE")
    if not os.path.exists(path):
        raise bb.parse.SkipRecipe("no game package at %s, make it with tools/package.sh game or set KVGPU_GAME_PACKAGE" % path)
}
SRC_URI = "file://${KVGPU_GAME_PACKAGE}"
S = "${WORKDIR}/kvgpu-oyun"

COMPATIBLE_HOST = "aarch64.*-linux"

do_configure[noexec] = "1"
do_compile[noexec] = "1"
do_install() {
    install -d ${D}/opt/kvgpu ${D}${bindir}
    cp -R --no-dereference --preserve=mode,links ${S}/. ${D}/opt/kvgpu/
    ln -s /opt/kvgpu/kvgpu-oyun.sh ${D}${bindir}/kvgpu-oyun
    ln -s /opt/kvgpu/kvgpu-dayaniklilik.sh ${D}${bindir}/kvgpu-dayaniklilik
}
FILES:${PN} = "/opt/kvgpu ${bindir}/kvgpu-oyun ${bindir}/kvgpu-dayaniklilik"
# Finished and stripped, and it brings its own libraries.
INSANE_SKIP:${PN} += "already-stripped ldflags file-rdeps libdir dev-so"
EXCLUDE_FROM_SHLIBS = "1"
# Without this, rpm offers these libraries to all other packages of the image.
SKIP_FILEDEPS:${PN} = "1"
RDEPENDS:${PN} += "kvgpu-mod"
