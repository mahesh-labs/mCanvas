#!/usr/bin/env bash
set -euo pipefail

# Packages cross-compiled Windows x64 mCanvas into:
#   1. mCanvas-windows-x64-<VER>-portable.zip
#   2. mCanvas-windows-x64-<VER>-setup.exe  (NSIS 3.10 installer via Wine)
#
# Usage: ./package_windows.sh [v1.0.0]

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
VER="${1:-v1.0.0}"
PKG_VER="${VER#v}"
STAGE_IN="${ROOT_DIR}/_win_work/stage"
DEPS_IN="${ROOT_DIR}/_win_work/krita/_install"
MINGW_BIN="${ROOT_DIR}/_win_tools/llvm-mingw/x86_64-w64-mingw32/bin"
NSIS_EXE="${ROOT_DIR}/_win_tools/nsis/makensis.exe"
PKG_WORK="${ROOT_DIR}/_win_work/pkg_stage"
DIST_DIR="${PKG_WORK}/mCanvas-${VER}-windows-x64"
OUT_DIR="${ROOT_DIR}/_packaging"

if [[ ! -f "${STAGE_IN}/bin/krita.exe" && ! -f "${STAGE_IN}/bin/mCanvas.exe" ]]; then
    echo "ERROR: ${STAGE_IN}/bin/krita.exe not found. Run Windows cross-build first." >&2
    exit 1
fi

mkdir -p "${OUT_DIR}"
rm -rf "${PKG_WORK}"
mkdir -p "${DIST_DIR}/bin" "${DIST_DIR}/lib" "${DIST_DIR}/share" "${DIST_DIR}/plugins" "${DIST_DIR}/qml" "${DIST_DIR}/translations"

echo "==> [1/5] Staging mCanvas Windows binaries, plugins, and data..."
cp -a "${STAGE_IN}/bin/." "${DIST_DIR}/bin/"
if [[ -f "${DIST_DIR}/bin/krita.exe" ]]; then
    cp -f "${DIST_DIR}/bin/krita.exe" "${DIST_DIR}/bin/mCanvas.exe"
fi
if [[ -d "${STAGE_IN}/lib/kritaplugins" ]]; then
    cp -a "${STAGE_IN}/lib/kritaplugins" "${DIST_DIR}/lib/"
fi
# Copy any DLLs installed into stage/lib/ (some CMake targets install runtime DLLs under lib/)
find "${STAGE_IN}/lib" -maxdepth 1 -name "*.dll" -exec cp -f {} "${DIST_DIR}/bin/" \; 2>/dev/null || true
cp -a "${STAGE_IN}/share/." "${DIST_DIR}/share/"

echo "==> [2/5] Copying Windows runtime DLLs, Qt5 plugins, QML, and Fontconfig..."
# All Windows dependency DLLs (skip Qt Designer / Test / Python dev DLLs not needed at runtime)
find "${DEPS_IN}/bin" -maxdepth 1 -iname "*.dll" \
    ! -iname "Qt5Designer*" ! -iname "Qt5Help*" ! -iname "Qt5Test*" \
    -exec cp -f {} "${DIST_DIR}/bin/" \;

# Also bundle ffmpeg.exe / ffprobe.exe so Animation Render -> MP4 works out-of-the-box on Windows!
for tool in ffmpeg.exe ffprobe.exe; do
    [[ -f "${DEPS_IN}/bin/${tool}" ]] && cp -f "${DEPS_IN}/bin/${tool}" "${DIST_DIR}/bin/"
done

# llvm-mingw UCRT runtime DLLs
for dll in libc++.dll libunwind.dll libwinpthread-1.dll libomp.dll; do
    [[ -f "${MINGW_BIN}/${dll}" ]] && cp -f "${MINGW_BIN}/${dll}" "${DIST_DIR}/bin/"
done

# Qt5 & KF5 runtime plugins
for sub in platforms imageformats iconengines sqldrivers bearer printsupport generic kf5; do
    [[ -d "${DEPS_IN}/plugins/${sub}" ]] && cp -a "${DEPS_IN}/plugins/${sub}" "${DIST_DIR}/plugins/"
done

# Qt5 QML runtime modules
for qmod in Qt QtQuick QtQuick.2 QtQml QtGraphicalEffects QtWinExtras org; do
    [[ -d "${DEPS_IN}/qml/${qmod}" ]] && cp -a "${DEPS_IN}/qml/${qmod}" "${DIST_DIR}/qml/"
done

# Fontconfig + Qt translations + dependency share data (OpenColorIO, color profiles, etc.)
[[ -d "${DEPS_IN}/etc" ]] && cp -a "${DEPS_IN}/etc" "${DIST_DIR}/"
[[ -d "${DEPS_IN}/translations" ]] && cp -a "${DEPS_IN}/translations/." "${DIST_DIR}/translations/"
if [[ -d "${DEPS_IN}/share" ]]; then
    for ssub in color mime locale kf5; do
        [[ -d "${DEPS_IN}/share/${ssub}" ]] && cp -rn "${DEPS_IN}/share/${ssub}" "${DIST_DIR}/share/" 2>/dev/null || true
    done
fi

# Qt5 qt.conf so bin/mCanvas.exe locates ../plugins, ../qml, and ../translations cleanly
cat > "${DIST_DIR}/bin/qt.conf" <<'EOF'
[Paths]
Plugins = ../plugins
Qml2Imports = ../qml
Translations = ../translations
EOF

# Friendly top-level launcher for Portable ZIP users
cat > "${DIST_DIR}/Launch mCanvas.bat" <<'EOF'
@echo off
start "" "%~dp0bin\mCanvas.exe" %*
EOF

# Generate high-resolution mcanvas.ico for NSIS installer & shortcuts
ICON_PNG="/home/mahesh/.local/share/icons/hicolor/512x512/apps/mcanvas.png"
[[ -f "${ICON_PNG}" ]] || ICON_PNG="${ROOT_DIR}/_install_app/share/icons/hicolor/512x512/apps/krita.png"
"${ROOT_DIR}/_win_tools/icotool" -c -o "${PKG_WORK}/mcanvas.ico" "${ICON_PNG}"
cp -f "${PKG_WORK}/mcanvas.ico" "${DIST_DIR}/mcanvas.ico"

echo "==> [3/5] Stripping debug symbols from Windows DLLs and EXEs..."
STRIP_BIN="${ROOT_DIR}/_win_tools/llvm-mingw/bin/x86_64-w64-mingw32-strip"
find "${DIST_DIR}/bin" "${DIST_DIR}/lib" "${DIST_DIR}/plugins" -type f \( -iname "*.dll" -o -iname "*.exe" \) -print0 \
    | xargs -0 -P"$(nproc)" -n16 sh -c 'for f in "$@"; do "'"${STRIP_BIN}"'" --strip-unneeded "$f" 2>/dev/null || true; done' _

DIST_MB=$(du -sm "${DIST_DIR}" | awk '{print $1}')
echo "Windows staging ready: ${DIST_MB} MB (uncompressed)"

echo "==> [4/5] Building Windows x64 Portable ZIP..."
ZIP_OUT="${OUT_DIR}/mCanvas-windows-x64-${VER}-portable.zip"
rm -f "${ZIP_OUT}"
(
    cd "${PKG_WORK}"
    7z a -tzip -mx=7 -mmt=on "${ZIP_OUT}" "mCanvas-${VER}-windows-x64" >/dev/null
)

echo "==> [5/5] Building Windows x64 Setup EXE (NSIS)..."
SETUP_OUT="${OUT_DIR}/mCanvas-windows-x64-${VER}-setup.exe"
rm -f "${SETUP_OUT}"

cat > "${PKG_WORK}/mcanvas_installer.nsi" <<EOF
Unicode True
!include "MUI2.nsh"
!include "x64.nsh"

Name "mCanvas ${PKG_VER}"
OutFile "Z:${SETUP_OUT//\//\\}"
InstallDir "\$PROGRAMFILES64\\mCanvas"
InstallDirRegKey HKLM "Software\\mCanvas" "InstallDir"
RequestExecutionLevel admin
SetCompressor /SOLID lzma

!define MUI_ICON "Z:${PKG_WORK//\//\\}\\mcanvas.ico"
!define MUI_UNICON "Z:${PKG_WORK//\//\\}\\mcanvas.ico"
!define MUI_ABORTWARNING
!define MUI_FINISHPAGE_RUN "\$INSTDIR\\bin\\mCanvas.exe"
!define MUI_FINISHPAGE_RUN_TEXT "Launch mCanvas"

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "English"

Section "mCanvas Studio" SecMain
  SectionIn RO
  SetOutPath "\$INSTDIR"
  File /r "Z:${DIST_DIR//\//\\}\\*.*"

  WriteRegStr HKLM "Software\\mCanvas" "InstallDir" "\$INSTDIR"
  WriteRegStr HKLM "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\mCanvas" "DisplayName" "mCanvas ${PKG_VER}"
  WriteRegStr HKLM "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\mCanvas" "DisplayVersion" "${PKG_VER}"
  WriteRegStr HKLM "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\mCanvas" "Publisher" "Mahesh Labs"
  WriteRegStr HKLM "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\mCanvas" "DisplayIcon" "\$INSTDIR\\mcanvas.ico"
  WriteRegStr HKLM "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\mCanvas" "UninstallString" '"\$INSTDIR\\Uninstall.exe"'
  WriteRegDWORD HKLM "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\mCanvas" "NoModify" 1
  WriteRegDWORD HKLM "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\mCanvas" "NoRepair" 1

  ; Associate .kra artwork files with mCanvas
  WriteRegStr HKCR ".kra" "" "mCanvas.Artwork"
  WriteRegStr HKCR "mCanvas.Artwork" "" "mCanvas Artwork"
  WriteRegStr HKCR "mCanvas.Artwork\\DefaultIcon" "" "\$INSTDIR\\mcanvas.ico"
  WriteRegStr HKCR "mCanvas.Artwork\\shell\\open\\command" "" '"\$INSTDIR\\bin\\mCanvas.exe" "%1"'

  CreateDirectory "\$SMPROGRAMS\\mCanvas"
  CreateShortcut "\$SMPROGRAMS\\mCanvas\\mCanvas.lnk" "\$INSTDIR\\bin\\mCanvas.exe" "" "\$INSTDIR\\mcanvas.ico" 0
  CreateShortcut "\$SMPROGRAMS\\mCanvas\\Uninstall mCanvas.lnk" "\$INSTDIR\\Uninstall.exe" "" "\$INSTDIR\\mcanvas.ico" 0
  CreateShortcut "\$DESKTOP\\mCanvas.lnk" "\$INSTDIR\\bin\\mCanvas.exe" "" "\$INSTDIR\\mcanvas.ico" 0

  WriteUninstaller "\$INSTDIR\\Uninstall.exe"
SectionEnd

Section "Uninstall"
  Delete "\$DESKTOP\\mCanvas.lnk"
  RMDir /r "\$SMPROGRAMS\\mCanvas"
  RMDir /r "\$INSTDIR"
  DeleteRegKey HKLM "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\mCanvas"
  DeleteRegKey HKLM "Software\\mCanvas"
SectionEnd
EOF

WINEDEBUG=-all wine "${NSIS_EXE}" "Z:${PKG_WORK//\//\\}\\mcanvas_installer.nsi"

echo ""
echo "============================================================"
echo " Windows release artifacts ready in ${OUT_DIR}:"
ls -lh "${ZIP_OUT}" "${SETUP_OUT}"
echo "============================================================"
