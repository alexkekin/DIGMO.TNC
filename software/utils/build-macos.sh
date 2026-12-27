#!/bin/sh
# Builds the digmo utility on macOS: unit tests, then a universal (arm64 + x86_64) binary
# for macOS 11 or newer. Run on a Mac from anywhere:  sh software/utils/build-macos.sh
# Output: software/utils/build/macos/digmo (not committed to git)
set -e
cd "$(dirname "$0")"

if [ "$(uname -s)" != "Darwin" ]; then
    echo "build-macos.sh runs on macOS only; on Linux or Windows use build.sh" >&2
    exit 1
fi
if ! xcode-select -p >/dev/null 2>&1; then
    echo "Xcode Command Line Tools are missing. Install them with:" >&2
    echo "    xcode-select --install" >&2
    exit 1
fi
if ! command -v cmake >/dev/null 2>&1; then
    echo "CMake is missing. Install it with Homebrew:" >&2
    echo "    brew install cmake" >&2
    echo "or download the installer from https://cmake.org/download/" >&2
    exit 1
fi

jobs=$(sysctl -n hw.ncpu 2>/dev/null || echo 4)
rm -rf build/macos-tests build/macos

echo "== unit tests"
cmake -S . -B build/macos-tests -DDIGMO_TESTS=ON
cmake --build build/macos-tests -j "$jobs"
ctest --test-dir build/macos-tests --output-on-failure

echo "== universal release binary"
cmake -S . -B build/macos -DCMAKE_BUILD_TYPE=Release
cmake --build build/macos -j "$jobs"
lipo -info build/macos/digmo
build/macos/digmo --version

echo
echo "Done: $(pwd)/build/macos/digmo"
echo "Copy it to a directory in your PATH to use it as 'digmo', for example:"
echo "    sudo mkdir -p /usr/local/bin && sudo cp build/macos/digmo /usr/local/bin/"
