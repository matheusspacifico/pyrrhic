# CLAUDE.md - guide for AI sessions

**Pyrrhic**: a native 3DS port/demake of God of War (PS2, NTSC-U, SCUS-97399) via static
recompilation with [PS2Recomp](tools/PS2Recomp). Game logic is recompiled MIPS -> C++; PS2
hardware (GS/VU1, SPU2, IOP, pad) is replaced by 3DS-native code. Public GPL-3.0 repo; users
supply their own disc image.

**Current milestone: M2 done, result NO-GO** (DECISIONS.md #32: Old 3DS runs the recompiled
game at 4.18 M guest instructions/s, 89 ms of logic per front-end frame against a 25 ms
threshold; the New 3DS estimate fails too). M3+ is on hold. Measured afterwards: gameplay
frames cost about the same as menu frames (0.46 M instructions, M2-NOTES.md section 8), so
15 fps on Old 3DS needs about 2.8x. A prototype of the section 7 ideas reached 1.29x
(M2-NOTES.md section 9, DECISIONS.md #34), so that target is not reachable this way. The
ARM11 counters show why (section 10, #35): 25 ARM instructions per guest instruction, a
third of the time in instruction-cache stalls, data side fine; 15 fps needs about 9.
Breakdown on PC (section 11, #36): half of the 25 is the VU0 vector float check
(`ps2_vfinish`); replacing it (`-DPYRRHIC_LEAN_VECTOR=ON`) gives 16.2, and 11.2 on variant E,
checksum unchanged. On the device (#37): 46.5 ms per frame on E with it, 1.92x, 8.01 M
guest instructions/s; 15 fps needs 31.8 ms, a further 1.46x. Fetch stalls are now 41% of
the time. Variant F (#38: E + lean vector + one call per VU0 operation, step `vu0`)
measured 39.8 ms per frame on the device (#39): 2.24x, 9.37 M guest instructions/s, 9.3
ARM instructions per guest instruction; 15 fps needs a further 1.25x. Instruction-cache
misses did not move (128 K per frame, 45% of the time in fetch stalls). A cache model on
the emulator trace (#40, section 12): a frame executes 361 KB of code, 24 times the cache;
10 functions take half of the misses and 40 take 80%; regrouping cannot cut them by the
45% needed, halving the size of those 10 can. The model fits Z and under-predicts F
(0.56), cause not found. Device check (#42, section 14): the model does not predict
changes (F at `-Os`: +32% misses predicted, +9.7% measured, 43.47 ms, rejected; a layout
shift alone moved F by -6%, to 39.25 ms, 15 fps needs a further 1.23x). Code sleds show
why in part: a line skipped by a taken branch is fetched and costs a full miss, which the
trace cannot see; no simple rule for it fits the builds. Next step is the owner's call:
sleds that pin down the fetch rule, or layout experiments measured on the device.
Update this line when the milestone or next step changes.

Docs - read only what the task needs:
- `docs/ROADMAP.md` - milestones and exit criteria
- `docs/ARCHITECTURE.md` - pipeline, PS2Recomp components, our layers, open questions
- `docs/DECISIONS.md` - decision log (check before reopening a settled question)
- `docs/HARDWARE.md` - PS2 vs 3DS specs and porting constraints
- `docs/M1-NOTES.md` - measured results: ELF, Ghidra export, recompilation, PC boot
- `docs/M2-NOTES.md` - measured results: ARM size, scalar registers, frame cost, 3DS benchmark
- `docs/LEGAL.md`, `docs/PRODUCT.md` - commit policy, scope and targets

## HARD RULES

1. **Never commit game data or anything derived from it**: disc images, ELF/IRX, extracted
   assets, Ghidra projects/exports, recompiler output, or built binaries (`.3dsx`/`.cia`/
   `.elf` contain recompiled game code).
2. **Game-derived files live only in `generated/`** (gitignored). Tools (Ghidra, PS2Recomp,
   scripts) may read `game/` and write `generated/`, nothing else. Never copy recompiler
   output into `src/`, docs, issues, commit messages or tests - not even short excerpts.
3. **`scripts/check-no-game-data.sh` guards every commit** (pre-commit hook; also run `--all`
   before pushing). Never bypass with `--no-verify`. If the check is wrong, fix the script
   in a separate commit.
4. **Ask before** large refactors, any change inside `tools/PS2Recomp` (submodule), bumping
   the submodule commit, or adding a dependency.
5. **Original artwork only** for icon, banner and repo branding - nothing from Sony or the
   game. Log sources in `assets-original/README.md`. Never name the project, app or binaries
   "God of War".
6. **Commits:** commit finished work that is clearly safe to commit, as one-line
   conventional commits (`type(scope): summary`, no body; the Co-Authored-By trailer is fine).
   Never push unless asked.
7. Don't state unverified facts as fact in docs; mark them `ASSUMPTION` or `UNVERIFIED`.

## Environment

- WSL2 Ubuntu on Windows 11. Repo at `~/gow3ds` (keep it on the Linux filesystem, not `/mnt/`).
- devkitPro at `/opt/devkitpro` (`DEVKITPRO`, `DEVKITARM` set), devkitARM GCC 16.1, 3ds-dev.
- Ghidra 12.2 at `~/tools/ghidra` (Java 25), with the R5900 extension (docs/M1-NOTES.md).
- Hardware: Old 3DS XL + Luma3DS (Homebrew Launcher, 3dslink, Rosalina GDB stub). No New 3DS
  hardware: Azahar (Windows) is for functional New 3DS testing only, not for timing.
- The 3DS CPU is ARM11 (ARMv6K, VFPv2): **no NEON, no Thumb-2**. PS2Recomp's ARM path
  (sse2neon) does not work here.

## Commands

```bash
scripts/setup.sh                         # once per clone: hook, submodule, dirs
scripts/check-no-game-data.sh [--all]    # game-data guard
scripts/deploy-3dslink.sh [file] [ip]    # send .3dsx to the 3DS (HBL netloader, press Y)

scripts/build-ps2recomp.sh [--test]      # PS2Recomp host tools -> build/ps2recomp
scripts/extract-elf.sh [--all] [image.iso]   # user's disc -> generated/disc/ (--all: every file)
scripts/ghidra-export.sh                 # ELF -> generated/config/gow.toml + CSV (headless Ghidra)
scripts/fix-function-map.py [--trim-labels]  # -> generated/config-fixed/ (or config-trim/)
build/ps2recomp/ps2xRecomp/ps2_recomp generated/config-fixed/gow.toml   # -> generated/recomp/
scripts/build-pc.sh                      # PC runner -> build/pc/pyrrhic_pc (full build ~10 min)
scripts/run-pc.sh [seconds]              # boot it against generated/disc, summarise the log

scripts/test-simd.sh                     # scalar 128-bit header vs real SSE (host)
scripts/measure-arm-size.sh <name> <flags>   # generated code -> ARM11 objects, section sizes
scripts/instrument-recomp.sh             # -> generated/recomp-trim-count (instruction counters)
scripts/analyze-insn-counts.py [file]    # per-function guest instructions per frame (local output)
scripts/build-3ds.sh [-D...]             # 3DS benchmark -> build/3ds/pyrrhic-bench.3dsx
scripts/optimize-recomp.py --list <csv> [--steps entry,pc,calls,memory,locals,vu0] [--stack-base] [--optimize O2]
                                         # rewrite the hot functions -> generated/recomp-opt (M2-NOTES.md section 9)
~/.venvs/armcount/bin/python scripts/count-arm-insns.py <elf> <snapshot> <frames> <counts.txt>
                                         # run the device ELF's replay in Unicorn, ARM instructions per address (~1 min)
~/.venvs/armcount/bin/python scripts/count-arm-insns.py <elf> <snapshot> <frames> <counts.txt> <trace>
                                         # same, and write the executed-block trace (180 to 320 MB)
scripts/model-icache.py <elf> <trace>    # instruction-cache model: misses per function, hot-path size, what-ifs
                                         # (ICACHE_KB=, ICACHE_WAYS=, ICACHE_POLICY=, DEVICE_MISSES=, ICACHE_OVERFETCH=, ICACHE_NEXT_LINE=1, WHATIF=0, TOP=, PER_FRAME=1; ~3 min)
scripts/attribute-arm-insns.py <elf> <counts.txt> <frames>   # by guest opcode and helper (COUNTS=, TOP=, DETAIL=1)
scripts/deploy-3dslink.sh [-s] build/3ds/pyrrhic-bench.3dsx <ip>   # be explicit: build/ holds several .3dsx
```

Benchmark flow (docs/M2-NOTES.md section 4): build `build/pc-scalar` with
`BUILD_DIR=$PWD/build/pc-scalar scripts/build-pc.sh -DPYRRHIC_RECOMP_DIR=$PWD/generated/recomp-trim-count
-DPYRRHIC_SCALAR128=ON -DPYRRHIC_LEAN_MEMORY=ON -DPYRRHIC_COUNT_INSNS=ON`; take a snapshot with
`PYRRHIC_SNAPSHOT_FRAME=60 PYRRHIC_SNAPSHOT_PATH=$PWD/generated/bench/frame60.pyrsnap` on
`run-pc.sh`; `cmake --build build/pc-scalar --target pyrrhic_bench_pc` gives the reference
instruction count and checksum to pass to `build-3ds.sh` (`-DPYRRHIC_BENCH_INSTRUCTIONS=`,
`-DPYRRHIC_BENCH_CHECKSUM=`; `-DPYRRHIC_BENCH_PERF=ON` reads the ARM11 performance
counters (hold X at start for cache misses on every frame), `-DPYRRHIC_BENCH_LABEL=-x` names the report,
`-DPYRRHIC_LEAN_VECTOR=ON` uses the lane-by-lane VU0 routines). `BUILD_DIR` for the PC scripts must be an absolute path.

Trimmed variant: `ps2_recomp generated/config-trim/gow.toml`, then
`BUILD_DIR=build/pc-trim scripts/build-pc.sh -DPYRRHIC_RECOMP_DIR=$PWD/generated/recomp-trim`.
Diagnostics (environment variables, boot logs are game-derived): `PYRRHIC_TRACE_RPC=1` SIF
RPC binds/calls, `PYRRHIC_TRACE_FILES=1` file opens and module commands,
`PYRRHIC_TRACE_FRAMES=1` frame pacing, `PYRRHIC_PROFILE=1` guest program-counter samples,
`PYRRHIC_PREFER_ARCHIVE=0|1` take repeated files from that archive.
Reaching gameplay on PC (M2-NOTES.md section 8): `PYRRHIC_PAD_SCRIPT="300:cross,780:start,1600:square/6,1612:lx+110/20"`
scripted presses (`PYRRHIC_PAD=0` no controller, `PYRRHIC_PAD_FROM=N`), `PYRRHIC_DRAW_EVERY=0`
skip display lists (60 fps instead of seconds per frame), `PYRRHIC_SHOT_EVERY=N` save
`shot-<frame>.ppm`, `PYRRHIC_COUNT_LOG=60` + `PYRRHIC_COUNT_EXCLUDE="0x17A1D0-0x17A29C,0x183878-0x1838D0"`
logic instructions per frame (counting build). Allow about 5 minutes: the intro movie decodes slowly.

The 3DS build is the benchmark only (`src/platform/3ds/`, CMake with devkitPro's 3DS.cmake);
there is no game runner for the 3DS.

## Repo layout

| Path | Contents | Committed |
|------|----------|-----------|
| `src/` | handwritten code: `hal/`, `simd/`, `runtime/`, `platform/{3ds,pc}/`, `game/` overrides | yes |
| `bench/` | M2 logic benchmark (synthetic loops, frame replay) | yes |
| `tests/` | host-side checks (`simd/`) | yes |
| `config/` | recompiler config templates | templates only |
| `scripts/` | setup, checks, deploy, hooks | yes |
| `docs/` | working docs | yes |
| `assets-original/` | original icon/banner art (`masters/` = full-size sources, ignored) | yes |
| `tools/PS2Recomp/` | submodule (GPL-3.0), treat as read-only | pointer only |
| `game/` | the user's disc image | **never** |
| `generated/` | recompiler output, Ghidra exports, real TOML/CSV | **never** |
| `build/` | all build output | **never** |

## Coding conventions

- C++20, matching PS2Recomp: 4-space indent, braces on their own line, `snake_case` files,
  `PascalCase` types, `camelCase` functions.
- Platform code goes behind the HAL: nothing outside `src/platform/3ds/` includes `<3ds.h>`
  or `<citro3d.h>`; nothing outside `src/platform/pc/` includes raylib.
- Hot paths (anything per-instruction or per-vertex): no exceptions, no heap allocation, no
  `std::function`, no iostream. Budget is a 268 MHz CPU.
- No `float`->`double` promotion on 3DS (VFPv2 doubles are slow): use `f` suffixes, `-Wdouble-promotion`.
- Game-specific addresses belong in `src/game/` overrides keyed by ELF name + CRC, with a
  comment describing the behaviour in our own words.
- **No code comments** (they cost tokens on every read): none in C++, CMake, shell or Python,
  including file headers, usage blocks, `#endif` labels and trailing notes. Put the "why" in
  names or `docs/`. Only exceptions: the SPDX line, shebangs, and in `src/game/`
  a short comment for facts about the game binary that code cannot express (what an address
  or protocol field does, measured behaviour, `ASSUMPTION`). Don't add comments when editing.
- Every new source file starts with `// SPDX-License-Identifier: GPL-3.0-only`.
- Keep docs short; when a decision is made, add a line to `docs/DECISIONS.md`.
