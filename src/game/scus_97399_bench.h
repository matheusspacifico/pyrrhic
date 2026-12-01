// SPDX-License-Identifier: GPL-3.0-only
#ifndef PYRRHIC_GAME_SCUS_97399_BENCH_H
#define PYRRHIC_GAME_SCUS_97399_BENCH_H

#include <cstdint>

namespace pyrrhic::game
{
    constexpr uint32_t kMaxPerfPairs = 8u;
    constexpr uint32_t kMaxPerfFrames = 64u;

    struct ReplayPerf
    {
        uint64_t cycles;
        uint64_t count0;
        uint64_t count1;
        uint32_t frames;
    };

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
        ReplayPerf perf[kMaxPerfPairs];
        uint32_t perfFrameCount0[kMaxPerfFrames];
    };

    void setReplayPerfCounters(bool enabled);
    void setReplayPerfPair(int32_t pair);

    bool loadReplaySnapshot(const char *path, const char **error);

    ReplayResult replayFrames(uint32_t frames);
}

#endif
