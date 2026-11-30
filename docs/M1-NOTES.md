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
- Update after the boot reached the main loop (see "Boot on PC"): both variants still behave
  the same over a 75 s run - same files opened, same number of frames, **no missing-target
  report in either build**. The logs differ only in how timing-dependent lines interleave.
  Completion routines that start at a label between two functions (the file layer has two)
  are reached through the function table in both builds. Still UNVERIFIED beyond the
  front-end: nothing past the first data loads has run yet.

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
   presented.
2. SIF/RPC init, CD init, pad/memory-card service binds and IOP module loads complete.
3. The game's file module is initialised (natively, see below), the first archive file is
   read in full (3.6 MB in 95 blocking reads), two sound banks are requested and 239 sounds
   queried.
4. **The game's main loop runs.** Its end-of-frame routine is entered once per guest field,
   every frame submits display lists (about 550 DMA transfers in 75 s) and three more
   archive files are opened and read with asynchronous requests. So the M1 criterion
   "reaches the main loop" is met. What is on screen was not inspected (headless runs).
   A 5-minute run stays in this state: 480 frames, 1,568 DMA transfers, no further file
   opens, no missing-function or unimplemented-syscall reports. Whether the game is waiting
   for input there (no pad is reported) is UNVERIFIED.
5. Speed: the first 60 frames take about 4 s of host time, later ones about 0.7 s each
   (1.4 guest fields per host second); see "Speed" below.

Blockers found, in order, and how each was handled (all in `src/game/`, no generated code
edited, submodule untouched):

| # | Symptom | Cause | Fix |
|---|---|---|---|
| 1 | Spins after two SIF DMA sends | Stripped ELF: the SDK's SIF/RPC code is statically linked and speaks the raw SIF command protocol, which the runtime does not emulate (it replaces SDK calls instead) | Rebind 17 SIF / IOP-heap / module-load / IOP-reset routines to runtime handlers. Addresses from `ps2_analyzer`'s SDK signature scan |
| 2 | Spins in CD init | Same, for the drive-command RPC | Rebind `sceCdInit`, `sceCdMmode`, `sceCdSync`, `sceCdSyncS`; file I/O `sceFsInit`, `sceFsReset`, `sceOpen`, `sceClose`, `sceRead` rebound as well |
| 3 | - | `sceCdReadDvdDualInfo` has no runtime handler | Own handler reporting a single-layer disc (verified harmless, see "Dual layer") |
| 4 | Modules requested from a development-host path that does not exist on the disc | The game picks disc vs. dev host from `argv[0]`; the runtime passes no arguments | Call the game's routine with the `argv[0]` a retail boot passes |
| 5 | Hard error | The SDK debug-console write is bound to a runtime handler that only raises "unimplemented" | Own handler printing the text on the host |
| 6 | Indirect call to an unregistered address | Function missing from the Ghidra map | Gap functions (previous section) |
| 7 | The sound client reports, endlessly, that the IOP never returned a reply | The game's file requests go to its own IOP module through the sound driver; the stock IOP layer never answers them | Native file service on the EE side (next section) |
| 8 | Spins after sending a display list | The game waits for its GS interrupt handler to see the FINISH event. The runtime sets the FINISH bit in the GS status register but never raises the GS interrupt (INTC cause 0); only vertical blank and timers are raised | Raise it through the runtime's scheduler on entry to the game's two draw-wait routines and from its vertical-blank handler (covers wait loops inlined elsewhere) |
| 9 | Runtime frozen in one RPC call (guest time stops) | The SDK memory-card library sends a request to the controller-bus service (0x8000131C). That service is the original `DBCMAN` running on the IOP interpreter without serial hardware behind it; its handler never completes | `sceDbcGetConnection` replaced: reports "nothing connected", so the memory-card routines give up at once. No pads or memory cards until M3/M6 |

Blockers 8 and 9 are gaps in the stock runtime, not in the game: candidates for fixes in
the PS2Recomp fork (M2 on) and for upstream reports.

Not fixed, noted: the override for blocker 4 restores the stack pointer after a nested
guest call. Generated functions can stop at a scheduler checkpoint and be resumed by the
runtime's run loop, in which case the host-side code after the call runs too early. It has
not misbehaved, and the new overrides avoid the pattern (they only tail-call).

### The game's file layer (blocker 7)

Worked out by reading the recompiled EE code and a local Ghidra decompilation of
`SMPD_IOP.IRX` (both stay in `generated/`). Names below are ours.

- Transport: six routines of the sound client library at 0x26C940-0x26CA90 submit a
  "module command" (tag, command number, arguments) to the sound driver service 0x123456:
  blocking / queued / queued with a completion routine, each for "short" commands (five
  argument words, driver function 0x4C) and "data" commands (byte count + pointer, driver
  function 0x68). Queued commands are flushed in batches (driver function 0x4D); the pump
  at 0x26B918 collects replies and calls the completion routines (result word, 64-bit
  argument) on the calling thread.
- The module registers 29 commands (0x00-0x1C) under its tag. Sent during this boot:
  0x01 initialise, 0x02 set an option, 0x03 load a sound bank from EE memory, 0x06 read,
  0x07 close, 0x0A play a sound, 0x0D load a sound bank from disc, 0x0F open, 0x10 set a
  group mask, 0x13 query a sound, 0x1A marker (returns its argument). Understood but not
  sent yet: 0x04 free a memory bank, 0x05 and 0x1B open variants, 0x08 buffered-bytes
  query, 0x0B/0x0C/0x18 sound parameter / stop / pause, 0x0E free a disc bank, 0x1C option
  swap. 0x11 has no handler; 0x12, 0x14 and 0x17 do nothing visible. Not analysed: 0x00,
  0x09, 0x15, 0x16, 0x19.
- Initialise passes seven words: device mode, two EE blocks with their sizes (0x20 and
  0x280 bytes), a dual-layer flag and the second layer's start sector. The module mirrors
  its state into the 0x280-byte block, which the EE reads directly: an update counter,
  5 memory-bank slots (8 bytes each, from 0x004), 8 disc-bank slots (0x20 bytes each, from
  0x02C: handle, kind, name, flags with a 12-bit generation and "loaded" bits), 6 file
  records (0x30 bytes each, from 0x12C: size, bytes of the read in progress, state,
  position, ..., name) and the disc state at 0x278.
- EE file object: handle (-1 closed, -2 open pending), flags (0x200 = blocking, 0x4000 =
  read in progress), size, position. Open sends the name (at most 15 characters, **no
  extension**) and flags; the module appends an extension chosen by the flags (four low
  bits and bits 0x20/0x40/0x80; seven extensions) and upper-cases it. Opening a name that
  is already open returns the same handle. At most 6 files are open at once. Reads are
  sequential; there is no seek command. The main loader reads in multiples of 0x4000
  bytes into a ring buffer.
- Names resolve through `GODOFWAR.TOC`: 1,669 records of 24 bytes (12-byte name, archive
  index, size in bytes, start sector inside that archive) plus an empty terminator; 955
  distinct names. 235 names are repeated (up to 20 copies, in one or both archives);
  sampled copies are byte-identical, so the first one is used. 469 names exist only in
  `PART1.PAK`, 387 only in `PART2.PAK`, 99 in both. Six extensions occur in the table.
- On the disc the module walks the ISO 9660 directories itself and reads raw sectors; none
  of that is reproduced. The native service opens the three files by name.

Implementation: `src/hal/file_system.h` (interface), `src/platform/pc/pc_file_system.cpp`
(host directory), `src/game/pak_archive.*` (table of contents, handles; platform neutral),
`src/game/scus_97399_files.cpp` (replaces the six submit routines for the game's tag,
wraps the pump, maintains the status block). Commands for other tags still reach the sound
driver. Sound is not implemented: banks report as loaded and empty, so the game's sound
objects settle instead of waiting (M5).

### Dual layer

`sceCdReadDvdDualInfo` is called once, with pointers straight into the module's
initialise block (its sixth and seventh words); no other use was found. The module needs the values to
find the second layer's directory on a real disc. The native service ignores them. Check:
with `PYRRHIC_PREFER_ARCHIVE=1` a boot file that has copies in both archives is read from
`PART2.PAK`, and the run is identical (same frames, no short reads). The "single layer"
answer therefore holds for this design. UNVERIFIED: files that exist only in `PART2.PAK`
(none is loaded before the front-end).

### Speed

Measured on the host of the PC build section, all-label build, 75 s runs.

| Build | First 60 frames | Later frames | Guest fields per host second |
|---|---|---|---|
| Upstream defaults (aggressive logs + function tracker on) | 4.2 s | about 0.7 s each | 1.4 |
| Same, trimmed labels | 4.2 s | about 0.7 s each | 1.4 |
| Trimmed labels, aggressive logs and tracker off (`-DPS2X_ENABLE_AGRESSIVE_LOGS=OFF`) | 4.4 s | about 0.75 s each | 1.4 |

- The logging macros are not the cost on PC (binary 70.5 MB instead of 74.6 MB, same speed).
- `PYRRHIC_PROFILE=1` samples the main guest thread's program counter every millisecond:
  once the front-end data is loaded, **99% of the samples sit in the SDK's DMA send
  routine**, called from the game's routine that sends a display list. The guest is not
  executing code there: the runtime processes the whole VIF1/GIF chain synchronously inside
  that register write. So the time goes to the stock runtime's VIF1 / VU1-interpreter / GS
  path, not to recompiled game logic. Which of the three dominates is UNVERIFIED (no host
  profiler installed; the GS thread itself is idle).
- Consequence for M2: PC frame time says nothing about game-logic cost. The logic
  benchmark has to exclude or stub the display-list path, which the 3DS build replaces
  anyway (M4).

### Names and numbers hit during boot

- Unimplemented syscalls: none reported (0 "Unimplemented PS2 syscall" lines), also with
  the main loop running.
- Unimplemented runtime stubs hit: `sceTtyInit` (when bound; left to the game's own code
  instead), `sceTtyWrite` (replaced). Missing handler: `sceCdReadDvdDualInfo`. Missing in
  the runtime: GS interrupt on FINISH/SIGNAL; services 0x8000131C/1E/1F (controller bus,
  only reachable through the original modules).
- Kernel syscall wrappers bound by the Ghidra export: 47 (thread, semaphore, interrupt,
  DMAC, SIF DMA/register, GS IMR/CRT, cache, TLB, OSD config).
- SDK routines rebound by the override: 26 (17 SIF/IOP, 4 CD, 5 file I/O), plus 4 own
  handlers (dual-layer query, debug console, argv, controller-bus connection) and 10
  wrapped game/library routines (6 submits, pump, 2 draw waits, vertical-blank handler).
- Interrupt handlers registered by the game: GS (cause 0) and vertical blank (cause 2);
  the SDK registers two more.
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
- RPC calls seen: 0x80001300 fn 0x80001363, 0x80001304, 0x80001301; 0x123456 fn 0x0, 0xA,
  0x4D (ordinary sound commands, answered by the sound driver); 0x8000131C once before
  blocker 9 was handled. Functions 0x4C and 0x68 of 0x123456 no longer reach the IOP for
  the game's tag.
- Archive files opened up to the front-end: 4 (3.6 MB, 3.6 MB, 0.5 MB, 2.0 MB), all with
  the first of the seven extensions.
- Executable `.data` (open question 8): Ghidra's records extend past the end of `.text`
  into `.data`, and the analyzer flags possible self-modifying code in the CD library.
  Still UNVERIFIED whether any of it runs.
