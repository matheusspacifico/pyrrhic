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
- The ELF's code is small, but recompiled output is not (see Recompilation below).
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
| Output | 31,257 `.cpp` files + 2 headers, 4.6 M lines, 184 MB of C++ (251 MB on disk) |
| `register_functions.cpp` | 13.5 MB |

Findings:
- The recompiler accepts the whole ELF with zero errors on the first try.
- **Output is far larger than the code size suggests.** Every Ghidra code label became its
  own `entry_*` function that re-emits the tail of its parent function, so most code is
  emitted several times, and each function carries resume-point dispatch. Binary size on
  3DS is a top risk and must be measured in M2. Likely levers: export fewer labels, dedupe entries, `-Os`,
  `--gc-sections`, disabling log/tracker macros.
- 3,585 indirect-jump sites fall back to runtime dispatch; each is a potential
  correctness and performance hot spot.

The numbers above are for the raw Ghidra map. The map is now post-processed before
recompiling (next section), which changes the totals.

## Function map fixes (2026-11-30)

`scripts/fix-function-map.py` rewrites the Ghidra CSV/TOML into `generated/config-fixed/`
(or `config-trim/`) before `ps2_recomp` runs.

**Gap functions (always on).** Ghidra's auto-analysis left 3,017 ranges of `.text`
(44.6 KB) outside any function. Most are alignment padding; the rest are routines reached
only through pointers in data (virtual/callback tables). Without them the boot stopped at
the first indirect call into one. The script adds 924 `FUN_*` records, split at the 637
addresses that data words or `jal` instructions in the gaps point to.

**Label trimming (`--trim-labels`, optional).** The export script emits an `entry_*` record
for every code label referenced from code, i.e. practically every branch target. 24,428 of
the 24,729 `entry_*` records lie inside a function Ghidra already found. For each one the
recompiler emits that stretch of code a second time as a standalone function, although it
independently makes the owning function resumable at the addresses it needs (return
addresses, loop heads, indirect-jump fallbacks, cross-function branch targets).

| | all labels | nested labels trimmed |
|---|---|---|
| CSV records | 32,180 | 7,752 |
| Generated `.cpp` files / size | 32,181 / 186 MB | 7,753 / 115 MB |
| Resumable entry points found by the recompiler | 154,293 | 154,265 |
| Indirect-jump fallback warnings | 3,611 | 2,270 |
| Recompiler errors | 0 | 0 |

Is trimming viable? Evidence so far says yes, with one caveat:
- Both variants boot to exactly the same point; their boot logs (123 lines after removing
  timing lines) are identical.
- Caveat: with the raw map, trimming left 8,926 mid-function addresses without a
  function-table entry (forward branch targets that nothing resumes at). They only matter if
  something jumps to them indirectly from outside their function; the runtime reports that as
  a missing target, so a failure would be loud, not silent. The boot has not got far enough to
  exercise much code, so this is UNVERIFIED beyond early init.
- Recommendation: use the trimmed map for M2 (binary size is the top risk there) and keep the
  untrimmed build as the reference when a missing-target report appears.

## PC build (2026-11-30)

`scripts/build-pc.sh` -> `build/pc/pyrrhic_pc`. Our CMake (`src/platform/pc/`) pulls
`ps2xIOP` and `ps2xRuntime` from the submodule with `add_subdirectory` (submodule untouched,
its own `ps2EntryRunner` not built). Generated code is an object library with unity batches
of 32 files and a precompiled header, like upstream; `register_functions.cpp` is compiled
alone at `-O0`. Handwritten sources are outside that library, so editing them relinks in
about 3 s.

Host: 12 threads, 11 GB RAM (WSL2), GCC 13.3, Release (`-O3`), no LTO, runtime logs and the
per-function log tracker enabled (upstream defaults).

| | all labels | nested labels trimmed |
|---|---|---|
| Full build, wall clock | 606 s | 421 s |
| Unity translation units | about 1,000 | about 240 |
| Binary (unstripped / stripped) | 131.8 MB / 126.2 MB | 74.6 MB / 72.8 MB |
| `.text` | 126.1 MB | 72.7 MB |

- For scale: the guest `.text` is 1.69 MB, so x86-64 code is 43x larger than the MIPS code
  even when trimmed. These builds include the log/tracker macros and `-O3`; `-Os` and
  logging off are not measured yet (M2).
- Adding a file to a unity target reshuffles every batch and recompiles everything; that is
  why the generated code has its own target.
- Compile memory was not a problem at 12 jobs.

## Boot on PC (2026-11-30)

`scripts/extract-elf.sh --all` puts every disc file next to the ELF (the runtime serves
`cdrom0:` from the ELF's directory); `scripts/run-pc.sh [seconds]` runs and summarises.

Disc layout: 15 files in the first volume (boot ELF, `IOPRP300.IMG`, 10 IRX modules,
`GODOFWAR.TOC`, `PART1.PAK`). The image is dual layer: a second ISO 9660 volume follows the
first and holds only `PART2.PAK`; 7z does not see it, so the script reads it directly.

How far it gets:
1. ELF loads, overrides apply, GS is set up, GIF packets are submitted and frames are
   presented; vsync ticks at 60/s. So "first GS frame submitted" is met, by a start-up
   screen.
2. SIF/RPC init, CD init, pad/memory-card service binds and IOP module loads complete.
3. **The game's main loop is not reached.** Boot stops at the first file request (below).

Blockers found, in order, and how each was handled (all in `src/game/scus_97399.cpp`, no
generated code edited):

| # | Symptom | Cause | Fix |
|---|---|---|---|
| 1 | Spins after two SIF DMA sends | Stripped ELF: the SDK's SIF/RPC code is statically linked and speaks the raw SIF command protocol, which the runtime does not emulate (it replaces SDK calls instead) | Rebind 17 SIF / IOP-heap / module-load / IOP-reset routines to runtime handlers. Addresses from `ps2_analyzer`'s SDK signature scan |
| 2 | Spins in CD init | Same, for the drive-command RPC | Rebind `sceCdInit`, `sceCdMmode`, `sceCdSync`, `sceCdSyncS`; file I/O `sceFsInit`, `sceFsReset`, `sceOpen`, `sceClose`, `sceRead` rebound as well |
| 3 | - | `sceCdReadDvdDualInfo` has no runtime handler | Own handler reporting a single-layer disc (ASSUMPTION: fine while both PAKs are served by name) |
| 4 | Modules requested from a development-host path that does not exist on the disc | The game picks disc vs. dev host from `argv[0]`; the runtime passes no arguments | Call the game's routine with the `argv[0]` a retail boot passes |
| 5 | Hard error | The SDK debug-console write is bound to a runtime handler that only raises "unimplemented" | Own handler printing the text on the host |
| 6 | Indirect call to an unregistered address | Function missing from the Ghidra map | Gap functions (previous section) |
| 7 | **Open.** The sound client reports, endlessly, that the IOP never returned a reply | See below | None yet |

Blocker 7: the game does not use the SDK's file I/O for its data. File requests are sent as
"external" commands through the sound driver's RPC service (0x123456) to the game's own IOP
module, `SMPD_IOP.IRX`. The sound driver answers ordinary commands (function numbers 0x0
and 0x4D returned well-formed replies) but the external commands (0x68 at start-up; 0x4C for the first
open, seen only when replies were faked during diagnosis) come back empty, and the game
polls forever. Cause UNVERIFIED;
the likely one is that the stock IOP layer runs an RPC handler as a one-shot call that
cannot block, while this handler has to wait for another IOP thread. Options: (a) fix the
handler execution in the PS2Recomp fork, (b) implement the game's file service natively on
the EE side as an override. This is the same question as M3's "run the IRX vs. HLE" item,
so it is carried into M3 rather than hacked around here.

### Names and numbers hit during boot

- Unimplemented syscalls: none reported (0 "Unimplemented PS2 syscall" lines).
- Unimplemented runtime stubs hit: `sceTtyInit` (when bound; left to the game's own code
  instead), `sceTtyWrite` (replaced). Missing handler: `sceCdReadDvdDualInfo`.
- Kernel syscall wrappers bound by the Ghidra export: 47 (thread, semaphore, interrupt,
  DMAC, SIF DMA/register, GS IMR/CRT, cache, TLB, OSD config).
- SDK routines rebound by the override: 26 (17 SIF/IOP, 4 CD, 5 file I/O), plus 3 own
  handlers.
- SDK libraries identified in the ELF by the analyzer (91 routines with runtime handlers,
  281 without): SIF cmd/rpc, loadfile, iopheap, fileio, libcdvd (init and drive commands
  only), libpad2 + libdbc, libmc2, libmpeg + libipu, libgraph, libdma, libscf, deci2/tty.
- IOP modules loaded, all from the disc and run by the IOP interpreter: `SIO2MAN`,
  `DBCMAN`, `SIO2D`, `MC2_D`, `DS2U_D`, `LIBSD`, `989NOMID` (989snd 3.1.7), `SMPD_IOP`,
  plus one module loaded from an EE memory buffer. `IOPRP300.IMG` is on the disc but was
  not requested before the stop. Without `argv[0]` the runtime fell back to its HLE
  providers for `SIO2MAN`, `DBCMAN`, `SIO2D`, `LIBSD` and had none for `MC2_D`, `DS2U_D`,
  `989NOMID`, `SMPD_IOP`.
- RPC services bound: 0x80001300, 0x8000131C, 0x8000131E, 0x8000131F (pad / memory-card
  family, UNVERIFIED which is which), 0x123456 and 0x123457 (989snd main and loading).
- RPC calls seen: 0x80001300 fn 0x80001363, 0x80001304; 0x123456 fn 0x0, 0x68. With sound
  replies faked during diagnosis the game went on to 0x80001300 fn 0x80001301 and 0x123456
  fn 0x4D, 0xA, 0x4C.
- Executable `.data` (open question 8): Ghidra's records extend past the end of `.text`
  into `.data`, and the analyzer flags possible self-modifying code in the CD library.
  Still UNVERIFIED whether any of it runs.
