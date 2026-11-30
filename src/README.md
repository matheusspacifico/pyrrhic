# src/

Handwritten code only; recompiler output lives in `generated/`. Subdirectories (`hal/`,
`platform/3ds/`, `platform/pc/`, `game/`) are created as milestones need them - see
"Our layers" in docs/ARCHITECTURE.md.

- `hal/` - platform-neutral interfaces (so far: `file_system.h`).
- `platform/pc/` - PC runner build and the PC side of the HAL.
- `game/` - overrides for the supported build, keyed by ELF name + CRC, and the game's
  file service (`pak_archive.*`, `scus_97399_files.*`).
