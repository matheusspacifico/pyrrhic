#!/usr/bin/env bash
set -euo pipefail
ROOT="$(git rev-parse --show-toplevel)"
GHIDRA_HOME="${GHIDRA_HOME:-$HOME/tools/ghidra}"
ELF="$ROOT/generated/disc/SCUS_973.99"
PROJ_DIR="$ROOT/generated/ghidra"
CFG_DIR="$ROOT/generated/config"
RECOMP_OUT="$ROOT/generated/recomp"

[ -x "$GHIDRA_HOME/support/analyzeHeadless" ] || { echo "error: Ghidra not found at $GHIDRA_HOME" >&2; exit 1; }
[ -d "$GHIDRA_HOME/Ghidra/Extensions/ghidra-emotionengine-reloaded" ] ||
    { echo "error: ghidra-emotionengine-reloaded extension not installed" >&2; exit 1; }
[ -f "$ELF" ] || { echo "error: $ELF missing; run scripts/extract-elf.sh first" >&2; exit 1; }

mkdir -p "$PROJ_DIR" "$CFG_DIR" "$RECOMP_OUT"

"$GHIDRA_HOME/support/analyzeHeadless" "$PROJ_DIR" gow -overwrite \
    -import "$ELF" \
    -processor "r5900:LE:32:default" \
    -scriptPath "$ROOT/tools/PS2Recomp/ps2xRecomp/tools/ghidra" \
    -postScript ExportPS2Functions.java "$CFG_DIR/gow.toml" "$CFG_DIR/gow_functions.csv" \
    -log "$ROOT/generated/ghidra/headless.log"

[ -s "$CFG_DIR/gow.toml" ] && [ -s "$CFG_DIR/gow_functions.csv" ] ||
    { echo "error: export produced no TOML/CSV; see generated/ghidra/headless.log" >&2; exit 1; }

sed -i "s|^output = .*|output = \"$RECOMP_OUT\"|" "$CFG_DIR/gow.toml"

echo "wrote: generated/config/gow.toml, generated/config/gow_functions.csv"
grep -A8 '^\[ghidra_export\]' "$CFG_DIR/gow.toml" || true
