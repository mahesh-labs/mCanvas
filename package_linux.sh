#!/usr/bin/env bash
set -euo pipefail

# Packages mCanvas Linux release artifacts locally from _install_app/:
#   1. mCanvas-linux-x86_64-<VER>.AppImage      (Portable single-file AppImage)
#   2. mCanvas-linux-x86_64-<VER>.pkg.tar.zst   (Native Arch Linux / CachyOS package)
#   3. mCanvas-linux-amd64-<VER>.deb            (Debian / Ubuntu package)
#   4. mCanvas-linux-x86_64-<VER>.tar.xz        (Portable tarball)
#
# Usage: ./package_linux.sh [v1.0.0]

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
VER="${1:-v1.0.0}"
PKG_VER="${VER#v}"
INSTALL_DIR="${ROOT_DIR}/_install_app"
TOOLS_DIR="${ROOT_DIR}/_tools"
WORK_DIR="${ROOT_DIR}/_linux_pkg_work"
APPDIR="${WORK_DIR}/mCanvas.AppDir"
OUT_DIR="${ROOT_DIR}/_packaging"

if [[ ! -x "${INSTALL_DIR}/bin/mCanvas" && -x "${INSTALL_DIR}/bin/krita" ]]; then
    ln -f "${INSTALL_DIR}/bin/krita" "${INSTALL_DIR}/bin/mCanvas"
fi
if [[ ! -x "${INSTALL_DIR}/bin/mCanvas" ]]; then
    echo "ERROR: ${INSTALL_DIR}/bin/mCanvas not found. Build Desktop first." >&2
    exit 1
fi

mkdir -p "${TOOLS_DIR}" "${OUT_DIR}"
rm -rf "${WORK_DIR}"
mkdir -p "${APPDIR}/usr/bin" "${APPDIR}/usr/lib" "${APPDIR}/usr/share"

echo "==> [1/6] Copying _install_app into AppDir..."
cp -a "${INSTALL_DIR}/bin/mCanvas" "${APPDIR}/usr/bin/mCanvas"
ln -sf "mCanvas" "${APPDIR}/usr/bin/krita"
[[ -x "${INSTALL_DIR}/bin/kritarunner" ]] && cp -a "${INSTALL_DIR}/bin/kritarunner" "${APPDIR}/usr/bin/" || true
cp -a "${INSTALL_DIR}/lib/." "${APPDIR}/usr/lib/"
cp -a "${INSTALL_DIR}/share/." "${APPDIR}/usr/share/"

# Remove hardcoded dev desktop file & replace with portable mCanvas desktop entry
rm -f "${APPDIR}/usr/share/applications/org.mcanvas.app.desktop" \
      "${APPDIR}/usr/share/applications/org.kde.krita.desktop"

ICON_256="/home/mahesh/.local/share/icons/hicolor/256x256/apps/mcanvas.png"
ICON_512="/home/mahesh/.local/share/icons/hicolor/512x512/apps/mcanvas.png"
ICON_SVG="/home/mahesh/.local/share/icons/hicolor/scalable/apps/mcanvas.svg"
[[ -f "${ICON_256}" ]] || ICON_256="${INSTALL_DIR}/share/icons/hicolor/256x256/apps/krita.png"
[[ -f "${ICON_512}" ]] || ICON_512="${INSTALL_DIR}/share/icons/hicolor/512x512/apps/krita.png"

mkdir -p "${APPDIR}/usr/share/icons/hicolor/256x256/apps" \
         "${APPDIR}/usr/share/icons/hicolor/512x512/apps" \
         "${APPDIR}/usr/share/icons/hicolor/scalable/apps"
cp -f "${ICON_256}" "${APPDIR}/usr/share/icons/hicolor/256x256/apps/mcanvas.png"
cp -f "${ICON_512}" "${APPDIR}/usr/share/icons/hicolor/512x512/apps/mcanvas.png"
[[ -f "${ICON_SVG}" ]] && cp -f "${ICON_SVG}" "${APPDIR}/usr/share/icons/hicolor/scalable/apps/mcanvas.svg" || true
cp -f "${ICON_256}" "${APPDIR}/mcanvas.png"
ln -sf "mcanvas.png" "${APPDIR}/.DirIcon"

cat > "${APPDIR}/org.mcanvas.app.desktop" <<'EOF'
[Desktop Entry]
Type=Application
Name=mCanvas
GenericName=Digital Painting & Animation Studio
Comment=Minimal cross-platform digital painting and animation studio
Exec=mCanvas %F
Icon=mcanvas
Terminal=false
Categories=Graphics;2DGraphics;RasterGraphics;
MimeType=application/x-krita;image/openraster;image/png;image/jpeg;image/webp;image/bmp;image/tiff;image/vnd.adobe.photoshop;
StartupNotify=true
StartupWMClass=mCanvas
EOF
cp -f "${APPDIR}/org.mcanvas.app.desktop" "${APPDIR}/usr/share/applications/org.mcanvas.app.desktop"

echo "==> [2/6] Bundling Qt6 plugins, QML modules, and shared libraries..."
QT6_PLUGINS="/usr/lib/qt6/plugins"
QT6_QML="/usr/lib/qt6/qml"
mkdir -p "${APPDIR}/usr/lib/qt6/plugins" "${APPDIR}/usr/lib/qt6/qml"

for sub in platforms platformthemes platforminputcontexts xcbglintegrations \
           wayland-decoration-client wayland-graphics-integration-client wayland-shell-integration \
           imageformats iconengines styles tls networkinformation sqldrivers generic; do
    if [[ -d "${QT6_PLUGINS}/${sub}" ]]; then
        cp -a "${QT6_PLUGINS}/${sub}" "${APPDIR}/usr/lib/qt6/plugins/"
    fi
done

for qmod in QtQuick QtQml QtCore Qt5Compat; do
    if [[ -d "${QT6_QML}/${qmod}" ]]; then
        cp -a "${QT6_QML}/${qmod}" "${APPDIR}/usr/lib/qt6/qml/"
    fi
done

# Recursive shared library closure (excluding core host ABI/GPU/display libs per AppImage excludelist)
python3 - "${APPDIR}" <<'PYEOF'
import os, re, shutil, subprocess, sys

appdir = sys.argv[1]
usr_lib = os.path.join(appdir, "usr", "lib")

EXCLUDE_PREFIXES = (
    "linux-vdso.so", "ld-linux", "libc.so", "libm.so", "libdl.so", "librt.so",
    "libpthread.so", "libresolv.so", "libutil.so", "libnsl.so", "libcrypt.so",
    "libanl.so", "libmvec.so",
    "libstdc++.so", "libgcc_s.so",
    "libGL.so", "libGLX.so", "libEGL.so", "libOpenGL.so", "libGLdispatch.so",
    "libGLESv2.so", "libdrm.so", "libgbm.so", "libvulkan.so", "libva",
    "libX11.so", "libX11-xcb.so", "libXext.so", "libXrender.so", "libXi.so",
    "libXfixes.so", "libXrandr.so", "libXcursor.so", "libXinerama.so", "libXdamage.so",
    "libXcomposite.so", "libXtst.so", "libXau.so", "libXdmcp.so", "libSM.so", "libICE.so",
    "libxcb.so", "libxcb-", "libxkbcommon",
    "libwayland-client.so", "libwayland-cursor.so", "libwayland-egl.so", "libwayland-server.so",
    "libasound.so", "libpulse", "libpipewire", "libjack",
    "libdbus-1.so", "libsystemd.so", "libudev.so",
    "libfontconfig.so", "libfreetype.so", "libexpat.so", "libz.so",
    "libglib-2.0.so", "libgobject-2.0.so", "libgio-2.0.so", "libgmodule-2.0.so", "libgthread-2.0.so",
    "libharfbuzz.so", "libfribidi.so", "libthai.so", "libuuid.so", "libgpg-error.so",
    "libnss3.so", "libnssutil3.so", "libsmime3.so", "libnspr4.so", "libplc4.so", "libplds4.so",
    "libgmp.so", "libcom_err.so", "libkeyutils.so", "libkrb5", "libk5crypto", "libgssapi",
    "libcuda", "libnvidia", "libOpenCL", "libpython3.",
)

def is_excluded(soname: str) -> bool:
    return any(soname.startswith(p) for p in EXCLUDE_PREFIXES)

def collect_elfs(root):
    elfs = []
    for dp, _, fns in os.walk(root):
        for fn in fns:
            p = os.path.join(dp, fn)
            if os.path.islink(p) or not os.path.isfile(p):
                continue
            if fn.endswith((".so", ".bin")) or ".so." in fn or dp.endswith("/bin"):
                try:
                    with open(p, "rb") as f:
                        if f.read(4) == b"\x7fELF":
                            elfs.append(p)
                except OSError:
                    pass
    return elfs

env = os.environ.copy()
env["LD_LIBRARY_PATH"] = f"{usr_lib}:{os.path.join(usr_lib, 'kritaplugins')}"

scanned = set()
copied = 0
queue = collect_elfs(os.path.join(appdir, "usr"))

while queue:
    batch = [p for p in queue if p not in scanned]
    queue = []
    if not batch:
        break
    for p in batch:
        scanned.add(p)
    # Run ldd in chunks of 60 for speed
    for i in range(0, len(batch), 60):
        chunk = batch[i:i+60]
        res = subprocess.run(["ldd"] + chunk, env=env, capture_output=True, text=True)
        for line in res.stdout.splitlines():
            m = re.match(r"^\s*(\S+)\s+=>\s+(\S+)\s+\(", line)
            if not m:
                continue
            soname, src = m.group(1), m.group(2)
            if is_excluded(soname) or not os.path.isfile(src):
                continue
            if src.startswith(appdir):
                continue
            dst = os.path.join(usr_lib, soname)
            if not os.path.exists(dst):
                real_src = os.path.realpath(src)
                shutil.copy2(real_src, dst)
                copied += 1
                queue.append(dst)

print(f"Bundled {copied} external shared libraries into AppDir.")
PYEOF

echo "==> [3/6] Stripping debug symbols to compact release size..."
find "${APPDIR}/usr" -type f \( -name "*.so" -o -name "*.so.*" -o -path "*/bin/*" \) -print0 \
    | xargs -0 -P"$(nproc)" -n16 sh -c 'for f in "$@"; do strip --strip-unneeded "$f" 2>/dev/null || true; done' _

# Create portable launcher (AppRun)
cat > "${APPDIR}/AppRun" <<'EOF'
#!/usr/bin/env bash
HERE="$(dirname "$(readlink -f "${0}")")"
export LD_LIBRARY_PATH="${HERE}/usr/lib:${HERE}/usr/lib/kritaplugins${LD_LIBRARY_PATH:+:${LD_LIBRARY_PATH}}"
export XDG_DATA_DIRS="${HERE}/usr/share:${XDG_DATA_DIRS:-/usr/local/share:/usr/share}"
export XDG_CONFIG_DIRS="${HERE}/usr/etc/xdg:${XDG_CONFIG_DIRS:-/etc/xdg}"
export QT_PLUGIN_PATH="${HERE}/usr/lib/qt6/plugins:${HERE}/usr/lib/plugins:${HERE}/usr/lib/kritaplugins${QT_PLUGIN_PATH:+:${QT_PLUGIN_PATH}}"
export QML2_IMPORT_PATH="${HERE}/usr/lib/qt6/qml:${HERE}/usr/lib/qml${QML2_IMPORT_PATH:+:${QML2_IMPORT_PATH}}"
export KRITA_PLUGIN_PATH="${HERE}/usr/lib/kritaplugins"
PY_SITE=$(find "${HERE}/usr/lib" -maxdepth 3 -type d -name "site-packages" 2>/dev/null | head -n 1 || true)
export PYTHONPATH="${PY_SITE:+${PY_SITE}:}${HERE}/usr/lib/krita-python-libs${PYTHONPATH:+:${PYTHONPATH}}"
exec "${HERE}/usr/bin/mCanvas" "$@"
EOF
chmod +x "${APPDIR}/AppRun"

APPDIR_SIZE_MB=$(du -sm "${APPDIR}" | awk '{print $1}')
echo "AppDir ready: ${APPDIR_SIZE_MB} MB (uncompressed)"

echo "==> [4/6] Building Portable AppImage..."
APPIMAGETOOL="${TOOLS_DIR}/appimagetool-x86_64.AppImage"
if [[ ! -x "${APPIMAGETOOL}" ]]; then
    curl -fsSL "https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-x86_64.AppImage" -o "${APPIMAGETOOL}"
    chmod +x "${APPIMAGETOOL}"
fi
APPIMAGE_OUT="${OUT_DIR}/mCanvas-linux-x86_64-${VER}.AppImage"
ARCH=x86_64 APPIMAGE_EXTRACT_AND_RUN=1 "${APPIMAGETOOL}" --no-appstream "${APPDIR}" "${APPIMAGE_OUT}"
chmod +x "${APPIMAGE_OUT}"

echo "==> [5/6] Building Portable .tar.xz..."
TAR_STAGE="${WORK_DIR}/mCanvas-${VER}-linux-x86_64"
mkdir -p "${TAR_STAGE}"
cp -a "${APPDIR}/usr" "${TAR_STAGE}/"
cp -a "${APPDIR}/AppRun" "${TAR_STAGE}/mCanvas"
cp -a "${APPDIR}/org.mcanvas.app.desktop" "${TAR_STAGE}/"
cp -a "${APPDIR}/mcanvas.png" "${TAR_STAGE}/"
TAR_OUT="${OUT_DIR}/mCanvas-linux-x86_64-${VER}.tar.xz"
tar -C "${WORK_DIR}" -c "mCanvas-${VER}-linux-x86_64" | xz -T0 -6 > "${TAR_OUT}"

echo "==> [6/6] Building Arch/CachyOS (.pkg.tar.zst) and Debian/Ubuntu (.deb)..."
PKG_STAGE="${WORK_DIR}/sys_stage"
mkdir -p "${PKG_STAGE}/opt/mCanvas" \
         "${PKG_STAGE}/usr/bin" \
         "${PKG_STAGE}/usr/share/applications" \
         "${PKG_STAGE}/usr/share/icons/hicolor/256x256/apps" \
         "${PKG_STAGE}/usr/share/icons/hicolor/512x512/apps" \
         "${PKG_STAGE}/usr/share/icons/hicolor/scalable/apps"

cp -a "${APPDIR}/usr" "${PKG_STAGE}/opt/mCanvas/"
cp -a "${APPDIR}/AppRun" "${PKG_STAGE}/opt/mCanvas/mCanvas"
ln -sf "/opt/mCanvas/mCanvas" "${PKG_STAGE}/usr/bin/mCanvas"
cp -f "${APPDIR}/org.mcanvas.app.desktop" "${PKG_STAGE}/usr/share/applications/org.mcanvas.app.desktop"
cp -f "${ICON_256}" "${PKG_STAGE}/usr/share/icons/hicolor/256x256/apps/mcanvas.png"
cp -f "${ICON_512}" "${PKG_STAGE}/usr/share/icons/hicolor/512x512/apps/mcanvas.png"
[[ -f "${ICON_SVG}" ]] && cp -f "${ICON_SVG}" "${PKG_STAGE}/usr/share/icons/hicolor/scalable/apps/mcanvas.svg" || true

INSTALLED_BYTES=$(du -sb "${PKG_STAGE}" | awk '{print $1}')
INSTALLED_KB=$(( (INSTALLED_BYTES + 1023) / 1024 ))
BUILD_DATE=$(date +%s)

# 6a. Arch Linux / CachyOS .pkg.tar.zst
ARCH_STAGE="${WORK_DIR}/arch_pkg"
cp -a "${PKG_STAGE}" "${ARCH_STAGE}"
cat > "${ARCH_STAGE}/.PKGINFO" <<EOF
pkgname = mcanvas
pkgbase = mcanvas
pkgver = ${PKG_VER}-1
pkgdesc = Minimal cross-platform digital painting and animation studio
url = https://github.com/mahesh-labs/mCanvas
builddate = ${BUILD_DATE}
packager = Mahesh Labs <mahesh@mcanvas.app>
size = ${INSTALLED_BYTES}
arch = x86_64
license = GPL-3.0-or-later
depend = glibc
depend = gcc-libs
depend = mesa
depend = libx11
depend = wayland
depend = fontconfig
depend = freetype2
EOF
ARCH_OUT="${OUT_DIR}/mCanvas-linux-x86_64-${VER}.pkg.tar.zst"
(
    cd "${ARCH_STAGE}"
    LANG=C bsdtar --no-xattrs -cf - .PKGINFO opt usr | zstd -T0 -12 -q -o "${ARCH_OUT}"
)

# 6b. Debian / Ubuntu .deb (standard ar archive: debian-binary + control.tar.gz + data.tar.zst)
DEB_WORK="${WORK_DIR}/deb_build"
mkdir -p "${DEB_WORK}/control"
cat > "${DEB_WORK}/debian-binary" <<'EOF'
2.0
EOF
cat > "${DEB_WORK}/control/control" <<EOF
Package: mcanvas
Version: ${PKG_VER}
Architecture: amd64
Maintainer: Mahesh Labs <mahesh@mcanvas.app>
Installed-Size: ${INSTALLED_KB}
Section: graphics
Priority: optional
Homepage: https://github.com/mahesh-labs/mCanvas
Description: Minimal cross-platform digital painting and animation studio
 mCanvas is a minimal, touch- and stylus-friendly digital painting and
 2D animation studio with customizable floating HUDs, active-layer
 animation timeline and curves, and built-in auto-save.
EOF
(cd "${DEB_WORK}/control" && tar -czf "${DEB_WORK}/control.tar.gz" ./control)
(cd "${PKG_STAGE}" && tar -cf - opt usr | zstd -T0 -12 -q -o "${DEB_WORK}/data.tar.zst")
DEB_OUT="${OUT_DIR}/mCanvas-linux-amd64-${VER}.deb"
rm -f "${DEB_OUT}"
(cd "${DEB_WORK}" && ar rcs "${DEB_OUT}" debian-binary control.tar.gz data.tar.zst)

echo ""
echo "============================================================"
echo " Linux release artifacts ready in ${OUT_DIR}:"
ls -lh "${APPIMAGE_OUT}" "${TAR_OUT}" "${ARCH_OUT}" "${DEB_OUT}"
echo "============================================================"
