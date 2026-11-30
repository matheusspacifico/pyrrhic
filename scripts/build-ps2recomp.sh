#!/usr/bin/env bash
# Build PS2Recomp's host tools (recompiler, analyzer, PC runtime, tests) into build/ps2recomp.
#   scripts/build-ps2recomp.sh [--test]
set -euo pipefail
ROOT="$(git rev-parse --show-toplevel)"
BUILD="$ROOT/build/ps2recomp"

# "-include cstring": upstream's code_generator_tests.cpp uses std::memcpy without including
# <cstring>, which fails on GCC 13. Forced include avoids patching the submodule.
cmake -S "$ROOT/tools/PS2Recomp" -B "$BUILD" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_FLAGS=-msse4.1 \
    -DCMAKE_CXX_FLAGS="-msse4.1 -include cstring" \
    -DPS2X_BUILD_STUDIO=OFF \
    -DPS2X_ENABLE_SCCACHE=OFF
cmake --build "$BUILD" -j"$(nproc)"

if [ "${1:-}" = "--test" ]; then
    # One test reads headers by relative path, so the suite must run from the PS2Recomp root.
    cd "$ROOT/tools/PS2Recomp"
    "$BUILD/ps2xTest/ps2x_tests" >"$ROOT/build/ps2x_tests.log" 2>&1 || true
    tail -5 "$ROOT/build/ps2x_tests.log"
    grep -q '^Failed: 0$' "$ROOT/build/ps2x_tests.log"
fi
