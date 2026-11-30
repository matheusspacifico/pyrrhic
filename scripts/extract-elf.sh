#!/usr/bin/env bash
# Extract the boot ELF and SYSTEM.CNF from the user's own disc image into generated/disc/.
# Nothing here is ever committed (generated/ is gitignored and guarded).
#   scripts/extract-elf.sh [path/to/image.iso]
set -euo pipefail
ROOT="$(git rev-parse --show-toplevel)"
OUT="$ROOT/generated/disc"
EXPECTED_SERIAL="SCUS_973.99"

IMAGE="${1:-$(find "$ROOT/game" -maxdepth 1 -type f -iname '*.iso' | head -1)}"
[ -n "$IMAGE" ] && [ -f "$IMAGE" ] || { echo "error: no .iso found in game/ (or pass a path)" >&2; exit 1; }
command -v 7z >/dev/null || { echo "error: 7z not found (sudo apt install p7zip-full)" >&2; exit 1; }

mkdir -p "$OUT"
7z e -y -o"$OUT" "$IMAGE" SYSTEM.CNF "$EXPECTED_SERIAL" >/dev/null

[ -f "$OUT/SYSTEM.CNF" ] || { echo "error: SYSTEM.CNF not found in image" >&2; exit 1; }
BOOT="$(tr -d '\r' <"$OUT/SYSTEM.CNF" | sed -n 's/^BOOT2[[:space:]]*=[[:space:]]*cdrom0:\\\(.*\);1.*$/\1/p')"
echo "disc boot file: ${BOOT:-<unknown>}"
if [ "$BOOT" != "$EXPECTED_SERIAL" ]; then
    echo "error: this project targets $EXPECTED_SERIAL (NTSC-U); found '${BOOT}'" >&2
    exit 1
fi
[ -f "$OUT/$EXPECTED_SERIAL" ] || { echo "error: $EXPECTED_SERIAL missing from image" >&2; exit 1; }
echo "extracted: generated/disc/$EXPECTED_SERIAL ($(stat -c %s "$OUT/$EXPECTED_SERIAL") bytes, crc32 $(crc32 "$OUT/$EXPECTED_SERIAL" 2>/dev/null || echo n/a))"
