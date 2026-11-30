<p align="center"><img src="assets-original/banner-wide.png" alt="Pyrrhic banner (original artwork)"></p>

# Pyrrhic

A native Nintendo 3DS port of God of War (PS2) via static recompilation.

> **Status: early planning.** Nothing is playable. See [docs/ROADMAP.md](docs/ROADMAP.md).

> **Not affiliated with or endorsed by Sony Interactive Entertainment. All trademarks belong
> to their respective owners.**

## What this is

The game's PS2 executable is translated ahead of time from MIPS to C++ with
[PS2Recomp](https://github.com/ran-j/PS2Recomp), then compiled for the 3DS and linked against
a handwritten runtime that replaces the PS2 hardware with 3DS equivalents. The goal is
faithful game logic with a simplified ("demake") presentation that fits the 3DS.

## Bring your own copy

**This repository contains no game code, no game assets and no prebuilt binaries, and never
will.** To build it you need your own legally obtained copy of God of War for PS2
(NTSC-U, SCUS-97399) and a disc image you dumped from it yourself. The recompilation runs on
your machine, from your copy. Do not ask for, or share, disc images, extracted files or
builds here.

## Setup

Requirements: Linux or WSL2, [devkitPro](https://devkitpro.org/wiki/Getting_Started) with the
`3ds-dev` group, CMake 3.21+, a C++20 host compiler, and a 3DS with
[Luma3DS](https://github.com/LumaTeam/Luma3DS) (or the Azahar emulator).

```bash
git clone --recurse-submodules <this repo>
cd <repo>
scripts/setup.sh          # enables the game-data pre-commit hook, inits submodules
# put your own disc image in game/   (ignored by git)
```

Recompile/build steps will be documented here as the milestones land.

## Documentation

- [Product scope](docs/PRODUCT.md) · [Roadmap](docs/ROADMAP.md) · [Architecture](docs/ARCHITECTURE.md)
- [Hardware notes](docs/HARDWARE.md) · [Legal](docs/LEGAL.md) · [Decision log](docs/DECISIONS.md)

## License

The code in this repository is licensed under the [GNU GPL v3.0](LICENSE). The license covers
**only our code**. God of War, its code, assets, characters and trademarks belong to Sony
Interactive Entertainment and are not licensed, included or distributed here.
See [docs/LEGAL.md](docs/LEGAL.md).
