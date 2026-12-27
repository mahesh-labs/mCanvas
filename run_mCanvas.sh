#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
INSTALL_DIR="${ROOT_DIR}/_install_app"

if [[ ! -x "${INSTALL_DIR}/bin/mCanvas" && -x "${INSTALL_DIR}/bin/krita" ]]; then
    ln -f "${INSTALL_DIR}/bin/krita" "${INSTALL_DIR}/bin/mCanvas"
fi

if [[ ! -x "${INSTALL_DIR}/bin/mCanvas" ]]; then
    echo "mCanvas is not built yet. Run ./build.sh first." >&2
    exit 1
fi

export LD_LIBRARY_PATH="${INSTALL_DIR}/lib:${INSTALL_DIR}/lib64${LD_LIBRARY_PATH:+:${LD_LIBRARY_PATH}}"
export XDG_DATA_DIRS="${INSTALL_DIR}/share:${XDG_DATA_DIRS:-/usr/local/share:/usr/share}"
export XDG_CONFIG_DIRS="${INSTALL_DIR}/etc/xdg:${XDG_CONFIG_DIRS:-/etc/xdg}"
export QT_PLUGIN_PATH="${INSTALL_DIR}/lib/plugins:${INSTALL_DIR}/lib64/plugins${QT_PLUGIN_PATH:+:${QT_PLUGIN_PATH}}"
export QML2_IMPORT_PATH="${INSTALL_DIR}/lib/qml:${INSTALL_DIR}/lib64/qml${QML2_IMPORT_PATH:+:${QML2_IMPORT_PATH}}"
export QT_QUICK_CONTROLS_STYLE_PATH="${INSTALL_DIR}/lib/qml/QtQuick/Controls.2${QT_QUICK_CONTROLS_STYLE_PATH:+:${QT_QUICK_CONTROLS_STYLE_PATH}}"

PY_VER="$(python3 -c 'import sys; print(f"{sys.version_info.major}.{sys.version_info.minor}")')"
export PYTHONPATH="${INSTALL_DIR}/lib/python${PY_VER}/site-packages:${INSTALL_DIR}/lib/krita-python-libs${PYTHONPATH:+:${PYTHONPATH}}"

exec "${INSTALL_DIR}/bin/mCanvas" "$@"
