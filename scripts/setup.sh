#!/usr/bin/env bash
# One-time setup after cloning. Safe to re-run.
set -euo pipefail
cd "$(git rev-parse --show-toplevel)"

git config core.hooksPath scripts/hooks
echo "ok: pre-commit hook enabled (scripts/hooks)"

git submodule update --init --recursive
echo "ok: submodules ready"

mkdir -p game generated

[ -n "${DEVKITPRO:-}" ] && [ -n "${DEVKITARM:-}" ] ||
    echo "warn: DEVKITPRO/DEVKITARM not set - install devkitPro with the 3ds-dev group"
command -v cmake >/dev/null || echo "warn: cmake not found (needed to build PS2Recomp)"

echo "Next: put your own disc image in game/ (see README.md)."
