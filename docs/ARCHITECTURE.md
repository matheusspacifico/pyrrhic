# Architecture

```
 user's disc image (game/)
        │ extract (local)
        ▼
 SCUS_973.99 ──► Ghidra + ExportPS2Functions.java ──► TOML + CSV   (generated/config/)
        │                                                │
        └──────────────► ps2_recomp ◄────────────────────┘
                              │
                              ▼
                 generated/recomp/*.cpp  (one C++ function per guest function)
                              │ compiled twice
              ┌───────────────┴───────────────┐
              ▼                               ▼
        PC runner (M1)                  3DS app (.3dsx)
   ps2xRuntime + raylib           our runtime core + HAL + 3DS backends
```

## PS2Recomp components (as read at commit `ccc1655`)

| Component | Role | Used by us |
|-----------|------|-----------|
| `ps2xRecomp` (`ps2_recomp`) | TOML + ELF -> C++. Decodes R5900 incl. MMI and VU0 macro ops. Emits `ps2_recompiled_functions.{h,cpp}` or one `.cpp` per function, `ps2_recompiled_stubs.h`, `register_functions.cpp` into `general.output`. | Host tool, M1+ |
| `ps2xAnalyzer` (`ps2_analyzer`) | ELF -> TOML by heuristics/DWARF/SCE symbol DB. Fallback only; upstream recommends Ghidra for retail games. | Fallback |
| `ps2xRecomp/tools/ghidra/ExportPS2Functions.java` | Ghidra script: exports function-map CSV + ready TOML. Preferred input path. | M1 |
| `ps2xRuntime` | Guest memory (32 MB RAM, scratchpad, 4 MB GS VRAM), `R5900Context`, function table, syscall dispatch, EE thread scheduler, GS (CPU software rasteriser), VIF1/VU1 interpreters, IPU, audio, pad, VFS, game-override hooks. Host I/O through raylib. | PC as-is; 3DS: partially (see below) |
| `ps2xIOP` | R3000A interpreter running the game's original IRX modules + virtual IOP kernel, with HLE fallbacks (MCSERV, LIBSD, DBCMAN). | PC as-is; 3DS: open question |
| `ps2xStudio` | Desktop GUI around the tools. | No |
| `ps2xTest` | Unit tests for decoder, codegen, runtime, GS, VU, IOP. | M1 sanity check; reference for our scalar SIMD |

Generated functions have the signature
`void name(uint8_t* rdram, R5900Context* ctx, PS2Runtime* runtime)` and use macros from
`ps2_runtime_macros.h`. Unresolved jumps go through `runtime->lookupFunction(addr)`.
Per-game fixes go in "game overrides" registered by ELF name/entry/CRC.

### How the Vita / Android targets differ from PC

- **Build:** runtime only (`PS2X_BUILD_RECOMP/ANALYZER/TEST/STUDIO=OFF`); recompilation is
  always done on a PC. ELF path is baked in with `PS2X_DEFAULT_BOOT_ELF` (no argv).
- **SIMD:** ARM targets define `USE_SSE2NEON`; SSE intrinsics map to NEON.
- **Host layer:** still raylib; the GS stays a CPU software renderer shown as a texture.
- **Memory:** Vita reserves a 96 MB newlib heap.
- Platform code is `#ifdef PLATFORM_VITA` / `__ANDROID__` inside shared files, not a
  separate backend layer.

Takeaway: the Vita port is a build-system reference, not a runtime we can reuse. It assumes
NEON, ~100 MB of heap, host threads, GLES via raylib and a CPU fast enough for a software GS.
The 3DS has none of these.

## Our layers

1. **Generated code** (`generated/recomp/`) - never edited by hand, never committed.
2. **Runtime core** - context, guest memory, function lookup, syscalls, EE threads.
   Starts from PS2Recomp's headers so generated code compiles unchanged.
3. **HAL** (`src/hal/`) - narrow interfaces for what the runtime needs from "hardware":
   `Gs` (GIF packets / privileged regs), `Vif1/Vu1`, `Spu2`, `Pad`, `Cdvd/File`, `Timer/VSync`,
   `MemoryCard`.
4. **Backends** - `src/platform/pc/` (wraps upstream implementations, for A/B testing) and
   `src/platform/3ds/` (citro3d, ndsp, hid, sdmc).
5. **Game overrides** (`src/game/`) - per-build address bindings: replace or skip guest
   functions (e.g. bypass a VU1 path with a native routine).

### Rendering path (planned, M4)

Guest code builds VIF1/GIF packets -> DMA. Instead of interpreting VU1 microcode and
rasterising GS primitives on the CPU, intercept as high as possible:

- Preferred: hook the game's own draw-submission functions via overrides and feed model data
  to PICA200 vertex shaders (transform/lighting/skinning on the GPU).
- Fallback: HLE each VU1 microprogram as a native routine (or a picasso shader) keyed by
  microprogram hash; translate resulting GS primitives into citro3d draw calls.
- GS state (alpha blend, ztest, texture env) mapped to PICA TexEnv/blend state where possible;
  unsupported effects dropped or approximated.

## Open questions

1. **Reuse vs. rewrite of `ps2xRuntime` on 3DS** - DECIDED (DECISIONS.md #15): fork
   PS2Recomp and add a 3DS platform + backend seams, starting at M2. The runtime hard-depends
   on raylib, `std::thread`, `std::filesystem`, FFmpeg and SSE intrinsics. M1 uses upstream
   unmodified.
2. **128-bit registers without NEON.** `R5900Context::r` is `__m128i[32]`, and the macros use
   ~135 SSE intrinsics. Options: a scalar `__m128i` shim header (drop-in, slow-ish), or change
   codegen so plain 32/64-bit ops touch only the low words (needs recompiler changes).
   MEASURED in M2: the shim (`src/simd/`) works unchanged on ARM11 and matches SSE, but
   game code runs at 4.18 M guest instructions/s on Old 3DS, far too slow (M2-NOTES.md).
3. **Memory on Old 3DS.** Budget in HARDWARE.md #5; size of the recompiled ARM code is unknown
   until M2 (M1-NOTES.md). MEASURED: 21.6 MB image, 9.7 MB free next to 32 MB of guest RAM
   and a minimal runtime. Can guest RAM be trimmed? UNVERIFIED.
4. **EE threading model.** Upstream runs the game on a host thread and uses a C++ exception
   (`EeDispatcherTransfer`) to return to the dispatcher. 3DS threads are cooperative within a
   core and exceptions are slow on ARM; may need fibers/longjmp.
   MEASURED: 42.6 us per throw through eight frames on Old 3DS; fine at a few per frame.
   Seen in M1: a generated function can also return early at a scheduler checkpoint and be
   resumed later, so host code that calls a guest function cannot assume it has finished
   when the call returns (overrides only tail-call for that reason).
5. **IOP.** PARTLY ANSWERED (M1-NOTES.md, DECISIONS.md #23-27): the game loads 9 modules.
   Its own file module is replaced natively on the EE side, so files need no IOP at all.
   Still open: sound (the sound driver plus the game module's bank/stream commands), pads
   and memory cards (the original controller-bus module does not work on the interpreter).
   If those are also done natively, the 3DS build may not need an IOP interpreter.
6. **VU0 macro ops / FPU semantics.** PS2 floats are not IEEE (no NaN/Inf, clamping).
   Upstream emulates this; cost on VFPv2 unknown.
7. **Indirect calls.** `lookupFunction` cost per `jalr` on ARM11 (hash vs. direct table).
   The table is a direct array (1.65 MB). A synthetic call/return loop through the
   dispatcher runs at 8.8 M guest instructions/s on Old 3DS (M2-NOTES.md).
8. **Does GoW use self-modifying code, overlays or code loaded at runtime?** UNVERIFIED.
   Static recompilation cannot see code that is not in the main ELF.
9. **Asset pipeline.** Where conversion happens (PC script vs. on-device at install) and the
   on-SD layout.
10. **Compile time / link size.** Tens of thousands of generated functions with devkitARM;
    unity builds and `-Os` vs `-O2` trade-offs to be measured. MEASURED: about 4 minutes
    for the generated code at `-Os` in unity batches of 32; 19.0 MB (`-Os`, lean memory
    macros) vs about 24 MB (`-O2`); the function table must be built as data (M2-NOTES.md).
