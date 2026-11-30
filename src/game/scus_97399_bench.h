// SPDX-License-Identifier: GPL-3.0-only
//
// Frame replay for the M2 logic benchmark, SCUS-97399 only: restores a snapshot taken by
// the PC runner at a frame boundary and runs whole game frames on the minimal runtime
// (src/runtime/mini_runtime.h), timing the game logic and leaving out the time the game
// spends waiting for the display.
#ifndef PYRRHIC_GAME_SCUS_97399_BENCH_H
#define PYRRHIC_GAME_SCUS_97399_BENCH_H

#include <cstdint>

namespace pyrrhic::game
{
    struct ReplayResult
    {
        uint32_t framesRun;
        uint64_t totalTicks;        // whole replay, wall clock
        uint64_t waitTicks;         // inside the game's wait-for-vertical-blank routine
        uint64_t worstFrameTicks;   // logic only
        uint64_t bestFrameTicks;
        uint64_t logicInstructions; // counted builds only, else 0; excludes the wait routine
        uint64_t waitInstructions;
        uint64_t ramChecksum;       // guest RAM + main context registers after the last frame
        uint32_t fieldsElapsed;     // guest vertical blanks during the replay
    };

    // Loads the snapshot into the minimal runtime (which must be initialised). On failure
    // returns false and points `error` at a static message.
    bool loadReplaySnapshot(const char *path, const char **error);

    // Runs `frames` frames from the loaded snapshot. Can be called once per loaded snapshot.
    ReplayResult replayFrames(uint32_t frames);
}

#endif // PYRRHIC_GAME_SCUS_97399_BENCH_H
