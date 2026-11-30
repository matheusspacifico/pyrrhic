# M1 notes

Measurements and findings only. No code, no disassembly, no file contents from the game.

## Host tools (2026-11-29)

- PS2Recomp `ccc1655` builds on WSL Ubuntu 24.04 / GCC 13.3 with one workaround: a test file
  lacks `#include <cstring>`; `scripts/build-ps2recomp.sh` passes `-include cstring`.
  (Candidate for a one-line upstream PR.)
- `ps2x_tests`: 523/523 pass, but only when run from the PS2Recomp source root (one test
  opens a header by relative path).

## Boot ELF (2026-11-29)

From `readelf` on the user's `SCUS_973.99` (SYSTEM.CNF confirms it is the boot file):

| Property | Value |
|---|---|
| File size | 1.9 MB |
| `.text` | ~1.69 MB (about 420k MIPS instructions) |
| `.data` / `.rodata` / `.bss` | ~88 KB / ~89 KB / ~610 KB |
| Loaded image | ~2.4 MB at 0x00100000, entry 0x00100008 |
| Symbols | none (stripped) |
| Segments | one LOAD, flagged RWE; `.data` is flagged executable |

Implications:
- Code is small. Even at a 5-10x expansion, recompiled ARM code is roughly 8-17 MB
  (ESTIMATE), which eases the Old 3DS memory worry in HARDWARE.md.
- Stripped: the Ghidra path is required; expect manual `handler@0xADDRESS` stub bindings for
  SDK functions.
- Executable `.data` may just be a linker artefact, or may mean code in data / runtime
  patching. UNVERIFIED - check during recompilation (ARCHITECTURE.md open question 8).

## Ghidra

- Ghidra 12.2 ships no R5900 language (only generic MIPS). Installed
  `ghidra-emotionengine-reloaded` v2.1.39 (12.2 build) into `Ghidra/Extensions/`;
  language id `r5900:LE:32:default`.
- If Ghidra was unzipped on Windows, its launchers and `os/linux_x86_64/*` binaries lose
  their execute bit; `chmod +x` them.
- `scripts/ghidra-export.sh` runs import + auto-analysis + `ExportPS2Functions.java`
  headlessly in about 1 minute.

Export result (2026-11-29, default auto-analysis, no manual clean-up):

| Metric | Value |
|---|---|
| Functions found by Ghidra | 5,692 |
| Extra code labels exported as entries | 25,564 |
| CSV records | 31,256 |
| `.text` covered by records | 97.4% |
| Stubs bound to runtime handlers | 47 |

## Recompilation (2026-11-29)

`ps2_recomp generated/config/gow.toml` -> `generated/recomp/`, 9 seconds.

| Metric | Value |
|---|---|
| Functions processed / recompiled / stubs | 31,256 / 31,209 / 47 |
| Decode failures, unhandled instructions, errors | 0 / 0 / 0 |
| Warnings | 3,585, all "unresolved JR/JALR, promoted fallback entries" (jump tables / indirect jumps) |
| Additional resumable entry points | 152,085 |
| Output | 31,257 `.cpp` files + 2 headers, 4.6 M lines, 251 MB of C++ |
| `register_functions.cpp` | 13.5 MB |

Findings:
- The recompiler accepts the whole ELF with zero errors on the first try.
- **Output is far larger than the code size suggests.** Every Ghidra code label became its
  own `entry_*` function that re-emits the tail of its parent function, so most code is
  emitted several times, and each function carries resume-point dispatch. The earlier
  8-17 MB ARM estimate is therefore void; binary size on 3DS is now a top risk again and
  must be measured in M2. Likely levers: export fewer labels, dedupe entries, `-Os`,
  `--gc-sections`, disabling log/tracker macros.
- 3,585 indirect-jump sites fall back to runtime dispatch; each is a potential
  correctness and performance hot spot.
- Not yet compiled: whether 31k translation units build in reasonable time on PC is the
  next thing to learn (upstream uses unity builds of 32 files + PCH).
