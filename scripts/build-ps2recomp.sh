#!/usr/bin/env bash
set -euo pipefail
ROOT="$(git rev-parse --show-toplevel)"
BUILD="$ROOT/build/ps2recomp"

cmake -S "$ROOT/tools/PS2Recomp" -B "$BUILD" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_FLAGS=-msse4.1 \
    -DCMAKE_CXX_FLAGS="-msse4.1 -include cstring" \
    -DPS2X_BUILD_STUDIO=OFF \
    -DPS2X_ENABLE_SCCACHE=OFF
cmake --build "$BUILD" -j"$(nproc)"

if [ "${1:-}" = "--test" ]; then
    cd "$ROOT/tools/PS2Recomp"
    "$BUILD/ps2xTest/ps2x_tests" >"$ROOT/build/ps2x_tests.log" 2>&1 || true
    tail -5 "$ROOT/build/ps2x_tests.log"
    grep -q '^Failed: 0$' "$ROOT/build/ps2x_tests.log"
fi
