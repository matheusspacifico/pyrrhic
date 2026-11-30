# Legal

Not legal advice; this is the project's working policy.

## Ownership

- **Our code** (everything committed here outside `tools/PS2Recomp`) is licensed under
  GPL-3.0. See `LICENSE`.
- **God of War**, its executable code, assets, characters, music and trademarks belong to
  Sony Interactive Entertainment. Nothing in this repository licenses or grants any right
  to them. The GPL covers only our code.
- Not affiliated with or endorsed by Sony Interactive Entertainment. All trademarks belong
  to their respective owners.

## Why GPL-3.0

- The project links PS2Recomp's runtime (`ps2xRuntime`, `ps2xIOP`). `tools/PS2Recomp/LICENSE`
  is the GNU GPL version 3 (verified by reading the file at submodule commit `ccc1655`).
  Linking it makes the combined work GPL-3.0, so we use the same license.
- PS2Recomp's README/LICENSE do not say "or any later version", so we use **GPL-3.0-only**
  to match. (Could be widened to `-or-later` later; narrowing is harder.)
- libctru, citro3d and citro2d are zlib-licensed, which is GPL-compatible.
- Other third-party code pulled in by PS2Recomp (ELFIO, toml11, fmt, raylib, sse2neon,
  FFmpeg) - licenses UNVERIFIED by us; check before the first public release. Only the parts
  linked into the 3DS binary matter for the 3DS build.

## What may be committed

- Handwritten source, build scripts, docs.
- Original artwork made for this project (`assets-original/`), with its source recorded.
- Descriptions of the game's behaviour or data formats in our own words.

## What may never be committed (or attached to issues, PRs, releases, CI artifacts)

- Disc images, the game ELF, IRX modules, any extracted file.
- Recompiler output (`generated/`), in whole or in excerpt. It is a translation of Sony's code.
- Ghidra projects, decompiler output, disassembly listings.
- Built binaries: `.3dsx`, `.cia`, `.elf`, object files. **They contain recompiled game
  code**, so this project can never ship prebuilt releases. Users build locally.
- Converted assets (textures, models, audio), memory dumps, save states, screenshots or
  video containing game imagery used as branding.
- Sony box art, logos or fonts.

Enforced by `.gitignore`, `scripts/check-no-game-data.sh` and the pre-commit hook. The check
is a safety net, not a substitute for care.

## Recompiler config (TOML + function-map CSV)

**Not committed** (decided 2026-11-29); kept in `generated/config/`. It holds function
addresses and names for the user's ELF but no code. Some recompilation projects publish such
files, but that is common practice, not a legal guarantee, so we stay conservative.
Consequence: every user runs the Ghidra export themselves; scripts should make that one
command. Revisit only with a concrete reason.

## How users provide their own copy

1. Own the PS2 game (NTSC-U, SCUS-97399) and dump the disc yourself.
2. Place the image in `game/`. It is gitignored and is never uploaded anywhere by our scripts.
3. Run the project's scripts: they extract, recompile and build locally.
4. Copy the result to your own 3DS. Do not share it.

## CI

CI can never build the game (no ELF available). It may only build/lint handwritten code and
run `scripts/check-no-game-data.sh --all`.
