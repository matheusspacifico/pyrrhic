# Roadmap

Each milestone has exit criteria that can be checked by running something.
**Current milestone: M1.**

## M0 - Toolchain  ✅ done

devkitPro toolchain builds a `.3dsx`; repo, submodule, docs and game-data guard in place.

## M1 - PC recompilation pipeline  ⬅ current

Goal: the game's ELF recompiles and boots on PC with stock PS2Recomp.

Done: host tools build, ELF extraction, Ghidra export, function-map fixes, recompilation,
PC runner (`src/platform/pc/`), first boot (scripts in CLAUDE.md, results in
`docs/M1-NOTES.md`).

Open: the game's file requests to its own IOP module are not answered by the stock IOP
layer, so boot stops before the main loop (M1-NOTES.md, blocker 7). Needs a decision: fix in
the PS2Recomp fork or implement the file service natively (same question as M3).

Exit criteria:
- [x] `ps2x_tests` passes locally (523/523, 2026-11-29).
- [x] Recompiler finishes with zero fatal errors; stats recorded (docs/M1-NOTES.md).
- [x] Generated code compiles and links on PC (606 s, 132 MB; 421 s, 75 MB with trimmed labels).
- [ ] Runner reaches the game's main loop (first vsync wait / first GS frame submitted), even
      if nothing is drawn correctly. PARTIAL: a start-up frame is submitted and presented,
      but the main loop is not reached (blocked on file I/O through the IOP).
- [x] List of unimplemented syscalls/stubs/IRX modules hit during boot is written down
      (up to the point the boot stops).
- [ ] `scripts/check-no-game-data.sh --all` is clean.

Stretch: title screen or first in-game frame visible on PC.

## M2 - 3DS logic benchmark (go / no-go)

Goal: measure whether an Old 3DS can run the game logic.

1. 3DS build of the runtime core (context, memory, dispatch) with graphics/audio/IOP stubbed.
2. Scalar 128-bit register implementation (no NEON); validated against PC results.
3. `bench/`: (a) synthetic micro-benchmarks, (b) the recompiled game compiled for ARM11,
   (c) if feasible, replay of a logic-only workload captured from the PC build.
4. Measure memory: binary size, heap after init, free linear/app heap.

Exit criteria:
- [ ] `.3dsx` with the full recompiled code links and launches on Old 3DS hardware.
- [ ] Reported on-device: emulated EE instructions/second, ms per logic frame (if a frame
      can be driven), binary size, peak memory.
- [ ] New 3DS: no hardware available. Estimate by scaling Old 3DS results (clock ratio 3x,
      L2 cache ignored) and label the result an ESTIMATE; Azahar only proves it boots.
- [ ] Decision recorded in `docs/DECISIONS.md`:
      - **Go (Old 3DS):** logic frame <= 25 ms average (leaves ~half of a 20 fps frame for
        render/audio) and everything fits in memory with >= 8 MB to spare.
      - **New 3DS only:** fails the above on Old 3DS, passes on the scaled estimate. Risky:
        development would continue without a device to verify on.
      - **No-go:** fails on both -> stop and write up.
      (Thresholds accepted in DECISIONS.md #17; revise before measuring, not after.)

## M3 - File I/O and IOP

- [ ] Game files read from SD (`sdmc:/3ds/<app>/...`) through the CDVD/file HAL.
- [ ] Decision made: run original IRX on `ps2xIOP`'s interpreter vs. HLE the game's RPC services.
- [ ] Boot proceeds past all module loads and the first file reads on 3DS, logged over 3dslink.
- [ ] Memory card save/load round-trips to SD.

## M4 - Rendering

- [ ] GS/VIF capture format defined; PC build can dump a frame's draw list (local only).
- [ ] VU1 strategy chosen (see ARCHITECTURE.md) and implemented for the game's microprograms.
- [ ] citro3d backend draws untextured world geometry, then textured, then skinned characters.
- [ ] Offline asset conversion (user's machine): textures to PICA formats, optional decimation.
- [ ] First level renders recognisably at >= 15 fps on the primary target.

## M5 - Audio

- [ ] SPU2/libsd calls mapped to ndsp; SFX play with correct pitch/volume.
- [ ] Streamed music and voice play without underruns for 10 minutes.

## M6 - Input

- [ ] DualShock 2 mapped to 3DS controls incl. right stick substitute (C-Stick on New 3DS;
      scheme for Old 3DS TBD); analog and pressure-sensitive reads behave.
- [ ] Remap table documented.

## M7 - First playable

- [ ] Cold boot -> new game -> first level -> first combat encounter completed on hardware,
      3 runs in a row without a crash.
- [ ] Frame-time and memory overlay available in debug builds.
- [ ] README has complete build-from-your-own-disc instructions verified on a clean clone.

## Later (unordered)

FMV, full-game playthrough, performance passes, New 3DS extras, other regions.

## Side tasks

- [ ] Wire icon/banner into the 3DS build (`smdhtool`, with the first Makefile in M2).
- [ ] Fork PS2Recomp for the 3DS platform work (start of M2); keep it rebased on upstream.
- [ ] Verify third-party licenses pulled in via PS2Recomp.
- [ ] CI: build handwritten code + run the game-data check.
