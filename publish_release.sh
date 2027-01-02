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

# macOS DMG (only included if freshly built for this exact version)
copy_if_exists "${PKG_DIR}/mCanvas-macos-${VER}.dmg" "mCanvas-macos-${VER}.dmg"

echo "==> Generating SHA256SUMS.txt..."
(
    cd "${REL_DIR}"
    sha256sum mCanvas-* > SHA256SUMS.txt
)
cat "${REL_DIR}/SHA256SUMS.txt"

NOTES_FILE="${REL_DIR}/RELEASE_NOTES.md"
cat > "${NOTES_FILE}" <<EOF
# mCanvas ${VER} — Sketchbook Studio

The full power of Krita, rebuilt with a clean, minimal, touch-friendly UI — now featuring **Sketchbook Studio**.

## What's New in ${VER}
- **Sketchbook Studio (\`+ New Sketchbook\`):** Bind your artworks, sketches, animated GIFs, videos, and notes into tactile physical Moleskine-style sketchbooks displayed right alongside your artworks as 3D closed book cards on the Landing Page.
- **True 3D Perspective Page Turns & Physical Cover Opening:** Projective 3D trapezoid turning leaves with curved paper lighting, sweeping cast shadows, and a spine-gliding 3D hardcover opening across all 4 flip directions (\`Right → Left\`, \`Left → Right\`, \`Bottom → Top\`, \`Top → Bottom\`) plus Single-Page and Two-Page Spread modes.
- **Seamless Paper Blend & Freeform Spread Editing:** One-click **Multiply Paper** blend lets white-background sketches sit seamlessly inside textured paper grain. Target either side of a spread (\`Left · P1 | Right · P2\`), drag artworks unclipped across the spine, or move items to any page in one click.
- **Custom Covers, Page Sizes & Live Media:** Design covers with custom colors, framed artwork, embossed serif/sans/mono typography, elastic band, and silk ribbon bookmark; edit page sizes, layout, paper color, and flip direction anytime; play animated GIFs & videos directly on sketchbook pages.
- **300 DPI PDF & Interactive 3D Web Flipbook Export:** Export print-ready PDFs or self-contained HTML5 3D spine-hinged web flipbooks you can open in any browser or host online.

## Core Studio Features
- **Minimal Studio HUD:** Icon-only floating capsules that drag & snap anywhere along any screen border with automatic horizontal/vertical orientation.
- **Active-Layer Animation Studio:** Bottom Animation Drawer with **Timeline ↔ Curves** switching, unified vertically resizable height, active-layer-only view, frame thumbnails, and Clip Studio–style canvas shortcuts.
- **Custom Themes, Auto-Save & In-App Updates:** Obsidian Dark, Pure OLED Black, and Studio Light themes, custom accent color & corner radius, background auto-save, and built-in release update notifications.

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
