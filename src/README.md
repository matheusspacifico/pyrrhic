# src/

Handwritten code only (GPL-3.0). Planned layout, created as milestones need it:

- `hal/`           PS2-hardware abstraction interfaces (GS/VIF, SPU2, pad, CDVD, timers)
- `platform/3ds/`  3DS backends (citro3d, ndsp, hid, romfs/sdmc) and `main`
- `platform/pc/`   thin PC runner used for M1 and for A/B testing against the 3DS build
- `game/`          per-build game overrides (address bindings, patches) - no game code or data

Recompiler output never goes here; it lives in `generated/` (gitignored).
