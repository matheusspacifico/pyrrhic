# Product

## Vision

Play God of War (PS2) natively on a Nintendo 3DS, from the user's own copy: the original
game logic, statically recompiled, with presentation rebuilt for the handheld.

## Scope

- One game build: **NTSC-U, SCUS-97399**. Other regions/revisions are out of scope until
  first playable.
- **Logic: faithful.** Combat, AI, physics, scripting and level flow come from the recompiled
  executable, unmodified where possible.
- **Presentation: demake.** Lower-poly or decimated geometry, simplified effects, reduced
  texture and screen resolution (400x240), rendered with citro3d on the PICA200.
- **Distribution: source only.** Users build from their own disc image.

## What "done" means

Which target is primary is decided by the M2 benchmark (docs/ROADMAP.md).

| | Old 3DS / 2DS | New 3DS / New 2DS |
|---|---|---|
| Frame rate target | 20 fps stable (logic may run at a reduced tick if the game tolerates it - UNVERIFIED) | 30 fps stable |
| Content | Full game start to credits | Full game start to credits |
| Video (FMV) | May be skipped or replaced by a still | Reduced-resolution playback if feasible |
| Audio | SFX + music, reduced quality allowed | SFX + music + voice |
| Saves | Working, stored on SD | Working, stored on SD |
| Status if M2 fails | Dropped (documented), not half-supported | Primary target |

"First playable" (both targets): boot to the first level, control the player, finish the
first combat encounter without a crash.

## Non-goals

- Not an emulator, and not a general PS2-on-3DS solution.
- No distribution of game code, assets, prebuilt `.3dsx`/`.cia`, or "asset packs".
- No visual parity with the PS2 version; no 60 fps target.
- No stereoscopic 3D (may be revisited after first playable).
- No online features, no DRM circumvention tooling, no disc-dumping tooling.
- No official-looking branding: no Sony art, logos or the game's name as the app name.

## Bring your own copy

1. The user owns the PS2 game and dumps their own disc.
2. The disc image goes in `game/` on their machine.
3. Scripts extract the ELF and data locally, run the recompiler locally and build locally.
4. Game data is converted locally and copied to the user's own SD card.

Nothing derived from the game leaves the user's machine through this project.
