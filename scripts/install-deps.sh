#!/bin/bash
set -euo pipefail

echo "═══════════════════════════════════════"
echo "  P2P Messenger — Install All Dependencies (macOS)"
echo "═══════════════════════════════════════"

if ! command -v brew &>/dev/null; then
    echo "Installing Homebrew..."
    /bin/bash -c "$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)"
fi

echo ""
echo "Installing build tools..."
brew install cmake pkg-config

echo ""
echo "Installing native dependencies..."
brew install libsodium sqlite qt@6

echo ""
echo "Installing cross-compilers..."
echo "  [1/2] MinGW-w64 (Windows)..."
brew install mingw-w64 || echo "⚠️  MinGW install failed (optional)"

echo "  [2/2] Docker (Linux/Windows/Android)..."
if ! command -v docker &>/dev/null; then
    echo "  Docker not installed."
    echo "  Install from: https://docs.docker.com/desktop/install/mac-install/"
fi

echo ""
echo "Android NDK..."
if [ ! -d "$HOME/Library/Android/sdk/ndk" ]; then
    echo "  Not found. Install via:"
    echo "    1. Android Studio → SDK Manager → SDK Tools → NDK"
    echo "    2. Or: brew install --cask android-commandlinetools"
    echo "       sdkmanager 'ndk;27.0.12077973'"
else
    echo "  ✅ Found: $HOME/Library/Android/sdk/ndk"
fi

echo ""
echo "Qt for Android..."
QT_ANDROID_FOUND=false
for d in "$HOME"/Qt/*/android_arm64_v8a; do
    if [ -d "$d" ]; then
        echo "  ✅ Found: $d"
        QT_ANDROID_FOUND=true
        break
    fi
done
if [ "$QT_ANDROID_FOUND" = false ]; then
    echo "  Not found. Install via Qt Maintenance Tool → Qt 6.x → Android"
fi

echo ""
echo "═══════════════════════════════════════"
echo "  ✅ Dependencies installed!"
echo ""
echo "  Build commands:"
echo "    macOS:   ./scripts/build-macos.sh"
echo "    Linux:   ./scripts/build-linux-docker.sh"
echo "    Windows: ./scripts/build-windows.sh"
echo "    Android: ./scripts/build-android.sh"
echo "    All:     ./scripts/build-all.sh"
echo "═══════════════════════════════════════"