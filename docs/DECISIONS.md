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
