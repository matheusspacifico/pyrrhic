#!/usr/bin/env bash
# Build the PC runner (generated/recomp + PS2Recomp's ps2_runtime) into build/pc.
#   scripts/build-pc.sh [extra cmake -D options]
# Env: BUILD_DIR (default build/pc), BUILD_TYPE (default Release), JOBS (default nproc).
# The build log with wall-clock time goes to <BUILD_DIR>/build.log.
set -euo pipefail
ROOT="$(git rev-parse --show-toplevel)"
BUILD="${BUILD_DIR:-$ROOT/build/pc}"
JOBS="${JOBS:-$(nproc)}"

# Reuse the third-party sources already fetched by scripts/build-ps2recomp.sh, if present.
DEPS="$ROOT/build/ps2recomp/_deps"
REUSE=()
[ -d "$DEPS/raylib-src" ] && REUSE+=("-DFETCHCONTENT_SOURCE_DIR_RAYLIB=$DEPS/raylib-src")

cmake -S "$ROOT/src/platform/pc" -B "$BUILD" -G Ninja \
    -DCMAKE_BUILD_TYPE="${BUILD_TYPE:-Release}" \
    "${REUSE[@]}" "$@"

START=$(date +%s)
cmake --build "$BUILD" -j"$JOBS" 2>&1 | tee "$BUILD/build.log" | grep -E '^\[[0-9]+/[0-9]+\]|error|Error|FAILED|warning: unused' | \
    awk 'NR % 50 == 1 || /rror|FAILED/' || true
STATUS=${PIPESTATUS[0]}
END=$(date +%s)
echo "build: exit $STATUS, $((END - START)) s wall, $JOBS jobs" | tee -a "$BUILD/build.log"
[ "$STATUS" -eq 0 ] && ls -l "$BUILD/pyrrhic_pc"
exit "$STATUS"
