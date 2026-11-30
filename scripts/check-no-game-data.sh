#!/usr/bin/env bash

set -uo pipefail

MAX_BYTES=$((2 * 1024 * 1024))
SYMBOL_LIMIT=3

cd "$(git rev-parse --show-toplevel)" || exit 2

mode=staged
[ "${1:-}" = "--all" ] && mode=all

content_exempt() {
    case "$1" in
    scripts/check-no-game-data.sh | .gitignore | LICENSE) return 0 ;;
    esac
    return 1
}

fail=0
report() {
    printf '  BLOCKED  %s\n           %s\n' "$1" "$2" >&2
    fail=1
}

list_files() {
    if [ "$mode" = all ]; then
        git ls-files -s -z
    else
        git diff --cached --name-only --diff-filter=ACMR -z |
            xargs -0 -r git ls-files -s -z --
    fi
}

while IFS= read -r -d '' entry; do
    meta=${entry%%$'\t'*}
    path=${entry#*$'\t'}
    filemode=${meta%% *}
    [ "$filemode" = 160000 ] && continue

    lower=$(printf '%s' "$path" | tr '[:upper:]' '[:lower:]')
    base=${lower##*/}

    case "$lower" in
    game/* | generated/* | recomp_out/* | extracted/* | dumps/* | assets/*)
        report "$path" "inside a game-data / generated directory"
        continue
        ;;
    esac

    case "$base" in
    *.iso | *.bin | *.cue | *.img | *.mdf | *.mds | *.nrg | *.chd | *.cso | *.zso)
        report "$path" "disc image"; continue ;;
    *.elf | *.irx | *.3dsx | *.3ds | *.cia | *.cxi | *.o | *.a)
        report "$path" "executable / object file (may contain game code)"; continue ;;
    *.pss | *.vag | *.wad | *.pak | *.psw | *.vpk | *.ps2 | *.mcd | *.p2s)
        report "$path" "PS2 game asset / save format"; continue ;;
    *.gpr | *.gzf)
        report "$path" "Ghidra project (contains the game binary)"; continue ;;
    s[cl][uep][smd]_[0-9][0-9][0-9].[0-9][0-9] | system.cnf)
        report "$path" "PS2 boot file"; continue ;;
    ps2_recompiled_functions.* | ps2_recompiled_stubs.h | register_functions.cpp)
        report "$path" "PS2Recomp output file"; continue ;;
    esac
    case "$lower" in
    *.rep/*) report "$path" "Ghidra project directory"; continue ;;
    esac

    blob=":$path"
    size=$(git cat-file -s "$blob" 2>/dev/null || echo 0)
    if [ "$size" -gt "$MAX_BYTES" ]; then
        report "$path" "larger than $((MAX_BYTES / 1024 / 1024)) MB ($size bytes)"
        continue
    fi

    magic=$(git cat-file blob "$blob" | head -c 4 | od -An -tx1 | tr -d ' \n')
    case "$magic" in
    7f454c46) report "$path" "ELF magic bytes"; continue ;;
    esac
    if [ "$size" -gt 32774 ] &&
        [ "$(git cat-file blob "$blob" | tail -c +32770 | head -c 5 | tr -d '\0')" = "CD001" ]; then
        report "$path" "ISO9660 signature"
        continue
    fi

    content_exempt "$path" && continue

    if git cat-file blob "$blob" | LC_ALL=C grep -qI . 2>/dev/null; then
        if git cat-file blob "$blob" |
            LC_ALL=C grep -Eq '^// Address: 0x[0-9a-fA-F]+ - 0x[0-9a-fA-F]+'; then
            report "$path" "PS2Recomp function header (// Address: 0x.. - 0x..)"
            continue
        fi
        count=$(git cat-file blob "$blob" |
            LC_ALL=C grep -Eo '\b(func|sub|FUN|entry|LAB)_[0-9a-fA-F]{5,8}\b' |
            sort -u | wc -l)
        if [ "$count" -gt "$SYMBOL_LIMIT" ]; then
            report "$path" "$count recompiler-style symbols (func_/sub_/FUN_/entry_XXXXXXXX)"
            continue
        fi
    fi
done < <(list_files)

if [ "$fail" -ne 0 ]; then
    cat >&2 <<'MSG'

Commit blocked: the files above look like game data, recompiler output or build
artifacts. See docs/LEGAL.md. Unstage them with: git restore --staged <file>
MSG
    exit 1
fi

[ "$mode" = all ] && echo "check-no-game-data: all tracked files are clean."
exit 0
