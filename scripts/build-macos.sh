#!/bin/bash
set -euo pipefail

echo "═══════════════════════════════════════"
echo "  P2P Messenger — macOS Native Build"
echo "═══════════════════════════════════════"

install_if_missing() {
    if ! brew list "$1" &>/dev/null; then
        echo "⚠️  Installing $1..."
        brew install "$1"
    fi
    echo "✅ $1"
}

echo ""
install_if_missing cmake
install_if_missing libsodium
install_if_missing sqlite
install_if_missing qt@6

QT_PREFIX="$(brew --prefix qt@6)"
ROOT_DIR="$(pwd)"

# ── Convert icon.png → AppIcon.icns ──────────────────────────────────────────
ICON_PNG="${ROOT_DIR}/resources/icon.png"
ICON_ICNS="${ROOT_DIR}/resources/AppIcon.icns"
if [ -f "${ICON_PNG}" ] && [ ! -f "${ICON_ICNS}" ]; then
    echo "🎨 Converting icon.png → AppIcon.icns …"
    ICONSET_TMP="$(mktemp -d)/AppIcon.iconset"
    mkdir -p "${ICONSET_TMP}"
    for SIZE in 16 32 64 128 256 512; do
        SIZE2=$((SIZE * 2))
        /usr/bin/sips -z ${SIZE} ${SIZE}     "${ICON_PNG}" --out "${ICONSET_TMP}/icon_${SIZE}x${SIZE}.png"     >/dev/null 2>&1
        /usr/bin/sips -z ${SIZE2} ${SIZE2}   "${ICON_PNG}" --out "${ICONSET_TMP}/icon_${SIZE}x${SIZE}@2x.png" >/dev/null 2>&1
    done
    /usr/bin/iconutil -c icns "${ICONSET_TMP}" -o "${ICON_ICNS}"
    echo "✅ AppIcon.icns created"
elif [ -f "${ICON_ICNS}" ]; then
    echo "✅ AppIcon.icns already exists"
else
    echo "⚠️  resources/icon.png not found — skipping icon conversion"
fi
echo ""

BUILD_TYPE="${1:-Release}"
ARCH="${2:-$(uname -m)}"
BUILD_TYPE_LOWER="$(echo "${BUILD_TYPE}" | tr '[:upper:]' '[:lower:]')"
BUILD_DIR="build/macos-${ARCH}-${BUILD_TYPE_LOWER}"
BUILD_DIR_ABS="${ROOT_DIR}/${BUILD_DIR}"
INSTALL_DIR="${BUILD_DIR_ABS}/bundle"

echo ""
echo "Arch:  ${ARCH}"
echo "Build: ${BUILD_TYPE}"
echo "Qt:    ${QT_PREFIX}"
echo ""

mkdir -p "${BUILD_DIR_ABS}"
cd "${BUILD_DIR_ABS}"

cmake ../.. \
    -DCMAKE_BUILD_TYPE="${BUILD_TYPE}" \
    -DCMAKE_OSX_ARCHITECTURES="${ARCH}" \
    -DCMAKE_PREFIX_PATH="${QT_PREFIX}" \
    -DCMAKE_INSTALL_PREFIX="${INSTALL_DIR}" \
    -DCMAKE_EXPORT_COMPILE_COMMANDS=ON

cmake --build . -j "$(sysctl -n hw.ncpu)"
cmake --install .

APP_PATH="${INSTALL_DIR}/P2PMessenger.app"
APP_BIN="${APP_PATH}/Contents/MacOS/P2PMessenger"

echo ""
echo "Preparing ${APP_PATH} ..."

MACDEPLOYQT="${QT_PREFIX}/bin/macdeployqt"
if [ -x "${MACDEPLOYQT}" ] && [ -d "${APP_PATH}" ]; then
    "${MACDEPLOYQT}" "${APP_PATH}" -verbose=0 -no-strip || true
    echo "✅ Qt frameworks bundled"
fi

SODIUM_LIBDIR="$(pkg-config --variable=libdir libsodium)"
SODIUM_LIB="${SODIUM_LIBDIR}/libsodium.dylib"
if [ -f "${SODIUM_LIB}" ] && [ -f "${APP_BIN}" ]; then
    mkdir -p "${APP_PATH}/Contents/Frameworks"
    SODIUM_REAL="$(realpath "${SODIUM_LIB}")"
    SODIUM_BASE="$(basename "${SODIUM_REAL}")"
    cp -f "${SODIUM_REAL}" "${APP_PATH}/Contents/Frameworks/"
    install_name_tool -add_rpath "@executable_path/../Frameworks" "${APP_BIN}" 2>/dev/null || true
    install_name_tool -change "${SODIUM_REAL}" "@executable_path/../Frameworks/${SODIUM_BASE}" "${APP_BIN}" 2>/dev/null || true
    install_name_tool -change "${SODIUM_LIBDIR}/libsodium.26.dylib" "@executable_path/../Frameworks/libsodium.26.dylib" "${APP_BIN}" 2>/dev/null || true
    echo "✅ libsodium bundled"
fi

if command -v codesign >/dev/null 2>&1 && [ -d "${APP_PATH}" ]; then
    codesign --force --deep --sign - "${APP_PATH}" 2>/dev/null || true
    echo "✅ ad-hoc signed"
fi

echo ""
echo "═══════════════════════════════════════"
echo "  ✅ Build complete!"
echo ""
echo "  Run directly:"
echo "    ./${BUILD_DIR}/P2PMessenger"
echo ""
echo "  Run as app:"
echo "    open ./${BUILD_DIR}/bundle/P2PMessenger.app"
echo "═══════════════════════════════════════"