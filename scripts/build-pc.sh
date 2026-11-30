#!/usr/bin/env bash
set -euo pipefail
ROOT="$(git rev-parse --show-toplevel)"
BUILD="${BUILD_DIR:-$ROOT/build/pc}"
JOBS="${JOBS:-$(nproc)}"

DEPS="$ROOT/build/ps2recomp/_deps"
REUSE=()
[ -d "$DEPS/raylib-src" ] && REUSE+=("-DFETCHCONTENT_SOURCE_DIR_RAYLIB=$DEPS/raylib-src")

cmake -S "$ROOT/src/platform/pc" -B "$BUILD" -G Ninja \
    -DCMAKE_BUILD_TYPE="${BUILD_TYPE:-Release}" \
    "${REUSE[@]}" "$@"

START=$(date +%s)
cmake --build "$BUILD" -j"$JOBS" ${TARGET:+--target "$TARGET"} 2>&1 | tee "$BUILD/build.log" | grep -E '^\[[0-9]+/[0-9]+\]|error|Error|FAILED|warning: unused' | \
    awk 'NR % 50 == 1 || /rror|FAILED/' || true
STATUS=${PIPESTATUS[0]}
END=$(date +%s)
echo "build: exit $STATUS, $((END - START)) s wall, $JOBS jobs" | tee -a "$BUILD/build.log"
[ "$STATUS" -eq 0 ] && ls -l "$BUILD/${TARGET:-pyrrhic_pc}"
exit "$STATUS"
