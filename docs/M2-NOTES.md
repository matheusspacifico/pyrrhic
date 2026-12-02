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

- `src/simd/scalar128.h`: plain-struct `__m128i` / `__m128` and the 88 intrinsics that the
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

## 6. On the Old 3DS XL (2026-11-30)

`build/3ds/pyrrhic-bench.3dsx` (built 13:02), sent with 3dslink, Luma3DS + Homebrew
Launcher. Numbers transcribed by the owner from photos of both screens. One run.

**It links, loads and runs.** The final-state checksum after 40 replayed frames is
`991703f91a32655f`, the same as on PC: the ARM11 build with the scalar register
implementation executed the same path and produced the same guest memory.

Frame replay (40 frames, wait routine excluded):

| | Old 3DS (measured) | New 3DS (ESTIMATE, x3 clock, L2 ignored) |
|---|---|---|
| Logic per replayed frame (373,025 instructions) | **89.16 ms** (best 87.90, worst 95.64) | 29.7 ms |
| Recompiled game code speed | **4.18 M guest instructions/s** | 12.5 M/s |
| Scaled to a full front-end frame (about 466,000 instructions, section 3) | about 111 ms | about 37 ms |
| Threshold (DECISIONS #17) | 25 ms | 25 ms |
| Short by | 3.6x (4.5x scaled) | 1.2x (1.5x scaled) |

- 4.18 M/s is 64 CPU cycles per guest instruction, about 6 cycles per ARM instruction.
  The same build runs its tight loops several times faster (table below, and the game's own
  delay loop at 31 M/s), so the game code is dominated by cache misses rather than by
  instruction count: 19.9 MB of code and a 1.4 KB register context against 16 KB L1
  caches and no L2. ASSUMPTION about the cause; not profiled on the device. (Measured later,
  section 10: mostly instruction count, a third instruction-cache stalls.)
- Logic alone would cap the front-end at 11 frames per second on Old 3DS (9 scaled) before
  any rendering, audio, IOP work or the second guest thread.
- The New 3DS column is arithmetic, not a measurement. Its L2 cache could make the real
  figure better than x3; there is no device to check (DECISIONS #16).
- Not measured: an `-O2` build (about 5 MB larger), gameplay frames (heavier, section 3).

Synthetic loops (million guest instructions per second):

| alu32 | alu64 | memory | scalar float | VU0 vectors | call/return | C++ exception, 8 frames |
|---|---|---|---|---|---|---|
| 23.8 | 24.6 | 9.7 | 8.7 | 1.4 | 8.8 | 42.6 us per throw |

- VU0 macro-mode code is the slowest by far: four scalar lanes plus the PS2 float range
  checks per operation.
- An exception costs about 11,000 CPU cycles. A few per frame (one per blocking kernel
  call in upstream's scheduler) is well under a millisecond; not a problem at that rate.

Memory (application region 64.00 MB, all of it committed to this process):

| | MB |
|---|---|
| Image as reported on the device | 20.61 (ELF: 19.87 text + 1.74 data) |
| Application heap / linear heap as configured | 41.36 / 2.00 |
| Heap used after allocating guest RAM, scratchpad and register page | 32.12 |
| **Heap free / linear free with everything loaded** | **9.24 / 0.46** |

- The 64 MB assumption of HARDWARE.md holds. With the benchmark's minimal runtime 9.7 MB
  stay free, so the ">= 8 MB to spare" criterion is met on paper, but nothing a real port
  needs is in that figure (upstream runtime, IOP memory, textures, audio, file buffers).
- The "largest free block" line printed 127.94 MB both times, which is impossible; the
  probe is wrong (the allocator hands out address space it cannot back). Ignore it.
- Reading the 12 MB snapshot from romfs in 4 KB pieces took 45.8 s (about 260 KB/s).
  Irrelevant for the benchmark, a warning for M3-style file loading: read in large blocks.

## 7. Result

Against the thresholds agreed before measuring (DECISIONS #17): **no-go on Old 3DS**
(89 ms against 25 ms on a front-end frame) and **the New 3DS estimate fails too** (30-37 ms).
Recorded as DECISIONS #32. What would have to change is a 3.6-4.5x speed-up of the
recompiled code on Old 3DS, on a workload lighter than gameplay. Untested ideas that
target the measured bottleneck (code size and memory traffic): code generation that keeps
hot guest registers in host registers within a block and writes only the low word for
32-bit results, no per-instruction `pc` store, direct calls between recompiled functions
instead of the dispatcher. None of them is measured; whether together they reach 4x is
UNVERIFIED.

## 8. Gameplay measurement on PC (2026-11-30, after the decision)

Question: is a gameplay frame much heavier than the menu frame of section 3? Needed first:

- **Disc check.** The native file service wrote 3 into the module's disc-state word, taken
  for "verified" in M1. Measured: 3 makes the game show its wrong-disc screen (what the
  "front-end" of M1 and of sections 3-6 actually was: logo screens, then that message
  alternating with a 2D title). 2 makes it wait; 0, 1, 4 and 5 let it continue. Now 1.
- **Controller** (`src/game/scus_97399_input.*`): the game's pad2/vibration calls are
  answered by the runtime's implementation, but only from frame 90 on. Binding them at
  start-up (or answering quickly in any way) makes the main thread run ahead of the game's
  own loading and call through a null object; the original, blocking calls hide that race.
  `PYRRHIC_PAD_SCRIPT` presses buttons at given frames.
- **Frame capture** (`PYRRHIC_SHOT_EVERY`) and **no-draw mode** (`PYRRHIC_DRAW_EVERY=0`:
  the game's DMA send routine is skipped and the GS "finished" flag set instead). Drawing a
  level frame costs the PC runner 2-4 s; without it the runner holds 60 frames per second.
- With these the PC runner shows the publisher screen, the 3D main menu, starts a new
  game, plays the intro movie through the game's own decoder, loads the first level and
  opens the in-game pause menu. Rendering is recognisable but broken (missing or wrong
  textures, text with gaps, odd camera in the level). This is the M1 stretch goal.

Logic instructions per frame (all guest threads, the two wait routines excluded, 60-frame
blocks, `PYRRHIC_COUNT_LOG`):

| State | per frame |
|---|---|
| Wrong-disc / 2D title (sections 3-6) | about 466,000 |
| 3D main menu | about 441,000 |
| First level, scripted stick and attack inputs, 4 minutes of game time | 448,000 - 468,000 |
| In-game pause menu | 475,000 - 593,000 |
| Level load and intro movie (one "frame") | 15 billion in total |

- **A gameplay frame costs about the same as a menu frame: roughly 0.46 M guest
  instructions**, not millions. One frame is one field (60 per second) in every state.
- Limits of this sample: the first minutes of the first level only; whether the scripted
  inputs met enemies is UNVERIFIED (the picture is too broken to tell, and the count never
  rose above 468,000); heavy combat may cost more.
- A replay of a level snapshot on the minimal runtime runs only half of the real frame's
  work (228,000 of 463,000 instructions in the functions both execute) and stops after 15
  frames, so there is no device measurement of level code. The 4.18 M/s of section 6 is
  the only measured rate; level code may be slower if it leans more on VU0 macro code
  (1.4 M/s in the synthetic loop). UNVERIFIED.

What it means, using the measured 4.18 M instructions/s (Old 3DS):

| | logic per frame | frames per second from logic alone |
|---|---|---|
| Old 3DS, measured rate | about 110 ms | 9 |
| Old 3DS, target 15 fps with 40 ms of the 66.7 ms for logic | needs 11.5 M/s (2.8x) | - |
| New 3DS ESTIMATE (12.5 M/s) | about 37 ms | 27 |

15 fps also assumes the game accepts running its logic once every four fields (it counts
elapsed fields, so probably; UNVERIFIED) and that rendering, audio and I/O fit in the rest.
The no-go of DECISIONS #32 was measured against 25 ms and stands as recorded; a different
target is a new decision.


## 9. Speed-up prototype against the 15 fps target (2026-11-30)

Question: can the ideas of section 7 give the 2.8x of section 8? Prototype, outside the
submodule: `scripts/optimize-recomp.py` rewrites the 331 functions the replay executes
(list from `analyze-insn-counts.py --csv`) into `generated/recomp-opt`, as files that sort
first so they are contiguous in the image; helpers in `src/runtime/fast_regs.h`,
`fast_memory*`. Steps, switchable:

- `pc`: no per-instruction `pc` store and no delay-slot flags; `pc` is written only before
  a yield, a return, a break or a trap.
- `calls`: a `jal` to a known function calls it through a 4-argument helper instead of the
  dispatcher (targets the benchmark rebinds keep the dispatcher).
- `entry`: the resume `switch` is skipped when the function is entered at its start.
- `memory`: RAM accesses inlined, the special-address path out of line; with
  `--stack-base`, accesses relative to the guest stack pointer are masked and unchecked
  (ASSUMPTION: the stack is always in main RAM; held for this replay).
- `locals`: guest registers (low 64 bits) in host locals, loaded at first use and written
  back at calls, returns and yields; validity and dirtiness carried across labels by a
  small dataflow pass.

255 of the 331 functions are rewritten. 76 are left as they were (72 branch into a delay
slot and test `pc` mid-function); they run 6% of the logic instructions. Every variant
gives 14,921,021 instructions and checksum `991703f91a32655f` on PC and the same checksum
on the device. Synthetic loops are unchanged in every run (23.8 / 24.6 / 9.7 / 8.8).

Old 3DS XL, one run each, 40 replayed frames, same build of the handwritten code:

| Variant | Steps | ms per frame (best / worst) | M insn/s | vs control |
|---|---|---|---|---|
| Z | none, original layout (control) | 89.04 (87.89 / 95.70) | 4.19 | 1.00 |
| A | none, hot functions contiguous | 86.03 (84.28 / 92.56) | 4.34 | 1.03 |
| B | entry, pc, calls | 75.24 (74.02 / 81.33) | 4.96 | 1.18 |
| C | B + memory, stack base | 71.21 (69.92 / 77.04) | 5.24 | 1.25 |
| D | C + locals | 71.79 (69.72 / 76.23) | 5.20 | 1.24 |
| E | D, hot functions at `-O2` | 68.92 (65.94 / 72.95) | 5.41 | 1.29 |
| target | 15 fps (section 8) | 31.8 | 11.5 | 2.8 |

- The control repeats section 6 (89.16 ms) within 0.2%.
- **Best result 1.29x. The 2.8x target is not reached, and not approached.**
- Placing the hot code together is worth 3%: the layout in the image is not the problem.
- Dropping `pc` stores, the dispatcher and the entry switch is the largest single step
  (14%). Leaner memory access adds 6%.
- Host locals add nothing at `-Os` (D vs C). The ARM11 has about six free callee-saved
  registers and each 64-bit guest register takes two, so GCC spills the locals and the
  write-backs replace the stores they save. Hot-set `.text`: 1.20 MB unchanged, 1.06 MB
  for B, 1.14 MB for D, 1.41 MB for E.
- E is the fastest with the largest code, so time does not simply follow code bytes.
  An estimate of ARM bytes executed per guest instruction (line tables weighted by the
  per-instruction counts, inline code only) ranked the variants A 36, B 30, C 30, D 33,
  E 45: right for A to C, wrong for E.
- By the same estimate memory accesses are about half of the executed bytes (11% of
  instructions are `lw` at about 43 bytes each) and VU0 operations cost 150-200 bytes each.
- What limits the game code on the device is measured in section 10.

Not tried: unchecked access for every RAM address (fails on PC: some hot functions touch
hardware registers; it would need a per-site list), skipping upper-half stores of
registers that are dead by the calling convention (changes the register checksum),
a recompiler back end that types values as 32-bit and allocates host registers itself.

## 10. Where the time goes: ARM11 performance counters (2026-11-30)

`-DPYRRHIC_BENCH_PERF=ON` reads the CPU's cycle counter and two event counters during the
replay (`src/platform/3ds/perf_counters_3ds.cpp`). The stock kernel's
`svcControlPerformanceCounter` works on the retail Old 3DS under Luma3DS (result 0), so no
kernel-mode code was needed; the `svc 0x80` fallback in that file has never run. One event
pair per frame, eight pairs over the 40 frames, wait routine excluded, figures are means
of 5 frames. Event numbers from the ARM11 MPCore manual (DDI 0360F, table 3.41). One run
per variant; counters include kernel and interrupt activity on the core.

Per replayed frame (373,025 guest instructions):

| | Z (control) | E (best of section 9) |
|---|---|---|
| CPU cycles | 23.9 M | 18.4 M |
| ARM instructions executed | 9.36 M | 7.17 M |
| per guest instruction | **25.1** | 19.2 |
| cycles per ARM instruction | 2.55 | 2.57 |
| Cycles stalled waiting for instructions (cache or micro-TLB miss) | 7.51 M (31%) | 6.37 M (35%) |
| Cycles stalled on a data dependency | 4.03 M (17%) | 2.91 M (16%) |
| Instruction cache misses | 202,925 | 176,135 |
| Data cache reads / read misses | 2.75 M / 18,690 | 2.30 M / 13,281 |
| Data cache writes / write misses | 1.19 M / 7,041 | 0.95 M / 5,985 |
| Micro-TLB misses, instruction / data | 740 / 53,112 | 178 / 17,506 |
| Main TLB misses | 59 | 42 |
| Branches / mispredicted | 0.97 M / 94,732 | 0.67 M / 65,731 |
| Program-counter changes | 0.92 M | 0.52 M |
| External memory requests | 30,629 | 20,766 |

- The cycle counter agrees with the timer: 23.9 M cycles is 89 ms at 268 MHz.
- **The main cost is the number of ARM instructions: 25 per guest instruction**, more than
  twice the 11 that the static size suggests (section 1). The executed mix is heavier than
  the average of the image and includes the out-of-line helpers (memory access, dispatcher,
  the scalar 128-bit and PS2 float routines). 2.5 program-counter changes per guest
  instruction in Z point the same way.
- **Instruction-cache stalls are about a third of the time**, 37 cycles per miss if all of
  that stall time is misses; one miss per 1.8 guest instructions.
- **Data cache and TLB are not the problem**: under 1% of data reads miss, main-TLB misses
  are a few dozen per frame. The assumption of section 6 (dominated by cache misses, 1.4 KB
  context against the data cache) was wrong on the data side and a third right on the
  instruction side.
- The rewrite of section 9 removed 23% of the executed instructions and 13% of the
  instruction-cache misses; cycles per instruction did not change.
- Budget for 15 fps: 8.5 M cycles per frame, 23 per guest instruction. At the measured 2.6
  cycles per ARM instruction that is 9 ARM instructions per guest instruction including
  every helper; fewer stalls would allow more. ESTIMATE, not a measurement.
- Not measured: which guest instructions or helpers account for the 25 (a per-function
  counter read would show it).

## 11. What the 25 ARM instructions are made of (PC, 2026-11-30)

Method, no device run: `scripts/count-arm-insns.py` loads the device ELF (`build/3ds*/pyrrhic-bench.elf`,
the same image the 3DS runs) into the Unicorn CPU emulator, replaces the libctru-facing
routines (allocator, clock, snapshot reader, report, counter calls) with host stand-ins and
runs the frame replay, counting executed ARM instructions per address inside the window the
device counters use. `scripts/attribute-arm-insns.py` maps the counts to out-of-line
functions (symbol table) and, through the line tables, to the guest instruction a piece of
recompiled code belongs to; a helper reached by a direct call is charged to the calling
guest opcode at its average cost per call. Unicorn is the only new tool
(`~/.venvs/armcount`, outside the repo).

Checks: every emulated run gives checksum `991703f91a32655f`. Emulated totals against the
device counters of section 10: Z 25.5 (device 25.1), E 19.8 (device 19.2) ARM instructions
per guest instruction. The class figures below overlap by about 2% (calls reached from two
places).

ARM instructions per guest instruction, by guest opcode class:

| Class | Share of guest instructions | Z | E | Z, gameplay snapshot (10 frames) |
|---|---|---|---|---|
| VU0 (COP2) operations | 2.5% | **13.4** | **12.5** | 10.6 |
| Memory, 8 to 64 bit | 28% | 5.0 | 2.5 | 4.5 |
| 128-bit load/store | 7% | 2.9 | 1.1 | 3.4 |
| Integer (ALU, shifts, moves, multiply) | 35% (25% in E) | 2.6 | 2.5 | 2.7 |
| Calls and returns | 4% | 0.7 | 0.6 | 0.6 |
| FPU (COP1) | 3% | 0.4 | 0.3 | 0.7 |
| Branches | 9% | 0.4 | 0.1 | 0.5 |
| MMI 128-bit integer | 2% | 0.3 | 0.2 | 0.7 |
| Function entry/exit | - | 0.3 | 0.2 | 0.3 |
| Total | | 25.5 | 19.8 | 23.2 |

- **Half of the executed ARM instructions serve 2.5% of the guest instructions.** A VU0
  multiply-add costs 730 ARM instructions in Z: 2 x 327 in the out-of-line `ps2_vmul` /
  `ps2_vadd` and 75 inline (broadcast, write-mask blend, copies of 16-byte values).
- The cost is one routine: `ps2_vfinish`, the PS2 float range check on the result of a
  vector add, subtract or multiply. On the scalar 128-bit types it runs 258 ARM
  instructions per call (an integer compare per lane, a 16-step byte mask, two more
  128-bit operations), 13,183 calls per frame: **36% of all executed instructions in Z,
  46% in E**. This is why E, which made everything else cheaper, gained so little.
- Other out-of-line code in Z: the dispatcher 4.3% (52 per call, 7,895 calls per frame),
  the 128-bit memory helpers 7% (26 to 28 per call), the 32-bit ones 4% (5 to 7 per call).
- Per execution in Z, inline + helper: `lw` 10.5 + 6.3, `sw` 10.3 + 8.8, `lq` 13 + 28,
  `sq` 11 + 27, `addiu` 8, `jal` 29, a conditional branch 4. In E: `lw` 8.7, `sw` 10,
  `lq` 13, `sq` 15.
- The gameplay snapshot (frame 1700, 10 frames, checksum equal to the PC run) has the same
  shape: VU0 46%, `ps2_vfinish` 31%.

Fix tried: `src/runtime/lean_vector.h` (`-DPYRRHIC_LEAN_VECTOR=ON`) replaces the three
vector operations with one out-of-line routine that works lane by lane: host operation,
exponent test, flush of exponent 0, and the existing slow path when a lane has exponent
255. Same results by construction; 64 ARM instructions per call instead of 327. No change
in the submodule.

| Build | ARM instructions per guest instruction (emulated) | Checksum |
|---|---|---|
| Z | 25.5 | same |
| Z + lean vector | 16.2 | same |
| E | 19.8 | same |
| E + lean vector | **11.2** | same |

What is left in E + lean vector: VU0 4.0 (164 per operation: 64 or 128 in the routine, 70
inline, of which the write-mask blend with a constant mask is 9% of the total), integer
2.5, memory 2.5, 128-bit load/store 1.0, calls 0.6, the rest 0.6.

- **Near 9 is reachable without a code generator of our own, in instruction count.** One
  helper took E from 19.8 to 11.2. Emitting each VU0 operation as a single lane-wise call
  (a pattern rewrite in `scripts/optimize-recomp.py`, about 50 instructions per operation)
  would give about 8.5. ESTIMATE, not built.
- **Instruction count is not time.** The 9 of section 10 assumed 2.6 cycles per
  instruction. The removed instructions sit in one small routine, while the
  instruction-cache stalls (6.4 M cycles per frame in E, 24 ms on their own) belong to the
  spread-out recompiled code and may not shrink with it. ESTIMATE for E + lean vector: 39 ms
  per frame if the cycles per instruction hold, 49 ms if only non-stall cycles are saved
  (E measured 68.9, target 31.8). Only a device run settles it:
  `build/3ds-variants/Zvperf.3dsx` and `Evperf.3dsx` are built for that.
- Below about 8 the remaining cost is the general code shape (64-bit registers in memory,
  checked memory access, 7 to 10 ARM instructions for a plain integer instruction), which
  is what a generator of our own would address; so would the instruction-cache stalls,
  through smaller code.

### Device run of the lean vector builds (Old 3DS XL, 2026-11-30)

One run each, counter builds, 40 frames, checksum matches the PC run in both.

| | Z (section 10) | Z + lean vector | E (section 10) | E + lean vector |
|---|---|---|---|---|
| Logic ms per frame (best / worst) | 89.20 | 67.63 (66.55 / 74.06) | 68.92 | **46.54** (41.98 / 50.58) |
| M guest instructions per second | 4.18 | 5.52 | 5.41 | **8.01** |
| vs control | 1.00 | 1.32 | 1.29 | **1.92** |
| CPU cycles per frame | 23.9 M | 18.1 M | 18.4 M | 12.5 M |
| ARM instructions per frame | 9.36 M | 6.13 M | 7.17 M | 4.20 M |
| per guest instruction | 25.1 | 16.4 | 19.2 | 11.3 |
| cycles per ARM instruction | 2.55 | 2.95 | 2.57 | 2.97 |
| Fetch-stall cycles | 7.51 M (31%) | 7.21 M (40%) | 6.37 M (35%) | 5.16 M (41%) |
| Data-dependency stall cycles | 4.03 M | 2.93 M | 2.91 M | 2.20 M |
| Instruction cache misses | 202,925 | 192,785 | 176,135 | 129,224 |

- The emulator predicted the instruction counts within 1.5% (16.2 and 11.2).
- **1.92x against the 2.8x target**: 46.5 ms where 15 fps needs 31.8 (8.5 M cycles). The
  time landed near the pessimistic end of the estimate: cycles per instruction rose from
  2.6 to 3.0, because the removed routine ran at about 1.8 cycles per instruction and
  carried few of the fetch stalls.
- Fetch stalls are now 41% of the time (5.2 M cycles, 19 ms per frame). Outside them the
  code runs at 1.75 cycles per instruction.
- Still missing: 4.0 M cycles per frame. One call per VU0 operation (about 1.0 M fewer
  instructions) is worth 2 to 3 M (ESTIMATE: 35 to 40 ms). 15 fps therefore also needs
  the fetch stalls to come down, which means less and denser code on the hot path, not
  only fewer helper instructions.

### One call per VU0 operation (variant F, PC, 2026-11-30)

`scripts/optimize-recomp.py --steps ...,vu0` rewrites a VU0 add, subtract, multiply or
multiply-add statement (operation, optional broadcast of one lane, optional accumulate,
constant write mask) into one call of a routine in `src/runtime/lean_vector.h`, with the
write mask and the broadcast lane as template constants. 424 statements in the hot files
are rewritten, 6 keep the generated form (other shapes: max, min, move and the register
transfers are untouched). F = E + lean vector + `vu0`.

| Build | ARM instructions per guest instruction (emulated) | Checksum |
|---|---|---|
| E + lean vector | 11.2 | same |
| F, routines as a loop at `-Os` | 9.95 | same |
| F, routines unrolled, broadcast kept as a scalar | **9.05** | same |

- A multiply-add is now 5 instructions inline and 88 in the routine (730 at the start),
  a multiply by a broadcast lane 45.
- What is left in F: VU0 1.9, integer 2.5, memory 2.5, 128-bit load/store 1.0, calls 0.6,
  the rest 0.6. The largest out-of-line item is the direct-call wrapper
  (`pyrDirectCallLeaves`, 10%, 48 instructions per call, 7,169 calls per frame: cycle
  accounting, counters and stop checks).
- ESTIMATE for the device: 38 to 42 ms per frame (E + lean vector measured 46.5; target
  31.8). `build/3ds-variants/Fperf.3dsx` is built for the run.

Device run of F (Old 3DS XL, 2026-11-30, one run, counter build, checksum matches):

| | E + lean vector | F |
|---|---|---|
| Logic ms per frame (best / worst) | 46.54 | **39.79** (36.89 / 44.30) |
| M guest instructions per second | 8.01 | **9.37** |
| vs control | 1.92 | **2.24** |
| CPU cycles per frame | 12.5 M | 10.65 M |
| ARM instructions per guest instruction | 11.3 | 9.26 (emulated 9.05) |
| cycles per ARM instruction | 2.97 | 3.08 |
| Fetch-stall cycles | 5.16 M (41%) | 4.79 M (45%) |
| Data-dependency stall cycles | 2.20 M | 1.40 M |
| Instruction cache misses | 129,224 | 128,209 |
| Branches / mispredicted | 350,472 / 25,459 | 246,995 / 4,472 |

- Inside the estimate (38 to 42 ms). **2.24x against the 2.8x target; 15 fps needs a
  further 1.25x** (2.15 M of the 10.65 M cycles).
- The instruction count named in section 10 is reached (9.3) and the target is not, as
  #37 expected: the instruction-cache misses did not move (128 K per frame) and their
  stalls are now 45% of the time. Outside them the code runs at 1.7 cycles per instruction.
- What is left to gain from instruction count alone is small (the direct-call wrapper is
  about 0.4 per guest instruction). The remaining gap is mostly a question of where the
  128 K misses per frame come from.

## 12. Which code takes the instruction-cache misses (PC model, 2026-12-01)

Method, no device run: `scripts/count-arm-insns.py` takes a fifth argument and writes every
executed block in order (counted window and wait routine); `scripts/model-icache.py` feeds
that trace to a cache model and attributes each miss to the function holding the missing
line and to the recompiled function running at the time.

Geometry: 16 KB, 4-way, 32-byte lines, virtually indexed, round-robin replacement, no L2
on the Old 3DS. Sources: the ARM11 MPCore manual (DDI 0360F: 16, 32 or 64 KB chosen at
synthesis, always 4-way with eight-word lines, "round-robin", no random option) and
Copetti's 3DS write-up for the 16 KB; 3dbrew lists an L2 controller for the New 3DS only.
UNVERIFIED: no Cache Type Register value read on a 3DS was found, and the manual does not
say whether the round-robin counter is per set or one for the cache (the model uses per
set; one counter gives 0.80 on Z and 0.46 on F). The fit agrees: 8 KB and 32 KB are off by
1.8x and 0.36x on Z.

Check against the device (misses per frame, frames 1, 9, 17, 25, 33 as on the device):

| Build | Device | Model | Model / device |
|---|---|---|---|
| Z | 202,925 | 214,032 | 1.05 |
| Z + lean vector | 192,785 | 211,123 | 1.10 |
| E | 176,135 | 129,581 | 0.74 |
| F | 128,209 | 71,638 | **0.56** |

- **The model fits the control builds and under-predicts the rewritten ones**, by about
  50 K misses per frame in both E and F. E + lean vector was modelled later (section 13).
- The trace is the device's instruction stream: the `.3dsx` files are byte-identical to the
  ones sent to the device, program-counter changes agree within 2% in all four builds
  (F 146 K against 149 K), instructions within 1 to 5%.
- Not the explanation (each tried on all four traces): cache size 4 to 64 KB, 1, 2 or 4
  ways, LRU, random, per-set or cache-wide round-robin, fetching 1 to 7 words past the end
  of every block (the manual gives a 3-instruction prefetch buffer and 5 to 7 cycles for a
  mispredicted branch; 7 words everywhere is an upper bound and gives 0.69 on F, 1.24 on
  Z). No system call runs in the counted window. The device's F figure is above
  what a direct-mapped 16 KB cache gives on this trace (123,925), so the extra misses do
  not come from the replacement policy. Cause unknown. The manual's definition of the
  counter ("instruction cache miss to a cachable location requires fetch from external
  memory") does not say whether cancelled fetches count. Not testable on PC: the kernel can
  invalidate the instruction cache from the other core (3dbrew,
  KCacheMaintenanceInterruptEvent).
- Consequence: the per-function ranking and the ratios below are model results. For F the
  absolute numbers are a lower bound.

Hot path of F (40 frames):

| | |
|---|---|
| Code executed in a frame | 361 KB, 12,261 distinct cache lines: **24 times the cache** |
| Code executed over the run | 407 KB (394 KB recompiled functions, 14 KB runtime), 268 pages |
| Functions executed | 424, of them 300 recompiled |
| Misses in recompiled functions / runtime and helpers | 86% / 14% |
| Functions for 50% / 80% / 90% of the misses | 10 / 40 / 85 |
| Recompiled functions for the same, helpers charged to the caller | 7 / 26 / 60 |
| Cache lines for 50% / 80% of the misses | 600 / 2,873 |

- Z executes 455 KB per frame (16,421 lines), E 420 KB (14,083).
- The misses are concentrated by function and not by size: the 10 functions with half of
  the misses execute 73 KB between them, 4.5 times the cache. The first one alone is
  15.6 KB of executed code, entered once per frame, 18% of the misses.

What-if on the F trace (model misses relative to 71,638; the goal is 0.55):

| Change | Ratio |
|---|---|
| No conflict misses at all (fully associative) | 0.69 |
| Only executed instructions, packed, in the 10 functions with most misses | 0.98 |
| Same in 40 functions | 0.69 |
| Same in every function | 0.60 |
| The 10 functions with most misses at 3/4 of their size | 0.70 |
| The 10 functions at 1/2 | **0.44** |
| The 40 functions at 3/4 / at 1/2 | 0.63 / 0.36 |
| All code at 4/5, 3/4, 2/3, 1/2 of its size | 0.55, 0.58, 0.43, 0.28 |
| 32 KB cache | 0.35 |

- **Regrouping is not enough.** A perfect split of executed and unexecuted code in every
  function is the ceiling of what layout can do and gives 0.60; in the 10 worst functions
  it gives nothing.
- **Size is the lever, and it is local**: the same 10 functions at half their size reach
  the goal, 40 functions pass it. That is 2x denser code in about 150 KB of the image,
  not in the 19 MB.
- The results near the cache size are not smooth (4/5 is better than 3/4): a few loops
  are slightly larger than the cache, so small layout changes move the count. Treat single
  ratios as plus or minus 0.1.
- `count-arm-insns.py` without a trace installs its block hook only inside the counted
  window and reports 1.5 to 4% fewer instructions than with a trace (F 9.05 against 9.39
  per guest instruction, device 9.26). UNVERIFIED which is closer: the manual counts
  folded branches under a separate event (0x09), so the device figure leaves them out.

## 13. Does the model predict changes? PC results and device builds (2026-12-01)

Fifth calibration point: E + lean vector rebuilt (F's steps without `vu0`, the
`lean_vector.h` of commit 9c9dcbc; the `.3dsx` matches the one that ran on the device except
for the build time), traced and modelled.

| Build | Device | Model | Model / device | Device - model |
|---|---|---|---|---|
| Z | 202,925 | 214,032 | 1.05 | -11,107 |
| Z + lean vector | 192,785 | 211,123 | 1.10 | -18,338 |
| E | 176,135 | 129,581 | 0.74 | 46,554 |
| E + lean vector | 129,224 | 85,164 | 0.66 | 44,060 |
| F | 128,209 | 71,638 | 0.56 | 56,571 |

| Change | Device | Model |
|---|---|---|
| Z to Z + lean vector | -10,140 | -2,909 |
| Z to E | -26,790 | -84,451 |
| E to E + lean vector | -46,911 | -44,417 |
| E + lean vector to F | -1,015 | -13,526 |

- **One change of four is predicted** (E to E + lean vector, within 6%). The rewrite
  (Z to E) is over-predicted by 58 K misses per frame and that offset stays in every
  rewritten build (44 to 57 K); the `vu0` step is predicted at -16% and measured at -1%.
- Read as an offset, the model is right about lean vector on E and wrong by 12 K on `vu0`;
  read as a ratio it is wrong on both. Five points do not separate the two readings.

F with the hot functions at `-Os` (no `--optimize O2`; the rest of the image was already
`-Os`). PC: checksum and 14,921,021 instructions match on the counting build and in the
ARM emulator. Against F built from the same benchmark sources (both hold the code sleds
below, which move the layout: F goes from 71,638 to 72,012 in the model):

| | F (`-O2` hot) | F at `-Os` |
|---|---|---|
| Hot functions, bytes (329 symbols) | 1,228,828 | 1,047,392 (-15%) |
| The 10 functions with most misses in F, bytes | 123,848 | 110,860 (-10%) |
| Code executed in a frame | 360,802 bytes, 12,262 lines | 367,453 bytes, 13,952 lines |
| Functions executed | 424 | 496 |
| ARM instructions per guest instruction, with / without a trace | 9.39 / 9.05 | 10.06 / 9.71 |
| Program-counter changes per frame | 146 K | 283 K |
| Model misses per frame | 72,012 | 95,238 (**1.32x**) |

- **`-Os` is not the denser code section 12 asks for**: the hot functions shrink by 10 to
  15% on disk, but a frame executes more bytes in more lines, because helpers that `-O2`
  inlined become calls. The model expects 32% more misses and the build runs 7% more
  instructions, so it should be slower than F on the device.
- Its use is as a test: the model predicts a clear rise. With the offset reading the
  device figure would be about 152 K, with the ratio reading about 170 K; a figure near
  F's 128 K, or below, means the model does not predict changes.

Added to the 3DS benchmark (`-DPYRRHIC_BENCH_PERF=ON`), no device result yet:

- The synthetic loops report instruction-cache misses, data-cache read misses and cycles.
  They fit in the cache, so anything far from zero is a source the trace cannot see; a
  hidden source of 50 K misses per 39.8 ms frame would be about 4.7 per 1,000 cycles.
- Code sleds (`src/platform/3ds/icache_probe_3ds.cpp`), 256 passes each, misses,
  instructions and mispredicted branches per pass, with the cache model's count by hand:

| Sled | Lines executed | Model misses per pass | What a different figure means |
|---|---|---|---|
| Straight line, 12 KB | 384 | 0 | misses that do not come from the code running |
| Straight line, 32 KB | 1,024 | 1,024 | the counter is not one per line fetched, or the cache is not 16 KB |
| Every other line, jumping over the next | 1,024 | 1,024 | up to 2,047 if fetches past a taken branch count |
| Same, with a never-taken backward branch to the skipped line | 1,025 | 1,025 | up to 2,049 if fetches at a wrongly predicted target count |
| 1,023 calls of a leaf | 130 | 0 | control for calls and returns in code that fits |

  ASSUMPTION for the fourth sled: a conditional branch not in the branch target cache is
  predicted taken when it points backward (ARM11 static prediction).
- X held at start: the replay reads the miss counter on all 40 frames and lists them
  (report `pyrrhic-bench<label>-miss.txt`); `PER_FRAME=1` makes `model-icache.py` print
  the same list. The model's frames differ by under 3% and alternate between two values
  from frame 15 on.

Builds left ready (`build/3ds-variants/`): `Fperf2.3dsx` (F, new benchmark code, ELF in
`build/3ds-f-probe`), `FOsperf.3dsx` (F at `-Os`, ELF in `build/3ds-f-os`, sources in
`generated/recomp-opt-os`). `build/3ds-opt-ev` holds E + lean vector (sources in
`generated/recomp-opt-ev`); `generated/recomp-opt` is F.

## 14. Device check of the model (Old 3DS XL, 2026-12-02)

Three runs: `Fperf2`, `FOsperf`, `Fperf2` with X held. Checksums match the PC run.

| | F (`Fperf2`) | F at `-Os` | Change | Model change |
|---|---|---|---|---|
| Logic per frame | 39.25 ms | 43.47 ms | +10.7% | |
| Instruction-cache misses per frame | 120,526 | 132,187 | **+9.7%** | +32% |
| Instructions executed | 3,458,737 | 3,670,986 | +6.1% | +7.1% |
| Program-counter changes | 149,508 | 286,617 | | 146 K, 283 K |
| Mispredicted branches | 4,479 | 15,832 | | |
| Fetch stall cycles | 4,763,596 | 5,339,243 | +12% | |

- **The model gets the direction of the `-Os` change and three times its size**
  (+23 K misses predicted, +11.7 K measured). Neither reading of section 13 holds: the
  offset reading gave 152 K, the ratio reading 170 K.
- **Layout alone moves the device and not the model**: `Fperf2` is F plus the sleds, the
  same game code at other addresses. Device 128,209 to 120,526 (-6%, and 39.8 to
  39.25 ms), model +0.5%.
- The counter is repeatable: frames 1, 9, 17, 25, 33 of the every-frame run average
  120,520 against 120,526 in the normal run. Frames differ more than in the model: 117 K
  to 135 K after the first (107 K), no two-value alternation.
- No hidden source: the 12 KB sled misses 0.2 to 2.3 times per pass and the synthetic
  loops 1,000 to 10,000 times in 87 M to 390 M cycles (about 4 per millisecond, 150 per
  frame). One outlier, unexplained: `fpu` in the first run, 297,853 misses and 38 ms
  slower; the same binary gave 4,715 in the third run.
- Geometry confirmed: 12 KB of straight code fits, 32 KB misses once per line (1,031 for
  1,024 lines), and the manual allows 16, 32 or 64 KB.

| Sled | Model | Device (three runs) | Cycles per pass |
|---|---|---|---|
| Straight line, 12 KB | 0 | 0.3, 0.2, 2.3 | 3,100 |
| Straight line, 32 KB | 1,024 | 1,031, 1,031, 1,030 | 46,080 |
| Every other line | 1,024 | **2,056**, 2,056, 2,056 | 87,737 |
| Same, never-taken backward branch | 1,025 | 1,993, 2,048, 1,910 | 90,755 |
| 1,023 calls of a leaf | 0 | 0.1, 0.9, 0.1 | 10,258 |

- **Lines that are never executed are fetched, counted and paid for.** The skipped line
  after each taken branch costs a full miss (43 cycles, as in the straight sled). This is
  a source the trace cannot see. Mispredicted branches stay at 0.4 per pass, so it is not
  the misprediction path of the counters.
- The fourth sled does not separate its case: every line it skips also follows a taken
  branch in the last word of a line, so it would read about 2,049 either way.
- The rule is not found. The sled fits both "the fetch runs on past a taken branch" and
  "a miss also loads the next line". Neither fits the builds (model / device):

| Rule | Z | Z + vec | E | E + vec | F | `Fperf2` | F `-Os` | `-Os` change |
|---|---|---|---|---|---|---|---|---|
| Executed lines only | 1.05 | 1.10 | 0.74 | 0.66 | 0.56 | 0.60 | 0.72 | +32% |
| 3 words past every block | 1.16 | 1.20 | 0.78 | 0.71 | 0.61 | 0.67 | 0.80 | +30% |
| 7 words past every block | 1.24 | 1.31 | 0.84 | 0.77 | 0.68 | 0.72 | 0.94 | +44% |
| A miss loads the next line too (`ICACHE_NEXT_LINE=1`) | 1.15 | 1.22 | 0.79 | 0.70 | 0.62 | 0.66 | 0.84 | +41% |
| Device | | | | | | | | +9.7% |

- Consequence for section 12: the function ranking and the what-if ratios are not
  confirmed and their sizes should not be trusted; "plus or minus 0.1" understated it. What
  stands from the device: 120 K misses at about 43 cycles are the 4.8 M fetch stall cycles
  (45% of the frame), `-Os` on the hot functions is slower, and what lies after a taken
  branch matters, so layout may be worth more than the 0.60 ceiling computed there
  (UNVERIFIED).
- Reports are in `generated/bench/` (`pyrrhic-bench-Fperf2.txt`, `-FOsperf.txt`,
  `-Fperf2-miss.txt`).
