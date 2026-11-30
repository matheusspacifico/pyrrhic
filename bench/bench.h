// SPDX-License-Identifier: GPL-3.0-only
//
// M2 logic benchmark, platform-neutral part. Prints its report with printf; the platform
// main (src/platform/<name>/) sets up the console and passes the configuration.
#ifndef PYRRHIC_BENCH_BENCH_H
#define PYRRHIC_BENCH_BENCH_H

#include <cstdint>

namespace pyrrhic::bench
{
    struct Config
    {
        const char *snapshotPath; // null: synthetic benchmarks only
        uint32_t frames;          // frames to replay from the snapshot
        // Guest instructions per replayed frame as counted by the PC build for the same
        // snapshot and frame count (0 = unknown). Lets a build without counters report
        // instructions per second.
        uint64_t knownLogicInstructions;
        uint64_t knownChecksum;
    };

    // Synthetic workloads: need no game data.
    void runSynthetic();

    // Frame replay from a snapshot (needs the recompiled game linked in).
    void runReplay(const Config &config);
}

#endif // PYRRHIC_BENCH_BENCH_H
