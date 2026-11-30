# Hardware

Figures are from public documentation and memory, **not measured by us**; treat every number
as an ASSUMPTION until checked on hardware. Rows marked ✔ were verified in this repo's tools.

## Comparison

| | PS2 | Old 3DS / 2DS | New 3DS / New 2DS |
|---|---|---|---|
| CPU | EE: MIPS R5900, ~295 MHz, 64-bit with 128-bit GPRs/MMI | ARM11 MPCore (ARMv6K), 2 cores, 268 MHz | ARM11 MPCore, 4 cores, 804 MHz (when speedup enabled) + L2 cache |
| FPU / SIMD | FPU + VU0 (4-wide float), VU1 (dedicated geometry processor) | VFPv2 scalar, **no NEON** | same, **no NEON** |
| Second CPU | IOP: MIPS R3000A ~37 MHz, 2 MB RAM | (ARM9 security processor, not usable) | same |
| Main RAM | 32 MB (✔ `PS2_RAM_SIZE` in PS2Recomp) + 16 KB scratchpad | 128 MB FCRAM, ~64 MB for an app | 256 MB FCRAM, ~124 MB for an app |
| VRAM | 4 MB (✔ `PS2_GS_VRAM_SIZE`) | 6 MB | 6 MB |
| GPU | GS: rasteriser only, no T&L, very high fill rate, 1 texture stage, multipass | PICA200: fixed-function fragment pipeline (6 TexEnv stages), programmable vertex (and geometry) shaders, ~OpenGL ES 1.1+ feature level | same GPU |
| Output | 640x448i typical | 400x240 top (800x240 in 3D), 320x240 bottom | same |
| Audio | SPU2: 48 ADPCM voices, 2 MB sound RAM, 48 kHz | DSP via `ndsp`: 24 channels, PCM8/16 + ADPCM, ~32.7 kHz | same |
| Storage | DVD (~4.7 GB), 8 MB memory card | SD card | microSD |
| Input | DualShock 2: 2 sticks, pressure-sensitive buttons, L3/R3 | Circle Pad, D-pad, ABXY, L/R, touch | + C-Stick, ZL/ZR |

Homebrew specifics (ASSUMPTION): a `.3dsx` run from the Homebrew Launcher inherits the memory
layout of the title it took over; ~64 MB (Old) / ~124 MB (New) is the usual application
region, split between the normal heap and the linear heap (GPU-visible memory). The 804 MHz
mode and L2 cache must be enabled explicitly on New 3DS. Azahar does not model CPU speed
accurately, so performance numbers must come from real hardware.

## Main porting challenges

### 1. CPU budget
The EE alone is nominally faster than the Old 3DS CPU, and the PS2 also had VU0/VU1 and the
IOP running in parallel. Static recompilation removes decode overhead but each MIPS
instruction still becomes one or more ARM instructions, with all guest registers living in
memory. Old 3DS needs the logic to run several times more efficiently than 1:1. This is the
M2 question.

### 2. 128-bit EE registers on a 32-bit ARM
`R5900Context` stores 32 GPRs as `__m128i` (✔). Most game code uses only the low 32/64 bits,
but every access goes through SSE-style macros, which PS2Recomp's ARM targets map to NEON
(✔). We need scalar code (options: ARCHITECTURE.md open question 2). 64-bit ops on ARMv6 cost
two instructions plus carries; MMI ops become loops. Context is ~1 KB+ and will thrash the
3DS's small L1 cache if accessed carelessly.

### 3. VU1 microcode
Games upload their own vertex programs to VU1 for transform, lighting, clipping and skinning.
PS2Recomp interprets VU1 (✔ `ps2_vu1_*.cpp`) and its README states VU/GS performance is "very
bad" even on PC. Interpreting it on ARM11 is out of the question; replacement strategy is in
ARCHITECTURE.md (rendering path).

### 4. GS fill rate and feature mismatch
PS2 games lean on huge fill rate: multipass texturing, full-screen framebuffer effects,
heavy alpha blending. PICA200 has far less fill rate, 6 MB VRAM, textures up to 1024x1024 in
its own tiled formats (incl. ETC1), and no arbitrary framebuffer reads. Upstream's GS is a
multi-threaded CPU rasteriser (✔), unusable here. Hence the demake: fewer passes, smaller
textures, cut effects, 400x240.

### 5. Memory budget under title takeover (Old 3DS)
Budget against 64.00 MB (✔ measured on the Old 3DS XL under the Homebrew Launcher, M2-NOTES.md;
other rows still UNVERIFIED). Measured free with only a minimal runtime loaded: 9.7 MB.

| Item | Size |
|---|---|
| Guest RAM | 32 MB |
| Recompiled code + function table | 21.6 MB (✔ M2-NOTES.md: 19.9 MB code at `-Os`, 1.7 MB table) |
| IOP RAM (if emulated) | 2 MB |
| Textures/vertex buffers in linear heap | several MB |
| Audio buffers, file cache, stacks | few MB |

The Vita target reserves 96 MB of heap (✔) - more than the Old 3DS has in total. Guest VRAM
(4 MB) can be dropped if the GS is HLE'd. Fitting on Old 3DS probably requires trimming guest
RAM or the binary; New 3DS has headroom.

### 6. IOP and file I/O
PS2Recomp runs the game's original IRX modules (disc, pad, sound, memory card) on an R3000A
interpreter (✔). That costs CPU and needs the IRX files from the user's disc. SD card I/O is
slow for seeks; disc streaming assumptions may break.

### 7. Audio
SPU2 has 48 voices with ADSR and reverb; `ndsp` has 24 channels and no SPU2-style reverb.
Needs voice prioritisation/mixing on the CPU we don't have spare.

### 8. Input
Old 3DS has no second stick or L2/R2/L3/R3; the game uses the right stick (dodge) and all
shoulder buttons (UNVERIFIED mapping). Needs a remap scheme per model.

### 9. Toolchain scale
Compiling the whole recompiled game with devkitARM (GCC 16.1 ✔) and fitting the result in a
`.3dsx`; exceptions/RTTI/iostream cost on a bare-metal newlib target.
