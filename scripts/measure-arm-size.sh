#!/usr/bin/env bash
# Compile the recompiler output for the 3DS CPU (ARM11, devkitARM) and report section sizes.
# Objects only, no link: the result is what the generated code contributes before
# --gc-sections (which cannot drop functions that the function table references).
#
#   scripts/measure-arm-size.sh <variant> [compiler flags...]
#       e.g. scripts/measure-arm-size.sh os -Os
#            scripts/measure-arm-size.sh os-logs -Os -DAGRESSIVE_LOGS=1 -DPS2_FUNCTION_LOG_TRACKER=1
#
# Env: RECOMP_DIR (default generated/recomp-trim), BATCH (files per translation unit, 32),
#      SAMPLE (compile every Nth file only and report the scaled total too, default 1 = all),
#      JOBS (default nproc), TABLE=1 (also compile register_functions.cpp; slow).
# Output goes to build/arm-size/<variant>/ (game-derived, never committed).
set -euo pipefail
ROOT="$(git rev-parse --show-toplevel)"
VARIANT="${1:?usage: measure-arm-size.sh <variant> [compiler flags...]}"
shift
RECOMP="${RECOMP_DIR:-$ROOT/generated/recomp-trim}"
BATCH="${BATCH:-32}"
SAMPLE="${SAMPLE:-1}"
JOBS="${JOBS:-$(nproc)}"
OUT="$ROOT/build/arm-size/$VARIANT"
DKA="${DEVKITARM:-/opt/devkitpro/devkitARM}/bin"
RT="$ROOT/tools/PS2Recomp/ps2xRuntime"

[ -f "$RECOMP/register_functions.cpp" ] || { echo "no recompiler output in $RECOMP" >&2; exit 1; }
rm -rf "$OUT"
mkdir -p "$OUT"

# Old 3DS CPU flags as devkitPro's 3DS makefiles use them. USE_SSE2NEON makes the runtime
# headers include "sse2neon.h", which src/simd answers with the scalar implementation.
FLAGS=(-std=gnu++20 -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
    -D__3DS__ -DUSE_SSE2NEON -DNDEBUG -ffunction-sections -fdata-sections
    "-I$ROOT/src/simd" "-I$RT/include" "-I$RT/src/lib/Kernel"
    "-I$ROOT/tools/PS2Recomp/ps2xIOP/include" "-I$RECOMP" "$@")
printf '%s\n' "${FLAGS[@]}" > "$OUT/flags.txt"

# Unity translation units of $BATCH files, as the PC build does.
find "$RECOMP" -maxdepth 1 -name '*.cpp' ! -name register_functions.cpp | sort |
    awk -v n="$SAMPLE" 'NR % n == 0' > "$OUT/files.txt"
TOTAL=$(find "$RECOMP" -maxdepth 1 -name '*.cpp' ! -name register_functions.cpp | wc -l)
USED=$(wc -l < "$OUT/files.txt")
split -l "$BATCH" -d -a 4 "$OUT/files.txt" "$OUT/unity_"
for u in "$OUT"/unity_????; do
    sed 's/.*/#include "&"/' "$u" > "$u.cpp"
    rm "$u"
done
[ "${TABLE:-0}" = 1 ] && cp "$RECOMP/register_functions.cpp" "$OUT/table_register_functions.cpp"

START=$(date +%s)
find "$OUT" -name '*.cpp' | sort |
    xargs -P "$JOBS" -I{} sh -c '"$0" @"$1" -c "$2" -o "${2%.cpp}.o" 2> "${2%.cpp}.err" || echo "FAILED $2"' \
        "$DKA/arm-none-eabi-g++" "$OUT/flags.txt" {} | tee "$OUT/failed.txt"
END=$(date +%s)

{
    echo "variant: $VARIANT   flags: $*"
    echo "files: $USED of $TOTAL (every ${SAMPLE}th), batch $BATCH, $((END - START)) s wall, $JOBS jobs"
    echo "failed units: $(wc -l < "$OUT/failed.txt")"
    "$DKA/arm-none-eabi-size" -A "$OUT"/*.o | awk -v used="$USED" -v total="$TOTAL" '
        $1 ~ /^\.text/        { s["text"] += $2 }
        $1 ~ /^\.rodata/      { s["rodata"] += $2 }
        $1 ~ /^\.ARM\.ex/     { s["unwind"] += $2 }
        $1 ~ /^\.gcc_except/  { s["unwind"] += $2 }
        $1 ~ /^\.data/        { s["data"] += $2 }
        $1 ~ /^\.bss/         { s["bss"] += $2 }
        $1 ~ /^\.init_array/  { s["data"] += $2 }
        END {
            n = split("text rodata unwind data bss", k, " ")
            for (i = 1; i <= n; i++) {
                v = s[k[i]] + 0
                printf "%-7s %12d bytes  %8.2f MB", k[i], v, v / 1048576
                if (used < total) printf "   scaled: %8.2f MB", v * total / used / 1048576
                printf "\n"
                if (k[i] != "bss") sum += v
            }
            printf "%-7s %12d bytes  %8.2f MB", "loaded", sum, sum / 1048576
            if (used < total) printf "   scaled: %8.2f MB", sum * total / used / 1048576
            printf "\n"
        }'
} | tee "$OUT/summary.txt"
