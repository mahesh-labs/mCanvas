#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SRC_DIR="${ROOT_DIR}/krita"
BUILD_DIR="${ROOT_DIR}/b_krita"
INSTALL_DIR="${ROOT_DIR}/_install_app"
BUILD_TYPE="${BUILD_TYPE:-RelWithDebInfo}"
JOBS="${JOBS:-$(nproc)}"

CMAKE_ARGS=(
    -S "${SRC_DIR}"
    -B "${BUILD_DIR}"
    -G Ninja
    -DCMAKE_INSTALL_PREFIX="${INSTALL_DIR}"
    -DCMAKE_BUILD_TYPE="${BUILD_TYPE}"
    -DBUILD_WITH_QT6=ON
    -DALLOW_UNSTABLE=QT6
    -DBRANDING=default
    -DBUILD_TESTING=OFF
    -DKRITA_DEVS=OFF
)

if command -v ccache >/dev/null 2>&1; then
    CMAKE_ARGS+=(-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache)
fi

if [[ "${1:-}" == "--clean" ]]; then
    echo "Cleaning ${BUILD_DIR}..."
    rm -rf "${BUILD_DIR}"
    shift
fi

echo "Configuring mCanvas (Krita 6 / Qt6)..."
cmake "${CMAKE_ARGS[@]}" "$@"

echo "Building and installing mCanvas with ${JOBS} parallel jobs..."
cmake --build "${BUILD_DIR}" --target install -j "${JOBS}"

if [[ -x "${INSTALL_DIR}/bin/krita" ]]; then
    rm -f "${INSTALL_DIR}/bin/mCanvas"
    ln -f "${INSTALL_DIR}/bin/krita" "${INSTALL_DIR}/bin/mCanvas"
fi

rm -f "${INSTALL_DIR}/share/applications/org.kde.krita.desktop"
if [[ -f "${HOME}/.local/share/applications/org.mcanvas.app.desktop" ]]; then
    mkdir -p "${INSTALL_DIR}/share/applications"
    cp "${HOME}/.local/share/applications/org.mcanvas.app.desktop" "${INSTALL_DIR}/share/applications/org.mcanvas.app.desktop"
fi

echo "Build complete! Launch with: ${ROOT_DIR}/run_mCanvas.sh"
