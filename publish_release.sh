#!/usr/bin/env bash
set -euo pipefail

# Local multi-platform GitHub Release publisher for mCanvas (uses zero GitHub Actions minutes).
# Gathers all built packages from _packaging/, generates SHA256SUMS.txt, and publishes
# (or updates) the release on https://github.com/mahesh-labs/mCanvas/releases.
#
# Usage: ./publish_release.sh [v1.0.0]

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
VER="${1:-v1.0.0}"
REPO="mahesh-labs/mCanvas"
PKG_DIR="${ROOT_DIR}/_packaging"
REL_DIR="${PKG_DIR}/release_${VER}"

rm -rf "${REL_DIR}"
mkdir -p "${REL_DIR}"

# Copy & normalize asset filenames so MCanvasUpdater auto-matches every platform & ABI
copy_if_exists() {
    local src="$1"
    local dst="$2"
    if [[ -f "${src}" ]]; then
        cp -f "${src}" "${REL_DIR}/${dst}"
        echo "  + ${dst}"
    fi
}

echo "==> Staging release assets for ${VER}..."
# Android APKs
copy_if_exists "${PKG_DIR}/mCanvas-android-arm64-v8a-test.apk"   "mCanvas-android-arm64-v8a-${VER}.apk"
copy_if_exists "${PKG_DIR}/mCanvas-android-armeabi-v7a-test.apk" "mCanvas-android-armeabi-v7a-${VER}.apk"
copy_if_exists "${PKG_DIR}/mCanvas-android-x86_64-test.apk"      "mCanvas-android-x86_64-${VER}.apk"

# Windows x64 (Setup EXE + Portable ZIP)
copy_if_exists "${PKG_DIR}/mCanvas-windows-x64-${VER}-setup.exe"    "mCanvas-windows-x64-${VER}-setup.exe"
copy_if_exists "${PKG_DIR}/mCanvas-windows-x64-${VER}-portable.zip" "mCanvas-windows-x64-${VER}-portable.zip"

# Linux x86_64 (AppImage, Arch/CachyOS pkg, Debian/Ubuntu deb, Portable tar.xz)
copy_if_exists "${PKG_DIR}/mCanvas-linux-x86_64-${VER}.AppImage"    "mCanvas-linux-x86_64-${VER}.AppImage"
copy_if_exists "${PKG_DIR}/mCanvas-linux-x86_64-${VER}.pkg.tar.zst" "mCanvas-linux-x86_64-${VER}.pkg.tar.zst"
copy_if_exists "${PKG_DIR}/mCanvas-linux-amd64-${VER}.deb"          "mCanvas-linux-amd64-${VER}.deb"
copy_if_exists "${PKG_DIR}/mCanvas-linux-x86_64-${VER}.tar.xz"      "mCanvas-linux-x86_64-${VER}.tar.xz"

# macOS DMG
copy_if_exists "${PKG_DIR}/mCanvas-macos-${VER}.dmg" "mCanvas-macos-${VER}.dmg"

echo "==> Generating SHA256SUMS.txt..."
(
    cd "${REL_DIR}"
    sha256sum mCanvas-* > SHA256SUMS.txt
)
cat "${REL_DIR}/SHA256SUMS.txt"

NOTES_FILE="${REL_DIR}/RELEASE_NOTES.md"
cat > "${NOTES_FILE}" <<EOF
# mCanvas ${VER}

Minimal, cross-platform digital painting and 2D animation studio built for desktop, tablet, and mobile workflows.

## Highlights
- **Minimal Studio HUD:** Icon-only floating capsules that drag & snap anywhere along any screen border with automatic horizontal/vertical orientation.
- **Custom Appearance & Layout:** Obsidian Dark, Pure OLED Black, and Studio Light themes with configurable accent color, box curve radius, HUD opacity, and button sizes.
- **Active-Layer Animation Studio:** Bottom Animation Drawer with one-click **Timeline ↔ Curves** switching, unified vertically resizable height, active-layer-only view, frame thumbnails (\`No\` / \`Small\` / \`Medium\` / \`Large\`), and Clip Studio–style canvas shortcuts.
- **Cross-Platform Vector Icons & Touch Polish:** Crisp HiDPI vector icons across desktop and Android, click/tap-outside-to-close floating panels, frameless custom window chrome, and custom Android Obsidian loading screen.
- **Built-in Auto-Save & In-App Updates:** Automatic background saving plus built-in release update checking and notifications.

## Downloads

| Platform | File | Notes |
| --- | --- | --- |
| **Windows (Installer)** | \`mCanvas-windows-x64-${VER}-setup.exe\` | Full Windows x64 installer (Start Menu, Desktop shortcut, \`.kra\` association, Uninstaller) |
| **Windows (Portable)** | \`mCanvas-windows-x64-${VER}-portable.zip\` | Extract and run \`Launch mCanvas.bat\` or \`bin\\mCanvas.exe\` |
| **Linux (AppImage)** | \`mCanvas-linux-x86_64-${VER}.AppImage\` | Universal portable single-file executable (\`chmod +x\` & run) |
| **Linux (Arch / CachyOS)** | \`mCanvas-linux-x86_64-${VER}.pkg.tar.zst\` | Install with \`sudo pacman -U mCanvas-linux-x86_64-${VER}.pkg.tar.zst\` |
| **Linux (Debian / Ubuntu)** | \`mCanvas-linux-amd64-${VER}.deb\` | Install with \`sudo dpkg -i mCanvas-linux-amd64-${VER}.deb\` |
| **Linux (Portable)** | \`mCanvas-linux-x86_64-${VER}.tar.xz\` | Extract anywhere and run \`./mCanvas\` |
| **Android (Modern Phones/Tablets)** | \`mCanvas-android-arm64-v8a-${VER}.apk\` | 64-bit ARM — recommended for almost all Android devices |
| **Android (32-bit ARM)** | \`mCanvas-android-armeabi-v7a-${VER}.apk\` | Older 32-bit ARM devices |
| **Android (Chromebooks / Emulators)** | \`mCanvas-android-x86_64-${VER}.apk\` | 64-bit x86 Android devices |
| **macOS** | \`mCanvas-macos-${VER}.dmg\` | macOS disk image *(built from commit \`f91868f\` — macOS build will be refreshed on next macOS runner cycle)* |
| **Checksums** | \`SHA256SUMS.txt\` | SHA-256 verification hashes for all release files |
EOF

echo "==> Publishing ${VER} to ${REPO}..."
ASSETS=("${REL_DIR}"/mCanvas-* "${REL_DIR}/SHA256SUMS.txt")

if gh release view "${VER}" --repo "${REPO}" >/dev/null 2>&1; then
    echo "Release ${VER} already exists — updating notes and uploading assets (--clobber)..."
    gh release edit "${VER}" --repo "${REPO}" --title "mCanvas ${VER}" --notes-file "${NOTES_FILE}" --latest
    gh release upload "${VER}" "${ASSETS[@]}" --repo "${REPO}" --clobber
else
    gh release create "${VER}" "${ASSETS[@]}" \
        --repo "${REPO}" \
        --title "mCanvas ${VER}" \
        --notes-file "${NOTES_FILE}" \
        --latest
fi

echo ""
echo "Release published: https://github.com/${REPO}/releases/tag/${VER}"
