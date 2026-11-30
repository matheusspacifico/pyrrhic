// SPDX-License-Identifier: GPL-3.0-only
#ifndef PYRRHIC_BENCH_BENCH_H
#define PYRRHIC_BENCH_BENCH_H

#include <cstdint>

namespace pyrrhic::bench
{
    struct Config
    {
        const char *snapshotPath;
        uint32_t frames;
        uint64_t knownLogicInstructions;
        uint64_t knownChecksum;
        bool perfCounters;
    };

    void runSynthetic();

    void runReplay(const Config &config);
}

#endif
