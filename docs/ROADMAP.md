# Roadmap

Each milestone has exit criteria that can be checked by running something.
**Current milestone: M1.**

## M0 - Toolchain  ✅ done

- [x] devkitPro + 3ds-dev installed; `simple_tri` builds to `.3dsx`.
- [x] Repo initialised, PS2Recomp submodule added.
- [x] Docs, layout, game-data guard (this scaffolding).

## M1 - PC recompilation pipeline  ⬅ current

Goal: the game's ELF recompiles and boots on PC with stock PS2Recomp.

1. ~~Build PS2Recomp host tools on WSL; `ps2x_tests` passes.~~ done (`scripts/build-ps2recomp.sh`)
2. ~~`scripts/extract-elf.sh`: pull `SCUS_973.99` and `SYSTEM.CNF` from the user's image into
   `generated/disc/`.~~ done
3. ~~Ghidra: import ELF, run `ExportPS2Functions.java` -> `generated/config/*.toml` + `.csv`.~~
   done (`scripts/ghidra-export.sh`)
4. ~~`ps2_recomp` with output set to `generated/recomp/`; stats in `docs/M1-NOTES.md`.~~ done
5. PC runner target (our CMake, in `src/platform/pc/`) that compiles `generated/recomp/` and
   links `ps2_runtime` without touching the submodule.

Exit criteria:
- [x] `ps2x_tests` passes locally (523/523, 2026-11-29).
- [x] Recompiler finishes with zero fatal errors; stats recorded (docs/M1-NOTES.md).
- [ ] Generated code compiles and links on PC.
- [ ] Runner reaches the game's main loop (first vsync wait / first GS frame submitted), even
      if nothing is drawn correctly.
- [ ] List of unimplemented syscalls/stubs/IRX modules hit during boot is written down.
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
      (Thresholds are initial guesses; revise before measuring, not after.)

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

- [x] Project name: **Pyrrhic**.
- [x] Icon/banner artwork: originals in `assets-original/` (48x48 icon, 256x128 banner).
- [ ] Wire icon/banner into the 3DS build (`smdhtool`, with the first Makefile in M2).
- [x] Recompiler TOML/CSV: not committed (LEGAL.md).
- [ ] Fork PS2Recomp for the 3DS platform work (start of M2); keep it rebased on upstream.
- [ ] Verify third-party licenses pulled in via PS2Recomp.
- [ ] CI: build handwritten code + run the game-data check.
