// SPDX-License-Identifier: GPL-3.0-only
#include "hal/perf_counters.h"

#include <3ds.h>

#include <cstdio>

extern "C" Result pyrCustomBackdoor(void *function, u32 a, u32 b, u32 c);
__asm__(".text\n.arm\n.align 2\n.global pyrCustomBackdoor\n.type pyrCustomBackdoor, %function\n"
        "pyrCustomBackdoor:\n    svc 0x80\n    bx lr\n");

namespace pyrrhic::hal
{
    namespace
    {
        struct Pair
        {
            u32 event0;
            const char *name0;
            u32 event1;
            const char *name1;
        };
        constexpr Pair kPairs[] = {
            {0x00u, "icache miss", 0x0Bu, "dcache read miss"},
            {0x01u, "fetch stall cyc", 0x02u, "data-dep stall cyc"},
            {0x03u, "itlb micro miss", 0x04u, "dtlb micro miss"},
            {0x08u, "insn executed", 0x07u, "branch mispredict"},
            {0x0Du, "dcache write miss", 0x10u, "main tlb miss"},
            {0x11u, "ext mem request", 0x12u, "lsu full stall cyc"},
            {0x0Au, "dcache read", 0x0Cu, "dcache write"},
            {0x05u, "branch", 0x0Fu, "pc changed"},
        };
        constexpr u32 kPairCount = sizeof(kPairs) / sizeof(kPairs[0]);

        enum class Backend
        {
            Untried,
            Kernel,
            Backdoor,
        };
        Backend g_backend = Backend::Untried;
        Result g_enableResult = 0;
        volatile u32 g_raw[3];
        u32 g_base[3];
        u32 g_total[3];
        bool g_paused = false;

        __attribute__((noinline, target("arm"))) u32 pmuProgram(u32 control, u32, u32)
        {
            __asm__ volatile("mcr p15, 0, %0, c15, c12, 0" : : "r"(control));
            return 0;
        }

        __attribute__((noinline, target("arm"))) u32 pmuRead(u32 *out, u32, u32)
        {
            u32 cycles;
            u32 count0;
            u32 count1;
            __asm__ volatile("mrc p15, 0, %0, c15, c12, 1" : "=r"(cycles));
            __asm__ volatile("mrc p15, 0, %0, c15, c12, 2" : "=r"(count0));
            __asm__ volatile("mrc p15, 0, %0, c15, c12, 3" : "=r"(count1));
            out[0] = cycles;
            out[1] = count0;
            out[2] = count1;
            return 0;
        }

        void chooseBackend()
        {
            if (g_backend != Backend::Untried)
            {
                return;
            }
            u64 out = 0;
            g_enableResult = svcControlPerformanceCounter(&out, PERFCOUNTEROP_ENABLE, 0u, 0u);
            g_backend = R_SUCCEEDED(g_enableResult) ? Backend::Kernel : Backend::Backdoor;
        }

        void readRaw(u32 *values)
        {
            if (g_backend == Backend::Kernel)
            {
                static const u32 kRegisters[3] = {PERFCOUNTERREG_CORE_CYCLE_COUNTER, PERFCOUNTERREG_CORE_COUNT_REG_0,
                                                  PERFCOUNTERREG_CORE_COUNT_REG_1};
                for (int i = 0; i < 3; ++i)
                {
                    u64 out = 0;
                    svcControlPerformanceCounter(&out, PERFCOUNTEROP_GET_VALUE, kRegisters[i], 0u);
                    values[i] = static_cast<u32>(out);
                }
                return;
            }
            g_raw[0] = 0u;
            pyrCustomBackdoor(reinterpret_cast<void *>(&pmuRead), reinterpret_cast<u32>(&g_raw[0]), 0u, 0u);
            values[0] = g_raw[0];
            values[1] = g_raw[1];
            values[2] = g_raw[2];
        }

        void accumulate()
        {
            u32 now[3];
            readRaw(now);
            for (int i = 0; i < 3; ++i)
            {
                g_total[i] += now[i] - g_base[i];
            }
        }
    }

    uint32_t perfPairCount() { return kPairCount; }

    const char *perfEventName(uint32_t pair, uint32_t which)
    {
        if (pair >= kPairCount)
        {
            static char status[48];
            std::snprintf(status, sizeof(status), "%s (enable %08lx)",
                          g_backend == Backend::Kernel ? "kernel call" : (g_backend == Backend::Backdoor ? "backdoor" : "nothing"),
                          static_cast<unsigned long>(g_enableResult));
            return status;
        }
        return which == 0u ? kPairs[pair].name0 : kPairs[pair].name1;
    }

    void perfStart(uint32_t pair)
    {
        chooseBackend();
        const Pair &events = kPairs[pair % kPairCount];
        if (g_backend == Backend::Kernel)
        {
            u64 out = 0;
            svcControlPerformanceCounter(&out, PERFCOUNTEROP_SET_EVENT, PERFCOUNTERREG_CORE_COUNT_REG_0, events.event0);
            svcControlPerformanceCounter(&out, PERFCOUNTEROP_SET_EVENT, PERFCOUNTERREG_CORE_COUNT_REG_1, events.event1);
        }
        else
        {
            const u32 control = (events.event0 << 20) | (events.event1 << 12) | 0x700u | 0x7u;
            pyrCustomBackdoor(reinterpret_cast<void *>(&pmuProgram), control, 0u, 0u);
        }
        g_total[0] = g_total[1] = g_total[2] = 0u;
        g_paused = false;
        readRaw(g_base);
    }

    void perfPause()
    {
        if (!g_paused)
        {
            accumulate();
            g_paused = true;
        }
    }

    void perfResume()
    {
        if (g_paused)
        {
            readRaw(g_base);
            g_paused = false;
        }
    }

    PerfSample perfStop()
    {
        if (!g_paused)
        {
            accumulate();
            g_paused = true;
        }
        return {g_total[0], g_total[1], g_total[2]};
    }
}
