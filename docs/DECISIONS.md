# Decision log

Newest last. One line of "what", one of "why". Reversals get a new entry.

| # | Date | Decision | Why |
|---|------|----------|-----|
| 1 | 2026-11-29 | Static recompilation with PS2Recomp, not emulation/JIT | A 268-804 MHz ARM11 cannot emulate an EE; ahead-of-time translation removes decode/JIT cost and W^X problems. |
| 2 | 2026-11-29 | Target build: NTSC-U SCUS-97399 only | Addresses and overrides are per-build; one build keeps the work tractable. |
| 3 | 2026-11-29 | PC pipeline first (M1), then 3DS | PC is PS2Recomp's tested path; proves the config and gives a reference to diff the 3DS build against. |
| 4 | 2026-11-29 | M2 logic benchmark on Old 3DS is a go/no-go; fallback is New 3DS only | Avoids building renderers for a target that cannot run the logic. |
| 5 | 2026-11-29 | Demake presentation: faithful logic, simplified graphics via citro3d | PICA200 is fixed-function-ish with far less fill rate and VRAM than the GS. |
| 6 | 2026-11-29 | GPL-3.0(-only) for our code | We link PS2Recomp's GPL-3.0 runtime; libctru/citro3d are zlib (compatible). |
| 7 | 2026-11-29 | Bring-your-own-copy; source-only distribution, no prebuilt binaries | Binaries contain recompiled Sony code; only the user's own copy may be the input. |
| 8 | 2026-11-29 | Project/app name must not be "God of War"; original artwork only | Avoid looking official / trademark and copyright trouble. |
| 9 | 2026-11-29 | Recompiler output in top-level `generated/`, not PS2Recomp's default `ps2xRuntime/src/runner/` | Keeps the submodule clean and read-only; one ignored directory is easy to guard. |
| 10 | 2026-11-29 | Handwritten code in `src/` split by `hal/` + `platform/{3ds,pc}/` + `game/` | The same generated code must link against PC and 3DS backends for A/B testing. |
| 11 | 2026-11-29 | Game-data guard via `core.hooksPath=scripts/hooks` (versioned hook, no bypass flag) | Hooks in `.git/hooks` are not shared; a public repo needs the guard for every contributor. |
| 12 | 2026-11-29 | Recompiler TOML/CSV not committed | Conservative reading of "nothing derived from the game"; publishing them is common elsewhere but not provably safe (LEGAL.md). |
| 13 | 2026-11-29 | Do not use PS2Recomp's sse2neon path on 3DS | ARM11 has no NEON. Needs a scalar 128-bit implementation (approach open, see ARCHITECTURE.md). |
| 14 | 2026-11-29 | Project name: **Pyrrhic** | Original, not confusable with the game's title. |
| 15 | 2026-11-29 | Fork PS2Recomp for 3DS work from M2 on; submodule will point at the fork | The runtime needs changes in upstream files (scalar SIMD, platform seams). Changes stay additive (`__3DS__` guards, new files) and the fork is rebased on upstream regularly; generic fixes go upstream as PRs. |
| 16 | 2026-11-29 | Only an Old 3DS XL is available; New 3DS numbers are estimates | No device to measure on; Azahar is functional testing only. Makes "New 3DS only" a weak fallback. |
| 17 | 2026-11-29 | M2 thresholds accepted: <= 25 ms logic frame, >= 8 MB free, 20 fps target on Old 3DS | Agreed before measuring. |
| 18 | 2026-11-29 | One-line conventional commits, no body (Co-Authored-By trailer allowed); never push without being asked | Owner preference. |
| 19 | 2026-11-29 | App icon = helmet artwork; banner = temple artwork (AI-generated, original) | Helmet reads best at 48x48. Crossed-blades variant kept as an alternate. |
| 20 | 2026-11-30 | PC runner is our own CMake target that consumes the submodule with `add_subdirectory`; generated code is a separate object library | Keeps the submodule untouched and handwritten edits from recompiling 180 MB of generated C++. |
| 21 | 2026-11-30 | SDK routines in the stripped ELF are rebound at run time from `src/game/` overrides, not through recompiler config stubs | A binding change relinks in seconds; a config change costs a 7-10 minute rebuild. Direct jumps to a rebound routine would bypass it (none seen so far). |
| 22 | 2026-11-30 | The Ghidra map is post-processed by `scripts/fix-function-map.py` (gap functions always; label trimming optional) | Auto-analysis misses pointer-only routines; trimming is recommended for M2 but not yet the default (M1-NOTES.md). |
| 23 | 2026-11-30 | The game's own IOP file module is replaced natively on the EE side, as a game override; the original `SMPD_IOP.IRX` is no longer needed for files | The stock IOP layer never answers its commands; fixing that means submodule work, and the 3DS build needs a native file path anyway. Settles the file half of M3's "run the IRX vs. HLE" question. |
| 24 | 2026-11-30 | The replacement sits at the sound client's six "module command" submit routines (filtered by the game's module tag), not at the higher file-object routines and not at the SIF wire format | One narrow seam covers files and the sound-bank/stream commands with the original completion-routine semantics, the game's own file objects and loader run unmodified, and no IOP packets are built. Ordinary sound commands are untouched. |
| 25 | 2026-11-30 | File access goes through `src/hal/file_system.h`; the archive/table-of-contents logic in `src/game/pak_archive.*` is platform neutral | The 3DS build reuses both and only supplies an SD-card `FileSystem`. |
| 26 | 2026-11-30 | Runtime gaps found during boot (no GS FINISH interrupt, controller-bus service that never answers) are worked around in `src/game/` for now | No submodule change without asking (CLAUDE.md rule 4). Move them into the PS2Recomp fork when it exists (M2) and report upstream. |
| 27 | 2026-11-30 | Until audio (M5) the file service reports sound banks as loaded and empty | The game waits for bank loads; "no sounds" lets its sound objects settle without touching game code. |
| 28 | 2026-11-30 | Scalar 128-bit registers are a drop-in header (`src/simd/scalar128.h`) reached through the runtime's own `USE_SSE2NEON` include of `"sse2neon.h"` | Needs no change to the submodule or the recompiler; checked against real SSE per intrinsic and by booting the PC runner with it (M2-NOTES.md). Codegen that touches only the low words stays an option if speed requires it. |
| 29 | 2026-11-30 | Generated code is compiled with `-Os` and force-included lean memory-access macros (`src/runtime/lean_memory.h`); the function table is built as constant data (`scripts/make-static-table.py`) | 24.3 MB -> 19.0 MB of ARM code with unchanged behaviour; the table constructor is not compilable in reasonable time with devkitARM. |
| 30 | 2026-11-30 | The M2 benchmark runs on a minimal runtime of our own (`src/runtime/mini_runtime.*`) plus a replayed guest snapshot, not on a port of upstream's runtime | Measures recompiled-code speed and memory without first porting raylib/threads/IOP; fidelity of the replay is measured against the real PC run. It is a measuring tool, not the port's runtime. |
| 31 | 2026-11-30 | The PS2Recomp fork (#15) is not created in M2; it waits for the first change that must live in upstream files | M2 needed none (#28-30), and a public fork is pointless if the M2 decision is no-go. #26's workarounds stay in `src/game/` until then. |
