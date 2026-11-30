# src/

Handwritten code only; recompiler output lives in `generated/`. Subdirectories (`hal/`,
`platform/3ds/`, `platform/pc/`, `game/`) are created as milestones need them - see
"Our layers" in docs/ARCHITECTURE.md.

- `hal/` - platform-neutral interfaces (so far: `file_system.h`, `clock.h`).
- `simd/` - scalar stand-ins for the SSE types the runtime headers use (no NEON on ARM11).
- `runtime/` - pieces compiled with or next to the generated code: lean memory access,
  instruction counting, guest snapshots, the minimal benchmark runtime.
- `platform/pc/` - PC runner build, the PC side of the HAL, the PC benchmark build.
- `platform/3ds/` - 3DS benchmark build (the only place that includes `<3ds.h>`).
- `game/` - overrides for the supported build, keyed by ELF name + CRC, and the game's
  file service (`pak_archive.*`, `scus_97399_files.*`).
