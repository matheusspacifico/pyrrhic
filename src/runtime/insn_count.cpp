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

    namespace
    {
        // PYRRHIC_COUNT_LOG=N: every N frames print the instructions per frame of the last N
        // frames, in total and without the address ranges listed in PYRRHIC_COUNT_EXCLUDE
        // ("0xSTART-0xEND,..." of guest code, e.g. the game's wait loops).
        struct Range
        {
            uint32_t firstSlot;
            uint32_t endSlot;
        };
        Range g_excluded[8];
        uint32_t g_excludedCount = 0;

        void parseExcluded()
        {
            const char *text = std::getenv("PYRRHIC_COUNT_EXCLUDE");
            while (text != nullptr && *text != '\0' && g_excludedCount < 8u)
            {
                char *end = nullptr;
                const uint32_t first = static_cast<uint32_t>(std::strtoul(text, &end, 0));
                if (end == text || *end != '-')
                {
                    break;
                }
                text = end + 1;
                const uint32_t last = static_cast<uint32_t>(std::strtoul(text, &end, 0));
                g_excluded[g_excludedCount++] = {(first - kInsnCountBase) >> 2, (last - kInsnCountBase) >> 2};
                text = (*end == ',') ? end + 1 : nullptr;
            }
        }

        void logBlock(uint32_t frame, uint32_t frames)
        {
            static std::vector<uint64_t> previous(kInsnCountSlots);
            uint64_t total = 0u;
            uint64_t excluded = 0u;
            for (uint32_t i = 0; i < kInsnCountSlots; ++i)
            {
                const uint64_t delta = g_insnCounts[i] - previous[i];
                previous[i] = g_insnCounts[i];
                total += delta;
                for (uint32_t r = 0; r < g_excludedCount; ++r)
                {
                    if (i >= g_excluded[r].firstSlot && i < g_excluded[r].endSlot)
                    {
                        excluded += delta;
                        break;
                    }
                }
            }
            std::fprintf(stderr, "[pyrrhic:count] frame %u: %llu per frame, %llu without excluded ranges\n", frame,
                         static_cast<unsigned long long>(total / frames),
                         static_cast<unsigned long long>((total - excluded) / frames));
        }
    }

    void countedFrameBoundary()
    {
        static const uint32_t logEvery = envNumber("PYRRHIC_COUNT_LOG", 0u);
        static uint32_t logFrame = 0u;
        if (logEvery != 0u)
        {
            if (logFrame == 0u)
            {
                parseExcluded();
            }
            if (++logFrame % logEvery == 0u)
            {
                logBlock(logFrame, logEvery);
            }
        }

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
