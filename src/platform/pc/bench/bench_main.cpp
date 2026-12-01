// SPDX-License-Identifier: GPL-3.0-only
#include "bench.h"

#include <cstdio>
#include <cstdlib>

namespace pyrrhic
{
    extern uint64_t g_insnCounts[] __attribute__((weak));
}

int main(int argc, char **argv)
{
    pyrrhic::bench::Config config = {};
    config.snapshotPath = argc > 1 ? argv[1] : nullptr;
    config.perfFixedPair = -1;
    config.frames = argc > 2 ? static_cast<uint32_t>(std::strtoul(argv[2], nullptr, 10)) : 60u;

    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    std::printf("Pyrrhic logic benchmark (PC)\n");
    pyrrhic::bench::runSynthetic(false);
    if (config.snapshotPath != nullptr)
    {
        pyrrhic::bench::runReplay(config);
    }
    const char *countsPath = std::getenv("PYRRHIC_BENCH_COUNTS");
    if (countsPath != nullptr && pyrrhic::g_insnCounts != nullptr)
    {
        if (std::FILE *file = std::fopen(countsPath, "wb"))
        {
            std::fwrite(pyrrhic::g_insnCounts, sizeof(uint64_t), 1u << 19, file);
            std::fclose(file);
        }
    }
    return 0;
}
