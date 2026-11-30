// SPDX-License-Identifier: GPL-3.0-only
#include "runtime/insn_count.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace pyrrhic
{
    uint64_t g_insnCounts[kInsnCountSlots] = {};

    namespace
    {
        uint32_t envNumber(const char *name, uint32_t fallback)
        {
            const char *text = std::getenv(name);
            return (text != nullptr && text[0] != '\0') ? static_cast<uint32_t>(std::strtoul(text, nullptr, 10)) : fallback;
        }
    }

    void countedFrameBoundary()
    {
        static const uint32_t firstFrame = envNumber("PYRRHIC_COUNT_FROM", 120u);
        static const uint32_t frameCount = envNumber("PYRRHIC_COUNT_FRAMES", 60u);
        static std::vector<uint64_t> start;
        static uint32_t frame = 0u;

        ++frame;
        if (frame == firstFrame)
        {
            start.assign(g_insnCounts, g_insnCounts + kInsnCountSlots);
        }
        else if (frame == firstFrame + frameCount && !start.empty())
        {
            std::vector<uint64_t> delta(kInsnCountSlots);
            uint64_t total = 0u;
            for (uint32_t i = 0; i < kInsnCountSlots; ++i)
            {
                delta[i] = g_insnCounts[i] - start[i];
                total += delta[i];
            }
            if (std::FILE *file = std::fopen("insn-counts.bin", "wb"))
            {
                std::fwrite(delta.data(), sizeof(uint64_t), delta.size(), file);
                std::fclose(file);
            }
            std::fprintf(stderr, "[pyrrhic:count] frames %u-%u: %llu guest instructions, %llu per frame\n",
                         firstFrame, firstFrame + frameCount - 1u, static_cast<unsigned long long>(total),
                         static_cast<unsigned long long>(total / (frameCount != 0u ? frameCount : 1u)));
        }
    }
}
