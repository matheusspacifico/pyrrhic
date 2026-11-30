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

- Ghidra 12.2 ships no R5900 language (only generic MIPS). The usual add-on is
  `ghidra-emotionengine-reloaded` (a 12.2 build exists in its v2.1.39 release).
  Not installed yet - pending owner approval.
