#!/usr/bin/env bash
set -euo pipefail
cd "$(git rev-parse --show-toplevel)"

LINK="${DEVKITPRO:-/opt/devkitpro}/tools/bin/3dslink"
[ -x "$LINK" ] || { echo "error: 3dslink not found at $LINK" >&2; exit 1; }

SERVER=()
if [ "${1:-}" = "-s" ]; then
    SERVER=(-s)
    shift
fi

FILE="${1:-$(find build -name '*.3dsx' -printf '%T@ %p\n' 2>/dev/null | sort -n | tail -1 | cut -d' ' -f2-)}"
[ -n "$FILE" ] && [ -f "$FILE" ] || { echo "error: no .3dsx found; build first or pass a path" >&2; exit 1; }

IP="${2:-${N3DS_IP:-}}"
if [ -n "$IP" ]; then
    exec "$LINK" "${SERVER[@]}" -a "$IP" "$FILE"
fi
exec "$LINK" "${SERVER[@]}" "$FILE"
