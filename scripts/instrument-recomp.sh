#!/usr/bin/env bash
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
    sed -E 's|^([ \t]*)// (0x[0-9a-f]+): 0x[0-9a-f]+ .*$|&\n\1PYR_COUNT(\2u);|' "$f" > "$DST/$b"
done
echo "hooks inserted: $(cat "$DST"/*.cpp | grep -c 'PYR_COUNT(') in $(ls "$DST"/*.cpp | wc -l) files -> $DST"
