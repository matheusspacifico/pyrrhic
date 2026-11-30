#!/usr/bin/env bash
set -euo pipefail
ROOT="$(git rev-parse --show-toplevel)"
BUILD="${BUILD_DIR:-$ROOT/build/3ds}"
JOBS="${JOBS:-$(nproc)}"
export DEVKITPRO="${DEVKITPRO:-/opt/devkitpro}"
export DEVKITARM="${DEVKITARM:-$DEVKITPRO/devkitARM}"

cmake -S "$ROOT/src/platform/3ds" -B "$BUILD" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$DEVKITPRO/cmake/3DS.cmake" \
    -DCMAKE_BUILD_TYPE=Release "$@" > "$BUILD.configure.log" 2>&1 || { tail -20 "$BUILD.configure.log"; exit 1; }

START=$(date +%s)
set +e
cmake --build "$BUILD" -j"$JOBS" > "$BUILD/build.log" 2>&1
STATUS=$?
set -e
END=$(date +%s)
grep -E 'error|FAILED|undefined reference' "$BUILD/build.log" | head -20 || true
echo "build: exit $STATUS, $((END - START)) s wall, $JOBS jobs" | tee -a "$BUILD/build.log"
if [ "$STATUS" -eq 0 ]; then
    ls -l "$BUILD"/pyrrhic-bench.3dsx
    "$DEVKITARM/bin/arm-none-eabi-size" "$BUILD"/pyrrhic-bench.elf
fi
exit "$STATUS"
