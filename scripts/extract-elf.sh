#!/usr/bin/env bash
# Extract the boot ELF and SYSTEM.CNF from the user's own disc image into generated/disc/.
# Nothing here is ever committed (generated/ is gitignored and guarded).
#   scripts/extract-elf.sh [--all] [path/to/image.iso]
# --all also extracts every other file on the disc (IRX modules, data archives; ~4.3 GB),
# which the PC runner needs next to the ELF to boot.
set -euo pipefail
ROOT="$(git rev-parse --show-toplevel)"
OUT="$ROOT/generated/disc"
EXPECTED_SERIAL="SCUS_973.99"

ALL=0
if [ "${1:-}" = "--all" ]; then ALL=1; shift; fi

IMAGE="${1:-$(find "$ROOT/game" -maxdepth 1 -type f -iname '*.iso' | head -1)}"
[ -n "$IMAGE" ] && [ -f "$IMAGE" ] || { echo "error: no .iso found in game/ (or pass a path)" >&2; exit 1; }
command -v 7z >/dev/null || { echo "error: 7z not found (sudo apt install p7zip-full)" >&2; exit 1; }

mkdir -p "$OUT"
if [ "$ALL" = 1 ]; then
    7z x -y -o"$OUT" "$IMAGE" >/dev/null || true   # 7z warns (exit 1) about data after the end of the ISO volume
    # Dual-layer images carry a second ISO 9660 volume after the first one, which 7z does not
    # see. Its sector numbers are relative to where that volume starts (first volume size - 16).
    python3 - "$IMAGE" "$OUT" <<'PY'
import re
import sys
image, out = sys.argv[1], sys.argv[2]
SECTOR = 2048
with open(image, "rb") as f:
    f.seek(16 * SECTOR + 80)
    start = int.from_bytes(f.read(4), "little") - 16
    f.seek((start + 16) * SECTOR)
    pvd = f.read(SECTOR)
    if pvd[1:6] != b"CD001":
        sys.exit(0)  # single-layer image
    root_lba = int.from_bytes(pvd[158:162], "little")
    root_size = int.from_bytes(pvd[166:170], "little")
    f.seek((start + root_lba) * SECTOR)
    directory = f.read(root_size)
    pos = 0
    while pos < len(directory) and directory[pos]:
        length, flags, name_len = directory[pos], directory[pos + 25], directory[pos + 32]
        name = directory[pos + 33:pos + 33 + name_len].decode("ascii", "replace").split(";")[0]
        lba = int.from_bytes(directory[pos + 2:pos + 6], "little")
        size = int.from_bytes(directory[pos + 10:pos + 14], "little")
        pos += length
        if flags & 2 or not name.strip("\x00\x01"):
            continue
        # The name comes from the image: only accept a plain file name.
        if not re.fullmatch(r"[A-Za-z0-9_.\-]+", name) or name in (".", ".."):
            print(f"second layer: skipping entry with unexpected name {name!r}")
            continue
        print(f"second layer: {name} ({size} bytes)")
        f.seek((start + lba) * SECTOR)
        with open(f"{out}/{name}", "wb") as dst:
            while size > 0:
                chunk = f.read(min(size, 1 << 24))
                if not chunk:
                    break
                dst.write(chunk)
                size -= len(chunk)
PY
else
    7z e -y -o"$OUT" "$IMAGE" SYSTEM.CNF "$EXPECTED_SERIAL" >/dev/null
fi

[ -f "$OUT/SYSTEM.CNF" ] || { echo "error: SYSTEM.CNF not found in image" >&2; exit 1; }
BOOT="$(tr -d '\r' <"$OUT/SYSTEM.CNF" | sed -n 's/^BOOT2[[:space:]]*=[[:space:]]*cdrom0:\\\(.*\);1.*$/\1/p')"
echo "disc boot file: ${BOOT:-<unknown>}"
if [ "$BOOT" != "$EXPECTED_SERIAL" ]; then
    echo "error: this project targets $EXPECTED_SERIAL (NTSC-U); found '${BOOT}'" >&2
    exit 1
fi
[ -f "$OUT/$EXPECTED_SERIAL" ] || { echo "error: $EXPECTED_SERIAL missing from image" >&2; exit 1; }
echo "extracted: generated/disc/$EXPECTED_SERIAL ($(stat -c %s "$OUT/$EXPECTED_SERIAL") bytes, crc32 $(crc32 "$OUT/$EXPECTED_SERIAL" 2>/dev/null || echo n/a))"
