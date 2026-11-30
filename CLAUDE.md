# CLAUDE.md - guide for AI sessions

The project is called **Pyrrhic**. Never name the project, app or binaries "God of War".

## What this is

A native 3DS port/demake of God of War (PS2, NTSC-U, SCUS-97399) via static recompilation
with [PS2Recomp](tools/PS2Recomp). Game logic is recompiled MIPS -> C++; PS2 hardware
(GS/VU1, SPU2, IOP, pad) is replaced by 3DS-native code. Faithful logic, simplified
presentation. Public GPL-3.0 repo; users supply their own disc image.

Read first: `docs/ROADMAP.md` (current milestone), `docs/ARCHITECTURE.md`, `docs/DECISIONS.md`.

## HARD RULES

1. **Never commit game data or anything derived from it**: disc images, ELF/IRX, extracted
   assets, Ghidra projects/exports, recompiler output, or built binaries (`.3dsx`/`.cia`/
   `.elf` contain recompiled game code).
2. **Recompiler output lives only in `generated/`** (gitignored). Never copy it into `src/`,
   docs, issues, commit messages or tests - not even short excerpts of recompiled functions.
3. **Never read `game/` contents into the repo.** Tools may read from `game/` and write to
   `generated/`; nothing else.
4. **Run `scripts/check-no-game-data.sh` before every commit** (the pre-commit hook does it;
   also run `--all` before pushing). Never bypass with `--no-verify`. If the check is wrong,
   fix the script in a separate commit.
5. **Ask before** large refactors, any change inside `tools/PS2Recomp` (submodule), bumping
   the submodule commit, or adding a dependency.
6. **Original artwork only** for icon, banner (`.smdh`/banner) and repo branding. Never Sony
   box art, logos, screenshots, fonts, music or extracted assets. Log sources in
   `assets-original/README.md`.
7. **Commits:** commit finished work that is clearly safe to commit, as one-line
   conventional commits (`type(scope): summary`, no body; the Co-Authored-By trailer is fine).
   Never push unless asked.
8. Don't state unverified facts as fact in docs; mark them `ASSUMPTION` or `UNVERIFIED`.
9. Running Ghidra/PS2Recomp on the local ELF is fine (M1+), but only ever writing into
   `generated/`.

## Environment

- WSL2 Ubuntu on Windows 11. Repo at `~/gow3ds` (keep it on the Linux filesystem, not `/mnt/`).
- devkitPro at `/opt/devkitpro` (`DEVKITPRO`, `DEVKITARM` set), devkitARM GCC 16.1, 3ds-dev
  (libctru, citro3d, citro2d, picasso, tex3ds, smdhtool, 3dslink).
- Ghidra 12.2 at `~/tools/ghidra` (Java 25). Stock Ghidra has no R5900 language; see docs/M1-NOTES.md.
- Hardware: Old 3DS XL + Luma3DS (Homebrew Launcher, 3dslink, Rosalina GDB stub). No New 3DS
  hardware: Azahar (Windows) is for functional New 3DS testing only, not for timing.
- The 3DS CPU is ARM11 (ARMv6K, VFPv2): **no NEON, no Thumb-2**. Do not assume the
  PS2Recomp Vita path (sse2neon) works here.

## Commands

```bash
scripts/setup.sh                         # once per clone: hook, submodule, dirs
scripts/check-no-game-data.sh [--all]    # game-data guard
scripts/deploy-3dslink.sh [file] [ip]    # send .3dsx to the 3DS (HBL netloader, press Y)

scripts/build-ps2recomp.sh [--test]      # PS2Recomp host tools -> build/ps2recomp (523 tests)
scripts/extract-elf.sh [image.iso]       # user's disc -> generated/disc/SCUS_973.99
scripts/ghidra-export.sh                 # ELF -> generated/config/gow.toml + CSV (headless Ghidra)
build/ps2recomp/ps2xRecomp/ps2_recomp generated/config/gow.toml   # -> generated/recomp/
```

The 3DS build (Makefile/CMake) does not exist yet - it is created in M2. Update this section
when it does.

## Repo layout

| Path | Contents | Committed |
|------|----------|-----------|
| `src/` | handwritten runtime, HAL, 3DS/PC platform code, game overrides | yes |
| `bench/` | M2 logic benchmark | yes |
| `config/` | recompiler config templates | templates only |
| `scripts/` | setup, checks, deploy, hooks | yes |
| `docs/` | working docs | yes |
| `assets-original/` | original icon/banner art (`masters/` = full-size sources, ignored) | yes |
| `tools/PS2Recomp/` | submodule (GPL-3.0), treat as read-only | pointer only |
| `game/` | the user's disc image / extracted files | **never** |
| `generated/` | recompiler output, Ghidra exports, real TOML/CSV | **never** |
| `build/` | all build output | **never** |

## Coding conventions

- C++20, matching PS2Recomp. 4-space indent, braces on their own line (as upstream),
  `snake_case` files, `PascalCase` types, `camelCase` functions.
- Platform code goes behind the HAL: nothing outside `src/platform/3ds/` includes `<3ds.h>`
  or `<citro3d.h>`; nothing outside `src/platform/pc/` includes raylib.
- Hot paths (anything per-instruction or per-vertex): no exceptions, no heap allocation, no
  `std::function`, no iostream. Budget is a 268 MHz CPU.
- No `float`->`double` promotion on 3DS (VFPv2 doubles are slow): use `f` suffixes, `-Wdouble-promotion`.
- Game-specific addresses belong in `src/game/` overrides keyed by ELF name + CRC, with a
  comment describing the behaviour in our own words (no pasted recompiled/decompiled code).
- Every new source file starts with `// SPDX-License-Identifier: GPL-3.0-only`.
- Keep docs short; when a decision is made, add a line to `docs/DECISIONS.md`.
