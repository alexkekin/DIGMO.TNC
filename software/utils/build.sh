#!/bin/sh
# Builds the digmo utility inside the ax25-fw-dev image: unit tests, static Linux binary,
# Windows binary (mingw-w64). Run from anywhere:  sh software/utils/build.sh
# Output: software/utils/bin/linux/digmo and software/utils/bin/windows/digmo.exe
set -e
if [ -z "$DIGMO_IN_CONTAINER" ]; then
    root=$(cd "$(dirname "$0")/../.." && pwd)
    case "$(uname -s)" in
        MINGW*|MSYS*|CYGWIN*) root=$(cd "$root" && pwd -W) ;;
    esac
    MSYS_NO_PATHCONV=1 exec docker run --rm -e DIGMO_IN_CONTAINER=1 -v "$root:/workspace" \
        -w /workspace/software/utils ax25-fw-dev sh build.sh
fi
rm -rf build/tests build/linux build/win
cmake -S . -B build/tests -DDIGMO_TESTS=ON
cmake --build build/tests -j8
ctest --test-dir build/tests --output-on-failure
cmake -S . -B build/linux -DCMAKE_BUILD_TYPE=Release
cmake --build build/linux -j8
cmake -S . -B build/win -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE=/workspace/software/utils/cmake/mingw-w64-x86_64.cmake
cmake --build build/win -j8
mkdir -p bin/linux bin/windows
cp build/linux/digmo bin/linux/digmo
cp build/win/digmo.exe bin/windows/digmo.exe
file bin/linux/digmo bin/windows/digmo.exe
