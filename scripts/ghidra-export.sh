#!/usr/bin/env bash
# Import the boot ELF into a local Ghidra project, auto-analyse it and run PS2Recomp's
# ExportPS2Functions.java to produce the recompiler TOML + function-map CSV.
# Everything is written under generated/ (never committed).
#
#   GHIDRA_HOME=~/tools/ghidra scripts/ghidra-export.sh
#
# Requires the ghidra-emotionengine-reloaded extension (R5900 language) in
# $GHIDRA_HOME/Ghidra/Extensions/.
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

# The export script hard-codes output to <toml dir>/output; point it at generated/recomp.
sed -i "s|^output = .*|output = \"$RECOMP_OUT\"|" "$CFG_DIR/gow.toml"

echo "wrote: generated/config/gow.toml, generated/config/gow_functions.csv"
grep -A8 '^\[ghidra_export\]' "$CFG_DIR/gow.toml" || true
