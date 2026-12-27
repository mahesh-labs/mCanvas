#!/usr/bin/env bash
set -euo pipefail

# Build mCanvas for Android (arm64-v8a, x86_64, or both) using KDE's prebuilt Android deps.
# Automatically bootstraps portable JDK 17 + Android SDK 36 + NDK r27d (no root required).
# Usage:
#   ./build_android.sh              # builds arm64-v8a (phones & tablets)
#   ./build_android.sh x86_64       # builds x86_64 (emulators & Chromebooks)
#   ./build_android.sh all          # builds both arm64-v8a and x86_64
#   PACKAGE_TYPE=release ./build_android.sh arm64-v8a

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
KRITA_SRC="${ROOT_DIR}/krita"
TOOLS_DIR="${ROOT_DIR}/_android_tools"
SDK_DIR="${ANDROID_HOME:-${ROOT_DIR}/_android_sdk}"
WORK_ROOT="${ROOT_DIR}/_android_work"
OUT_DIR="${ROOT_DIR}/_packaging"
PACKAGE_TYPE="${PACKAGE_TYPE:-debug}"
NDK_VER="27.3.13750724"
TARGET_ARG="${1:-arm64-v8a}"

if [[ "${TARGET_ARG}" == "all" ]]; then
    ABIS=("arm64-v8a" "x86_64")
else
    ABIS=("${TARGET_ARG}")
fi

mkdir -p "${TOOLS_DIR}"

# 1. Auto-bootstrap portable Eclipse Temurin JDK 17 if system java is missing
if ! command -v java >/dev/null 2>&1; then
    JDK_DIR="${TOOLS_DIR}/jdk17"
    if [[ ! -x "${JDK_DIR}/bin/java" ]]; then
        echo "Downloading portable Eclipse Temurin JDK 17 into ${JDK_DIR}..."
        JDK_TAR="${TOOLS_DIR}/temurin17.tar.gz"
        curl -fsSL "https://api.adoptium.net/v3/binary/latest/17/ga/linux/x64/jdk/hotspot/normal/eclipse" -o "${JDK_TAR}"
        rm -rf "${JDK_DIR}"
        mkdir -p "${JDK_DIR}"
        tar -xzf "${JDK_TAR}" -C "${JDK_DIR}" --strip-components=1
        rm -f "${JDK_TAR}"
    fi
    export JAVA_HOME="${JDK_DIR}"
    export PATH="${JAVA_HOME}/bin:${PATH}"
fi
java -version

# 2. Auto-bootstrap Android SDK + NDK if missing
SDKMANAGER="${SDK_DIR}/cmdline-tools/latest/bin/sdkmanager"
if [[ ! -x "${SDKMANAGER}" ]]; then
    echo "Downloading Android command-line tools into ${SDK_DIR}..."
    mkdir -p "${SDK_DIR}/cmdline-tools"
    CMDLINE_ZIP="${SDK_DIR}/commandlinetools-linux.zip"
    curl -fsSL "https://dl.google.com/android/repository/commandlinetools-linux-13114758_latest.zip" -o "${CMDLINE_ZIP}"
    unzip -q -o "${CMDLINE_ZIP}" -d "${SDK_DIR}/cmdline-tools"
    rm -rf "${SDK_DIR}/cmdline-tools/latest"
    mv "${SDK_DIR}/cmdline-tools/cmdline-tools" "${SDK_DIR}/cmdline-tools/latest"
    rm -f "${CMDLINE_ZIP}"
fi

export ANDROID_HOME="${SDK_DIR}"
export ANDROID_SDK_ROOT="${SDK_DIR}"
export KDECI_ANDROID_SDK_ROOT="${SDK_DIR}"
export KDECI_ANDROID_NDK_ROOT="${SDK_DIR}/ndk/${NDK_VER}"
export PATH="${SDK_DIR}/platform-tools:${PATH}"

if [[ ! -d "${KDECI_ANDROID_NDK_ROOT}" || ! -d "${SDK_DIR}/platforms/android-36" || ! -d "${SDK_DIR}/build-tools/30.0.3" ]]; then
    echo "Installing Android SDK 36, Build-Tools 30.0.3 + 36.0.0 & NDK ${NDK_VER}..."
    yes | "${SDKMANAGER}" --sdk_root="${SDK_DIR}" --licenses >/dev/null || true
    "${SDKMANAGER}" --sdk_root="${SDK_DIR}" \
        "platform-tools" \
        "platforms;android-36" \
        "build-tools;30.0.3" \
        "build-tools;36.0.0" \
        "ndk;${NDK_VER}"
fi

# 3. Fetch KDE Krita Android dependency management scripts + venv (outside krita/ source tree!)
if [[ ! -d "${TOOLS_DIR}/krita-deps-management" ]]; then
    git clone --depth=1 -b master https://invent.kde.org/packaging/krita-deps-management.git "${TOOLS_DIR}/krita-deps-management"
fi
if [[ ! -d "${TOOLS_DIR}/krita-deps-management/ci-utilities" ]]; then
    git clone --depth=1 https://invent.kde.org/packaging/krita-ci-utilities.git "${TOOLS_DIR}/krita-deps-management/ci-utilities"
fi
if [[ ! -d "${TOOLS_DIR}/venv" ]]; then
    python3 -m venv "${TOOLS_DIR}/venv"
    "${TOOLS_DIR}/venv/bin/pip" install --upgrade pip
    "${TOOLS_DIR}/venv/bin/pip" install -r "${TOOLS_DIR}/krita-deps-management/requirements.txt"
fi

# Preserve original krita/.kde-ci.yml
KDE_CI_BAK="$(mktemp)"
cp "${KRITA_SRC}/.kde-ci.yml" "${KDE_CI_BAK}"
cleanup() {
    if [[ -f "${KDE_CI_BAK}" ]]; then
        cp "${KDE_CI_BAK}" "${KRITA_SRC}/.kde-ci.yml"
        rm -f "${KDE_CI_BAK}"
    fi
}
trap cleanup EXIT

# 4. Build & package each requested ABI
mkdir -p "${OUT_DIR}"

for ABI in "${ABIS[@]}"; do
    echo "============================================================"
    echo " Building mCanvas Android APK for ABI: ${ABI} (${PACKAGE_TYPE})"
    echo "============================================================"

    export KDECI_ANDROID_ABI="${ABI}"
    export KDECI_PACKAGE_PROJECT="teams/ci-artifacts/krita-android-${ABI}"
    export KDECI_BUILD_TYPE="Release"
    export KDECI_GITLAB_SERVER="https://invent.kde.org/"
    export KDECI_REPO_METADATA_PATH="${TOOLS_DIR}/krita-deps-management/repo-metadata"
    export KDECI_COMPRESS_PACKAGES_ON_DOWNLOAD="False"
    export KDECI_SKIP_ECM_ANDROID_TOOLCHAIN="True"
    export KDECI_CACHE_PATH="${WORK_ROOT}/${ABI}/cache"
    export KDECI_CC_CACHE="${WORK_ROOT}/${ABI}/ccache"
    export KDECI_WORKDIR_PATH="${WORK_ROOT}/${ABI}"
    export CMAKE_TOOLCHAIN_FILE="${TOOLS_DIR}/krita-deps-management/tools/android-toolchain-krita.cmake"
    export KDECI_EXTRA_CMAKE_ARGS="-DHIDE_SAFE_ASSERTS=ON -DBUILD_TESTING=OFF -DKRITA_DEVS=OFF -DGETTEXT_MSGFMT_EXECUTABLE=/usr/bin/msgfmt -DGETTEXT_MSGMERGE_EXECUTABLE=/usr/bin/msgmerge"
    export KRITACI_ANDROID_PACKAGE_TYPE="${PACKAGE_TYPE}"
    export CI_COMMIT_SHORT_SHA="$(git -C "${ROOT_DIR}" rev-parse --short HEAD)"

    mkdir -p "${KDECI_WORKDIR_PATH}" "${KDECI_CACHE_PATH}" "${KDECI_CC_CACHE}"

    (
        cd "${KRITA_SRC}"
        # shellcheck disable=SC1091
        source "${TOOLS_DIR}/venv/bin/activate"
        unset VIRTUAL_ENV

        python3 -u "${TOOLS_DIR}/krita-deps-management/tools/replace-branch-in-seed-file.py" \
            "${TOOLS_DIR}/krita-deps-management/latest/krita-deps.yml" \
            -p -o "${WORK_ROOT}/branch-corrected-deps.yml" -d master
        python3 -u "${TOOLS_DIR}/krita-deps-management/tools/generate-deps-file.py" \
            -s "${WORK_ROOT}/branch-corrected-deps.yml" -o "${KRITA_SRC}/.kde-ci.yml"
        sed -i '/^PostInstallScripts:/,+1d' "${KRITA_SRC}/.kde-ci.yml"

        python3 -u "${TOOLS_DIR}/krita-deps-management/ci-utilities/run-ci-build.py" \
            --project krita \
            --branch main \
            --platform "Android/${ABI}/Qt5/Shared" \
            --only-build \
            --skip-publishing

        # Guard against qmlimportscanner segfault when walking large source trees
        QML_SCANNER="${KDECI_WORKDIR_PATH}/krita/_install/bin/qmlimportscanner"
        if [[ -x "${QML_SCANNER}" && ! -x "${QML_SCANNER}.real" ]]; then
            if ! "${QML_SCANNER}" -rootPath "${KRITA_SRC}" -importPath "${KDECI_WORKDIR_PATH}/krita/_install/qml" >/dev/null 2>&1; then
                echo "## WARNING: qmlimportscanner crashed scanning full source tree; installing scoped QML wrapper"
                mv "${QML_SCANNER}" "${QML_SCANNER}.real"
                cat <<WRAPPER > "${QML_SCANNER}"
#!/usr/bin/env bash
REAL_BIN="\$(dirname "\$0")/qmlimportscanner.real"
IMPORT_PATH="${KDECI_WORKDIR_PATH}/krita/_install/qml"
SRC_ROOT="${KRITA_SRC}"
OUT=\$("\${REAL_BIN}" -rootPath "\${SRC_ROOT}/qmlmodules" -rootPath "\${SRC_ROOT}/plugins/dockers/textproperties/qml" -rootPath "\${SRC_ROOT}/plugins/tools/svgtexttool" -importPath "\${IMPORT_PATH}" 2>/dev/null)
if [[ \$? -eq 0 && -n "\${OUT}" ]]; then
    printf '%s\n' "\${OUT}"
    exit 0
fi
cat <<JSON
[
  {"classname":"QtQuick2Plugin","name":"QtQuick","path":"\${IMPORT_PATH}/QtQuick.2","plugin":"qtquick2plugin","relativePath":"QtQuick.2","type":"module","version":"2.15"},
  {"classname":"QtQuickControls2Plugin","name":"QtQuick.Controls","path":"\${IMPORT_PATH}/QtQuick/Controls.2","plugin":"qtquickcontrols2plugin","relativePath":"QtQuick/Controls.2","type":"module","version":"2.15"},
  {"classname":"QtQuickLayoutsPlugin","name":"QtQuick.Layouts","path":"\${IMPORT_PATH}/QtQuick/Layouts","plugin":"qquicklayoutsplugin","relativePath":"QtQuick/Layouts","type":"module","version":"2.15"},
  {"classname":"QtQuick2WindowPlugin","name":"QtQuick.Window","path":"\${IMPORT_PATH}/QtQuick/Window.2","plugin":"windowplugin","relativePath":"QtQuick/Window.2","type":"module","version":"2.15"},
  {"classname":"QtQuickTemplates2Plugin","name":"QtQuick.Templates","path":"\${IMPORT_PATH}/QtQuick/Templates.2","plugin":"qtquicktemplates2plugin","relativePath":"QtQuick/Templates.2","type":"module","version":"2.15"},
  {"classname":"QtGraphicalEffectsPlugin","name":"QtGraphicalEffects","path":"\${IMPORT_PATH}/QtGraphicalEffects","plugin":"qtgraphicaleffectsplugin","relativePath":"QtGraphicalEffects","type":"module","version":"1.15"}
]
JSON
WRAPPER
                chmod +x "${QML_SCANNER}"
            fi
        fi

        unset LD_LIBRARY_PATH
        python3 -u "${KRITA_SRC}/build-tools/ci-scripts/build-android-package.py"
    )

    APK_SRC=$(ls "${KDECI_WORKDIR_PATH}/krita/_packaging/"*.apk | head -n 1)
    APK_DEST="${OUT_DIR}/mCanvas-android-${ABI}-test.apk"
    cp -v "${APK_SRC}" "${APK_DEST}"
done

echo ""
echo "Android APK(s) ready in: ${OUT_DIR}/"
ls -lh "${OUT_DIR}/"*.apk
echo ""
echo "Install on a connected Android device with:"
echo "  ${SDK_DIR}/platform-tools/adb install -r \"${OUT_DIR}/mCanvas-android-arm64-v8a-test.apk\""
