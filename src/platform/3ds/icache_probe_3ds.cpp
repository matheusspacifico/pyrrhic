// SPDX-License-Identifier: GPL-3.0-only
#include "platform/3ds/icache_probe_3ds.h"

#include "hal/perf_counters.h"
#include "runtime/report.h"

#include <cstdint>

extern "C" uint32_t pyrSledFits(uint32_t value);
extern "C" uint32_t pyrSledStraight(uint32_t value);
extern "C" uint32_t pyrSledSkipping(uint32_t value);
extern "C" uint32_t pyrSledBackward(uint32_t value);
extern "C" uint32_t pyrSledCalls(uint32_t value);

__asm__(".section .text.pyrSleds, \"ax\", %progbits\n.arm\n"
        ".balign 32\n.type pyrSledFits, %function\n.global pyrSledFits\npyrSledFits:\n"
        ".rept 3071\n add r0, r0, #1\n.endr\n bx lr\n"
        ".balign 32\n.type pyrSledStraight, %function\n.global pyrSledStraight\npyrSledStraight:\n"
        ".rept 8191\n add r0, r0, #1\n.endr\n bx lr\n"
        ".balign 32\n.type pyrSledSkipping, %function\n.global pyrSledSkipping\npyrSledSkipping:\n"
        ".rept 1023\n .rept 7\n add r0, r0, #1\n .endr\n b 1f\n .rept 8\n add r0, r0, #1\n .endr\n1:\n.endr\n"
        ".rept 7\n add r0, r0, #1\n.endr\n bx lr\n"
        ".balign 32\n.type pyrSledBackward, %function\n.global pyrSledBackward\npyrSledBackward:\n"
        " b 3f\n.balign 32\n"
        ".rept 1023\n4:\n .rept 8\n add r0, r0, #1\n .endr\n3:\n tst sp, #0\n bne 4b\n .rept 5\n add r0, r0, #1\n .endr\n b 3f\n.endr\n"
        "4:\n.rept 8\n add r0, r0, #1\n.endr\n3:\n tst sp, #0\n bne 4b\n.rept 5\n add r0, r0, #1\n.endr\n bx lr\n"
        ".balign 32\n.type pyrSledCalls, %function\n.global pyrSledCalls\npyrSledCalls:\n"
        " mov r12, lr\n"
        ".rept 1023\n bl 2f\n.endr\n"
        " bx r12\n"
        ".balign 32\n"
        "2:\n add r0, r0, #1\n bx lr\n"
        ".balign 32\n.text\n");

namespace pyrrhic::platform3ds
{
    namespace
    {
        struct Sled
        {
            const char *name;
            uint32_t (*function)(uint32_t);
            uint32_t linesExecuted;
            uint32_t missesExpected;
            uint32_t instructions;
        };

        constexpr Sled kSleds[] = {
            {"fits 12 KB", pyrSledFits, 384u, 0u, 3072u},
            {"straight 32 KB", pyrSledStraight, 1024u, 1024u, 8192u},
            {"skipping 1 of 2", pyrSledSkipping, 1024u, 1024u, 8192u},
            {"untaken back branch", pyrSledBackward, 1025u, 1025u, 8193u},
            {"1023 calls", pyrSledCalls, 130u, 0u, 3071u},
        };
        constexpr uint32_t kPasses = 256u;

        __attribute__((noinline)) uint32_t runPasses(const Sled &sled)
        {
            uint32_t value = 0;
            for (uint32_t pass = 0; pass < kPasses; ++pass)
            {
                value = sled.function(value);
            }
            return value;
        }
    }

    void runIcacheProbe()
    {
        reportf("== code sleds, per pass of %u\n", static_cast<unsigned>(kPasses));
        for (const Sled &sled : kSleds)
        {
            runPasses(sled);
            hal::perfStart(0u);
            const uint32_t value = runPasses(sled);
            const hal::PerfSample misses = hal::perfStop();
            hal::perfStart(3u);
            runPasses(sled);
            const hal::PerfSample executed = hal::perfStop();
            reportf(" %s (%u lines)\n", sled.name, static_cast<unsigned>(sled.linesExecuted));
            reportf("  %s %.1f, cache model %u\n", hal::perfEventName(0u, 0u),
                    static_cast<double>(static_cast<float>(misses.count0) / static_cast<float>(kPasses)),
                    static_cast<unsigned>(sled.missesExpected));
            reportf("  %s %.1f of %u\n  %s %.1f\n", hal::perfEventName(3u, 0u),
                    static_cast<double>(static_cast<float>(executed.count0) / static_cast<float>(kPasses)),
                    static_cast<unsigned>(sled.instructions), hal::perfEventName(3u, 1u),
                    static_cast<double>(static_cast<float>(executed.count1) / static_cast<float>(kPasses)));
            reportf("  %u cycles, sum %08x\n", static_cast<unsigned>(misses.cycles / kPasses), static_cast<unsigned>(value));
        }
    }
}
