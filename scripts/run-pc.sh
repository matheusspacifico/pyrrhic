#!/usr/bin/env bash
# Run the PC runner against the extracted disc files and summarise the boot log.
#   scripts/run-pc.sh [seconds]      (default 60; 0 = no time limit)
# Env: BUILD_DIR (default build/pc). Log: <BUILD_DIR>/boot.log (never commit: it is game-derived).
set -uo pipefail
ROOT="$(git rev-parse --show-toplevel)"
BUILD="${BUILD_DIR:-$ROOT/build/pc}"
ELF="$ROOT/generated/disc/SCUS_973.99"
SECONDS_LIMIT="${1:-60}"
LOG="$BUILD/boot.log"

[ -x "$BUILD/pyrrhic_pc" ] || { echo "error: build first (scripts/build-pc.sh)" >&2; exit 1; }
[ -f "$ELF" ] || { echo "error: $ELF missing (scripts/extract-elf.sh --all)" >&2; exit 1; }

cd "$BUILD"
if [ "$SECONDS_LIMIT" = 0 ]; then
    PS2X_PERF_LOG=1 ./pyrrhic_pc "$ELF" >"$LOG" 2>&1
else
    PS2X_PERF_LOG=1 timeout "$SECONDS_LIMIT" ./pyrrhic_pc "$ELF" >"$LOG" 2>&1
fi
STATUS=$?
echo "exit status: $STATUS (124 = stopped by the time limit)"
echo "log: $LOG ($(wc -l <"$LOG") lines)"

echo "--- last guest state"
grep -a '^\[run:tick\]' "$LOG" | tail -1 | cut -c1-160
grep -a '^\[perf\]' "$LOG" | tail -1 | cut -c1-80
echo "--- frames uploaded: $(grep -ac '^\[frame:upload\]' "$LOG")"
echo "--- unimplemented syscalls"
grep -a 'Unimplemented PS2 syscall' "$LOG" | sed 's/PC=0x[0-9a-f]*//; s/RA=0x[0-9a-f]*//' | sort | uniq -c | sort -rn | head -20
echo "--- TODO stubs / missing functions / unhandled RPC"
grep -aiE 'TODO|missing function|unhandled|unresolved|not implemented|unsupported|unknown' "$LOG" |
    sed -E 's/(pc|ra|PC|RA)=0x[0-9a-f]+//g' | cut -c1-140 | sort | uniq -c | sort -rn | head -40
exit 0
