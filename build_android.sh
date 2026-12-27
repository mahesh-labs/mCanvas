#!/usr/bin/env bash
set -euo pipefail

# Build mCanvas for Android (arm64-v8a, x86_64, or both) using KDE's prebuilt Android deps.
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

# 1. Verify JDK 17+
if ! command -v java >/dev/null 2>&1; then
    echo "ERROR: Java (JDK 17) is not installed."
    echo "Install on CachyOS/Arch: sudo pacman -S jdk17-openjdk android-tools"
    exit 1
fi

# 2. Auto-bootstrap Android SDK + NDK if missing
SDKMANAGER="${SDK_DIR}/cmdline-tools/latest/bin/sdkmanager"
if [[ ! -x "${SDKMANAGER}" ]]; then
    echo "Downloading Android command-line tools into ${SDK_DIR}..."
    mkdir -p "${SDK_DIR}/cmdline-tools"
    CMDLINE_ZIP="${SDK_DIR}/commandlinetools-linux.zip"
    curl -fsSL "https://dl.google.com/android/repository/commandlinetools-linux-11076708_latest.zip" -o "${CMDLINE_ZIP}"
    unzip -q -o "${CMDLINE_ZIP}" -d "${SDK_DIR}/cmdline-tools"
    rm -rf "${SDK_DIR}/cmdline-tools/latest"
    mv "${SDK_DIR}/cmdline-tools/cmdline-tools" "${SDK_DIR}/cmdline-tools/latest"
    rm -f "${CMDLINE_ZIP}"
fi

export ANDROID_HOME="${SDK_DIR}"
export ANDROID_SDK_ROOT="${SDK_DIR}"
export KDECI_ANDROID_SDK_ROOT="${SDK_DIR}"
export KDECI_ANDROID_NDK_ROOT="${SDK_DIR}/ndk/${NDK_VER}"

if [[ ! -d "${KDECI_ANDROID_NDK_ROOT}" || ! -d "${SDK_DIR}/platforms/android-36" ]]; then
    echo "Installing Android SDK 36, Build-Tools 36.0.0 & NDK ${NDK_VER}..."
    yes | "${SDKMANAGER}" --sdk_root="${SDK_DIR}" --licenses >/dev/null || true
    "${SDKMANAGER}" --sdk_root="${SDK_DIR}" \
        "platform-tools" \
        "platforms;android-36" \
        "build-tools;36.0.0" \
        "ndk;${NDK_VER}"
fi

# 3. Fetch KDE Krita Android dependency management scripts + venv
mkdir -p "${TOOLS_DIR}"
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
    export KDECI_EXTRA_CMAKE_ARGS="-DHIDE_SAFE_ASSERTS=ON -DBUILD_TESTING=OFF -DKRITA_DEVS=OFF"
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

        python3 -u "${TOOLS_DIR}/krita-deps-management/ci-utilities/run-ci-build.py" \
            --project krita \
            --branch main \
            --platform "Android/${ABI}/Qt5/Shared" \
            --only-build \
            --skip-publishing

        python3 -u "${KRITA_SRC}/build-tools/ci-scripts/build-android-package.py"
    )

    cp -v "${KDECI_WORKDIR_PATH}/krita/_packaging/"*.apk "${OUT_DIR}/"
done

echo ""
echo "Android APK(s) ready in: ${OUT_DIR}/"
ls -lh "${OUT_DIR}/"*.apk
echo ""
echo "Install on a connected Android device with:"
echo "  adb install -r \"${OUT_DIR}/\"mCanvas-arm64-v8a-*.apk"
