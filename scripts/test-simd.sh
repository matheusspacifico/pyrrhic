#!/usr/bin/env bash
# Check the scalar 128-bit implementation (src/simd/scalar128.h) against the host's real SSE
# intrinsics: same inputs through both, per-intrinsic checksums must match.
# Host only (x86-64 with SSE4.1). Output in build/test-simd/.
set -euo pipefail
ROOT="$(git rev-parse --show-toplevel)"
OUT="$ROOT/build/test-simd"
SRC="$ROOT/tests/simd/simd_ops.cpp"
mkdir -p "$OUT"

FAIL=0
for OPT in -O0 -O2 -Os; do
    g++ -std=gnu++20 "$OPT" -msse4.1 "$SRC" -o "$OUT/sse$OPT"
    g++ -std=gnu++20 "$OPT" -DPYRRHIC_TEST_SCALAR "-I$ROOT/src/simd" "$SRC" -o "$OUT/scalar$OPT"
    "$OUT/sse$OPT" > "$OUT/sse$OPT.txt"
    "$OUT/scalar$OPT" > "$OUT/scalar$OPT.txt"
    if diff "$OUT/sse$OPT.txt" "$OUT/scalar$OPT.txt" > "$OUT/diff$OPT.txt"; then
        echo "$OPT: $(wc -l < "$OUT/sse$OPT.txt") checksums match"
    else
        echo "$OPT: MISMATCH"
        cat "$OUT/diff$OPT.txt"
        FAIL=1
    fi
done
exit "$FAIL"
