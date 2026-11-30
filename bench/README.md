# bench/

M2 logic benchmark (docs/ROADMAP.md, results in docs/M2-NOTES.md). Platform-neutral part;
the mains are in `src/platform/3ds/bench_main.cpp` and `src/platform/pc/bench/`.

- `synthetic.cpp` - hand-written guest-style loops; build without game data
  (`scripts/build-3ds.sh -DPYRRHIC_WITH_GAME=OFF`, with `empty_table.cpp` as the table).
- `replay.cpp` - replays whole game frames from a snapshot taken by the PC runner
  (`src/game/scus_97399_bench.*`); needs the user's local `generated/` output.

Both run on the minimal runtime in `src/runtime/mini_runtime.*`.
