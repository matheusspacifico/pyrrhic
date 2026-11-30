// SPDX-License-Identifier: GPL-3.0-only
#ifndef PYRRHIC_GAME_SCUS_97399_BENCH_H
#define PYRRHIC_GAME_SCUS_97399_BENCH_H

#include <cstdint>

namespace pyrrhic::game
{
    struct ReplayResult
    {
        uint32_t framesRun;
        uint64_t totalTicks;
        uint64_t waitTicks;
        uint64_t worstFrameTicks;
        uint64_t bestFrameTicks;
        uint64_t logicInstructions;
        uint64_t waitInstructions;
        uint64_t ramChecksum;
        uint32_t fieldsElapsed;
    };

    bool loadReplaySnapshot(const char *path, const char **error);

    ReplayResult replayFrames(uint32_t frames);
}

#endif
