#!/usr/bin/env bash
# Copy recompiler output and add an instruction-count hook after every guest instruction.
#   scripts/instrument-recomp.sh [source dir] [destination dir]
# Defaults: generated/recomp-trim -> generated/recomp-trim-count (game-derived, never committed).
# The hook is PYR_COUNT(address), defined by src/runtime/insn_count.h, which the build
# force-includes (PC: -DPYRRHIC_COUNT_INSNS=ON together with -DPYRRHIC_RECOMP_DIR=<destination>).
set -euo pipefail
ROOT="$(git rev-parse --show-toplevel)"
SRC="${1:-$ROOT/generated/recomp-trim}"
DST="${2:-$ROOT/generated/recomp-trim-count}"
case "$DST" in "$ROOT"/generated/*) ;; *) echo "destination must be under generated/" >&2; exit 1 ;; esac
rm -rf "$DST"
mkdir -p "$DST"
cp "$SRC"/*.h "$SRC"/register_functions.cpp "$DST"/
for f in "$SRC"/*.cpp; do
    b="$(basename "$f")"
    [ "$b" = register_functions.cpp ] && continue
    # The recompiler writes one "// 0xADDRESS: 0xWORD  mnemonic" comment line in front of the
    # code of each instruction, at statement level.
    sed -E 's|^([ \t]*)// (0x[0-9a-f]+): 0x[0-9a-f]+ .*$|&\n\1PYR_COUNT(\2u);|' "$f" > "$DST/$b"
done
echo "hooks inserted: $(cat "$DST"/*.cpp | grep -c 'PYR_COUNT(') in $(ls "$DST"/*.cpp | wc -l) files -> $DST"
