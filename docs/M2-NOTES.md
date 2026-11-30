# M2 notes

Measurements and findings only. No code, no disassembly, no file contents from the game.
Host: the PC of M1-NOTES.md (12 threads, 11 GB, WSL2), devkitARM GCC 16.1, 2026-11-30.
Everything here uses the trimmed function map (`generated/recomp-trim`, 7,752 functions).

## 1. Binary size on ARM11

`scripts/measure-arm-size.sh <variant> <flags>` compiles the recompiler output with
devkitARM for the Old 3DS CPU (`-march=armv6k -mtune=mpcore -mfloat-abi=hard`,
`-ffunction-sections -fdata-sections`, unity batches of 32, logging macros off) and sums the
object sections. Function table not included (see below).

| Variant | `.text` | Compile (12 jobs) |
|---|---|---|
| x86-64, `-O3`, logs on (M1, for reference) | 72.7 MB | 421 s |
| ARM `-Os` (full build) | **24.31 MB** | 256 s |
| ARM `-Os` + lean memory access (full build) | **18.98 MB** | about 180 s |
| ARM `-O2` (1-in-16 sample, scaled) | 36.7 MB | - |
| ARM `-O2` + lean memory access (sample, scaled) | 23.9 MB | - |
| ARM `-Os`, logs and function tracker on (sample, scaled) | 23.0 MB (+0.8) | - |
| ARM `-Os` + lean, no unwind tables (sample, scaled) | saves 0.10 MB | - |
| ARM `-Os` + lean, without the per-instruction `pc` store (sample, scaled) | saves about 1.0 MB | - |

- The 1-in-16 sample reads about 8% low (22.2 MB sampled vs 24.3 MB full for `-Os`); use it
  for differences only.
- **Lean memory access** (`src/runtime/lean_memory.h`, force-included): the stock load/store
  macros expand the special-address test, the runtime call, the masked access and a
  wrap-around byte loop at every access. Keeping one compare and the plain RAM access
  inline and moving the rest out of line saves 5.3 MB (22%) with identical behaviour.
  Needs no change in the submodule.
- `-Os` instead of `-O2` saves about a third. Unwind tables are 0.10 MB and must stay
  (upstream unwinds through generated code with a C++ exception).
- Logging macros cost only 0.8 MB once `-Os` is used.
- Dropping the `pc` store in front of every instruction is an ESTIMATE made by deleting
  those lines from a copy of the output; a real version needs a recompiler option.
- Thumb is not available: devkitARM has no Thumb-1 hard-float ABI ("sorry, unimplemented"),
  and soft-float fails the runtime headers' lock-free atomic check.
- `--gc-sections` cannot remove generated functions: the function table references all of
  them. It only trims the handwritten side.
- Density: 443,152 guest instructions are emitted (415,052 distinct, so trimming left 7%
  duplication). 18.98 MB is 43 bytes, about 11 ARM instructions, per guest instruction;
  the guest code itself is 1.69 MB. Every guest register lives in memory and 64-bit
  results are stored as two words, so most of that is inherent in the current code shape.

**Function table.** The recompiler writes the table (431,969 slots, 1.65 MB) as one
constructor with about 159,000 assignments. devkitARM: 10 s and 3.21 MB of code at `-O0`;
86 s and 0.67 MB at `-O1` standalone, but over 17 minutes (stopped) inside the parallel
build; `-Os` did not finish in 5 minutes. `scripts/make-static-table.py` rewrites it as a
constant-initialised array: compiles in seconds, no code, 1.66 MB of data.

**Linked benchmark** (`build/3ds/pyrrhic-bench.elf`: whole recompiled game, lean macros,
`-Os`, static table, minimal runtime): text 19.87 MB, data 1.74 MB, bss 0.02 MB. The
`.3dsx` is 34.4 MB including a 12 MB snapshot in romfs. Links without range problems.

Against the budget in HARDWARE.md #5 (ASSUMPTION: about 64 MB for an Old 3DS application):
21.6 MB image + 32 MB guest RAM = 53.6 MB before any heap, stack, linear memory, audio or
file buffers. Measured on the device in section 6.

## 2. Scalar 128-bit registers

- `src/simd/scalar128.h`: plain-struct `__m128i` / `__m128` and the 63 intrinsics that the
  runtime headers and the recompiler output use, with x86 semantics (lane order,
  saturating shifts, out-of-range float-to-int, NaN handling of min/max).
- **No fork needed for it.** The runtime headers include `"sse2neon.h"` when
  `USE_SSE2NEON` is defined; `src/simd/sse2neon.h` answers that name. The unmodified
  headers and the unmodified recompiler output compile for ARM11 this way.
- `scripts/test-simd.sh`: every intrinsic over 20,000 pseudo-random and edge-case inputs,
  scalar vs the host's real SSE4.1, at `-O0`, `-O2`, `-Os`: 118 of 118 checksums match.
- PC runner built with `-DPYRRHIC_SCALAR128=ON -DPYRRHIC_LEAN_MEMORY=ON` (build
  `build/pc-scalar`, 317 s, 40.5 MB instead of 74.6 MB): boots like the SSE build over
  130 s (same vertical-blank count, 128 frames uploaded, no missing-target or
  unimplemented-syscall reports). The normalised logs differ in 2 lines (working
  directory, last tick); 30 primitive-trace lines that differ in a single pair of runs
  also differ between two runs of the SSE build, so they are run-to-run noise.
- The per-address instruction counts of the scalar build are bit-identical between runs.

## 3. What one frame costs in guest instructions (PC)

`scripts/instrument-recomp.sh` adds a counter hook in front of every recompiled
instruction; `-DPYRRHIC_COUNT_INSNS=ON` counts per guest address;
`scripts/analyze-insn-counts.py` groups by function. Guest state: the front-end reached in
M1 (what it shows is still UNVERIFIED), frames 60-119 after boot, all guest threads.

| | per frame |
|---|---|
| All guest instructions | 1,342,573 |
| in the game's wait-for-vertical-blank routine (delay loops) | 748,386 |
| in its wait-for-draw routine | 120,014 |
| **everything else ("logic")** | **about 466,000** |

- 1,117 of 7,752 functions run in that window; 10.3% of all instructions are ever executed.
- Two thirds of a frame's instructions are busy-waiting. On the PS2 that is idle time; a
  port replaces those loops with a real wait.
- Guest time in PS2Recomp is counted in cycles (32 per loop checkpoint, 8 per call), not
  host time, which is why these counts repeat exactly from run to run.
- This is a front-end state with nothing loaded but menu data. **Gameplay will cost more;
  how much is UNVERIFIED** (no pad input yet, so gameplay cannot be reached).

## 4. Benchmark design

Three pieces, all outside the submodule:

- **Minimal runtime** (`src/runtime/mini_runtime.*`): guest RAM, function-table dispatch,
  special-address memory, interrupt-handler calls, kernel calls as counted no-ops. It
  defines the dozen `PS2Runtime` entry points the generated code calls, so the recompiled
  game links without the runtime library (no raylib, host threads, IOP, GS, VU1, audio).
  One guest thread; guest time counted in cycles as upstream does, one vertical blank per
  field's worth.
- **Snapshot** (`src/runtime/snapshot.*`): `PYRRHIC_SNAPSHOT_FRAME=60` makes the PC runner
  write the main thread's context, the non-zero RAM pages (12 MB), the scratchpad and the
  three registered interrupt handlers at a frame boundary.
- **Frame replay** (`src/game/scus_97399_bench.*`): restores the snapshot and runs whole
  frames. The routines the PC runner rebinds to SDK implementations become counted no-ops;
  module commands "succeed" with result 0 and their completion routines run at the next
  pump; vertical-blank and GS handlers are called as the kernel would. Time inside the
  wait-for-vertical-blank routine is measured separately and excluded.
- **Synthetic loops** (`bench/synthetic.cpp`): six hand-written loops in the recompiler's
  output style (32-bit and 64-bit integer, memory, scalar float, VU0 vectors, call/return)
  plus the cost of a C++ exception through eight frames. Need no game data.

How faithful is the replay (PC counting build, 40 frames from frame 60)?

| | real run | replay |
|---|---|---|
| Logic instructions per frame | about 466,000 | 373,025 |
| Functions executed | 1,115 | 331 |
| Instructions in the 325 functions both execute | 361,315 | 355,298 |

- The replayed frames spend their instructions in the same functions as the real ones
  (within 2% in total over the common set; 199 of 325 functions within 5% each).
- Missing from the replay: 790 functions worth about 104,000 instructions per frame. That
  is the second guest thread, interrupt-driven work and asynchronous loading that the real
  run was still doing in that window. So the replay covers about 80% of a real front-end
  frame; results below are scaled to 466,000 where a full frame is quoted.
- The replay is limited to 49 frames: after that the sound client's command queue is full
  and the game waits for driver replies that nothing here produces. 40 frames are used.
- Deterministic: instruction count and final-state checksum repeat exactly on PC.

PC reference for the 40-frame replay: 14,921,021 logic instructions, checksum
`991703f91a32655f`. The 3DS build has no counters (they would slow it down); it reports
the same checksum if it executed the same path, and uses the PC count for its rate.

## 5. PS2Recomp fork

Not created. Steps 1-4 needed no change inside the submodule: the scalar types come in
through the include redirect, the lean memory macros and the counters through
force-included headers, and the benchmark runs on the minimal runtime instead of a port of
upstream's. The GS FINISH interrupt and controller-bus workarounds (DECISIONS #26) are
still in `src/game/`. The fork is needed when upstream's own runtime (scheduler, kernel
calls, SIF) is ported to the 3DS, which is M3 work and depends on the decision below.

## 6. On the Old 3DS XL

PENDING - filled in after the device run.
