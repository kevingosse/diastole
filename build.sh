#!/bin/sh
# Builds everything into build/, on macOS and Linux. Extra arguments go to "cmake --build", for example:
#   ./build.sh --target diastole
set -e
root=$(cd "$(dirname "$0")" && pwd)
build=${DIASTOLE_BUILD:-$root/build}
[ -d "$root/kit/node_modules" ] || npm ci --prefix "$root/kit"
node "$root/toolchain/get.mjs"
[ -f "$build/CMakeCache.txt" ] || cmake -S "$root" -B "$build" -DCMAKE_BUILD_TYPE=Release
cmake --build "$build" --parallel "$@"
