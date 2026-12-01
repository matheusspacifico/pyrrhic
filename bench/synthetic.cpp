// SPDX-License-Identifier: GPL-3.0-only
#include "bench.h"

#include "hal/clock.h"
#include "hal/perf_counters.h"
#include "ps2_runtime_macros.h"
#include "ps2_runtime.h"
#include "runtime/mini_runtime.h"
#include "runtime/report.h"

#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace pyrrhic::bench
{
    namespace
    {
        constexpr uint32_t kBufferA = 0x00400000u;
        constexpr uint32_t kBufferB = 0x00500000u;
        constexpr uint32_t kBufferWords = 4096u;

        void guestAlu32(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            (void)rdram;
        loop:
            ctx->pc = 0x1000u;
            SET_GPR_S32(ctx, 8, (int32_t)ADD32(GPR_U32(ctx, 8), 1));
            ctx->pc = 0x1004u;
            SET_GPR_S32(ctx, 9, (int32_t)ADD32(GPR_U32(ctx, 9), GPR_U32(ctx, 8)));
            ctx->pc = 0x1008u;
            SET_GPR_S32(ctx, 10, (int32_t)SLL32(GPR_U32(ctx, 9), 3));
            ctx->pc = 0x100Cu;
            SET_GPR_U64(ctx, 9, GPR_U64(ctx, 9) ^ GPR_U64(ctx, 10));
            ctx->pc = 0x1010u;
            SET_GPR_U64(ctx, 11, GPR_U64(ctx, 9) < GPR_U64(ctx, 8) ? 1u : 0u);
            ctx->pc = 0x1014u;
            SET_GPR_S32(ctx, 12, (int32_t)ADD32(GPR_U32(ctx, 12), GPR_U32(ctx, 11)));
            ctx->pc = 0x1018u;
            {
                const bool taken = GPR_U64(ctx, 8) != GPR_U64(ctx, 4);
                ctx->in_delay_slot = true;
                ctx->branch_pc = 0x1018u;
                SET_GPR_U64(ctx, 10, GPR_U64(ctx, 10) & 0xFFu);
                ctx->in_delay_slot = false;
                if (taken)
                {
                    ctx->pc = 0x1000u;
                    if (runtime->eeCheckpointDue())
                    {
                        return;
                    }
                    goto loop;
                }
            }
            ctx->pc = 0x1020u;
        }

        void guestAlu64(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            (void)rdram;
        loop:
            ctx->pc = 0x2000u;
            SET_GPR_U64(ctx, 8, GPR_U64(ctx, 8) + 1u);
            ctx->pc = 0x2004u;
            SET_GPR_U64(ctx, 9, GPR_U64(ctx, 9) + GPR_U64(ctx, 8));
            ctx->pc = 0x2008u;
            SET_GPR_U64(ctx, 10, GPR_U64(ctx, 9) << 7);
            ctx->pc = 0x200Cu;
            SET_GPR_U64(ctx, 11, GPR_U64(ctx, 9) >> 9);
            ctx->pc = 0x2010u;
            SET_GPR_U64(ctx, 10, GPR_U64(ctx, 10) | GPR_U64(ctx, 11));
            ctx->pc = 0x2014u;
            SET_GPR_U64(ctx, 9, GPR_U64(ctx, 10) - GPR_U64(ctx, 8));
            ctx->pc = 0x2018u;
            {
                const bool taken = GPR_U64(ctx, 8) != GPR_U64(ctx, 4);
                ctx->in_delay_slot = true;
                ctx->branch_pc = 0x2018u;
                SET_GPR_U64(ctx, 11, GPR_U64(ctx, 11) & GPR_U64(ctx, 9));
                ctx->in_delay_slot = false;
                if (taken)
                {
                    ctx->pc = 0x2000u;
                    if (runtime->eeCheckpointDue())
                    {
                        return;
                    }
                    goto loop;
                }
            }
            ctx->pc = 0x2020u;
        }

        void guestMemory(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
        loop:
            ctx->pc = 0x3000u;
            SET_GPR_S32(ctx, 8, (int32_t)READ32(ADD32(GPR_U32(ctx, 5), 0)));
            ctx->pc = 0x3004u;
            SET_GPR_S32(ctx, 9, (int32_t)READ32(ADD32(GPR_U32(ctx, 5), 4)));
            ctx->pc = 0x3008u;
            SET_GPR_S32(ctx, 10, (int32_t)ADD32(GPR_U32(ctx, 10), GPR_U32(ctx, 8)));
            ctx->pc = 0x300Cu;
            WRITE32(ADD32(GPR_U32(ctx, 6), 0), GPR_U32(ctx, 8));
            ctx->pc = 0x3010u;
            WRITE32(ADD32(GPR_U32(ctx, 6), 4), GPR_U32(ctx, 9));
            ctx->pc = 0x3014u;
            SET_GPR_S32(ctx, 5, (int32_t)ADD32(GPR_U32(ctx, 5), 8));
            ctx->pc = 0x3018u;
            {
                const bool taken = GPR_U64(ctx, 5) != GPR_U64(ctx, 4);
                ctx->in_delay_slot = true;
                ctx->branch_pc = 0x3018u;
                SET_GPR_S32(ctx, 6, (int32_t)ADD32(GPR_U32(ctx, 6), 8));
                ctx->in_delay_slot = false;
                if (taken)
                {
                    ctx->pc = 0x3000u;
                    if (runtime->eeCheckpointDue())
                    {
                        return;
                    }
                    goto loop;
                }
            }
            ctx->pc = 0x3020u;
        }

        void guestFpu(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
        loop:
            ctx->pc = 0x4000u;
            { uint32_t bits = READ32(ADD32(GPR_U32(ctx, 5), 0)); float f; std::memcpy(&f, &bits, sizeof(f)); ctx->f[0] = f; }
            ctx->pc = 0x4004u;
            { uint32_t bits = READ32(ADD32(GPR_U32(ctx, 6), 0)); float f; std::memcpy(&f, &bits, sizeof(f)); ctx->f[1] = f; }
            ctx->pc = 0x4008u;
            ctx->f[2] = FPU_MUL_S(ctx->f[0], ctx->f[1]);
            ctx->pc = 0x400Cu;
            ctx->f[3] = FPU_ADD_S(ctx->f[3], ctx->f[2]);
            ctx->pc = 0x4010u;
            { float f = ctx->f[2]; uint32_t bits; std::memcpy(&bits, &f, sizeof(bits)); WRITE32(ADD32(GPR_U32(ctx, 6), 0), bits); }
            ctx->pc = 0x4014u;
            SET_GPR_S32(ctx, 5, (int32_t)ADD32(GPR_U32(ctx, 5), 4));
            ctx->pc = 0x4018u;
            {
                const bool taken = GPR_U64(ctx, 5) != GPR_U64(ctx, 4);
                ctx->in_delay_slot = true;
                ctx->branch_pc = 0x4018u;
                SET_GPR_S32(ctx, 6, (int32_t)ADD32(GPR_U32(ctx, 6), 4));
                ctx->in_delay_slot = false;
                if (taken)
                {
                    ctx->pc = 0x4000u;
                    if (runtime->eeCheckpointDue())
                    {
                        return;
                    }
                    goto loop;
                }
            }
            ctx->pc = 0x4020u;
        }

        void guestVu0(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
        loop:
            ctx->pc = 0x5000u;
            ctx->vu0_vf[1] = _mm_castsi128_ps(READ128(ADD32(GPR_U32(ctx, 5), 0)));
            ctx->pc = 0x5004u;
            ctx->vu0_vf[2] = _mm_castsi128_ps(READ128(ADD32(GPR_U32(ctx, 6), 0)));
            ctx->pc = 0x5008u;
            { __m128 res = PS2_VMUL(ctx->vu0_vf[1], ctx->vu0_vf[2]); __m128i mask = _mm_set_epi32(-1, -1, -1, -1); ctx->vu0_vf[3] = PS2_VBLEND(ctx->vu0_vf[3], res, _mm_castsi128_ps(mask)); }
            ctx->pc = 0x500Cu;
            { __m128 res = PS2_VADD(ctx->vu0_vf[3], _mm_shuffle_ps(ctx->vu0_vf[1], ctx->vu0_vf[1], _MM_SHUFFLE(0, 0, 0, 0))); __m128i mask = _mm_set_epi32(0, -1, -1, -1); ctx->vu0_vf[4] = _mm_blendv_ps(ctx->vu0_vf[4], res, _mm_castsi128_ps(mask)); }
            ctx->pc = 0x5010u;
            WRITE128(ADD32(GPR_U32(ctx, 6), 0), _mm_castps_si128(ctx->vu0_vf[4]));
            ctx->pc = 0x5014u;
            SET_GPR_S32(ctx, 5, (int32_t)ADD32(GPR_U32(ctx, 5), 16));
            ctx->pc = 0x5018u;
            {
                const bool taken = GPR_U64(ctx, 5) != GPR_U64(ctx, 4);
                ctx->in_delay_slot = true;
                ctx->branch_pc = 0x5018u;
                SET_GPR_S32(ctx, 6, (int32_t)ADD32(GPR_U32(ctx, 6), 16));
                ctx->in_delay_slot = false;
                if (taken)
                {
                    ctx->pc = 0x5000u;
                    if (runtime->eeCheckpointDue())
                    {
                        return;
                    }
                    goto loop;
                }
            }
            ctx->pc = 0x5020u;
        }

        uint32_t g_leafAddress = 0;

        void guestLeaf(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            (void)rdram;
            (void)runtime;
            SET_GPR_S32(ctx, 2, (int32_t)ADD32(GPR_U32(ctx, 5), GPR_U32(ctx, 5)));
            {
                const uint32_t target = GPR_U32(ctx, 31);
                ctx->in_delay_slot = true;
                SET_GPR_S32(ctx, 2, (int32_t)ADD32(GPR_U32(ctx, 2), 1));
                ctx->in_delay_slot = false;
                ctx->pc = target;
                return;
            }
        }

        void guestCaller(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
        loop:
            ctx->pc = 0x6000u;
            SET_GPR_U32(ctx, 31, 0x6008u);
            SET_GPR_S32(ctx, 5, (int32_t)ADD32(GPR_U32(ctx, 5), 1));
            ctx->pc = g_leafAddress;
            if (!runtime->dispatchGuestBranch(rdram, ctx, g_leafAddress, 0x6000u, 0x6008u, PS2Runtime::GuestBranchKind::DirectCall, "JAL"))
            {
                return;
            }
            ctx->pc = 0x6008u;
            SET_GPR_S32(ctx, 9, (int32_t)ADD32(GPR_U32(ctx, 9), GPR_U32(ctx, 2)));
            ctx->pc = 0x600Cu;
            {
                const bool taken = GPR_U64(ctx, 5) != GPR_U64(ctx, 4);
                if (taken)
                {
                    ctx->pc = 0x6000u;
                    if (runtime->eeCheckpointDue())
                    {
                        return;
                    }
                    goto loop;
                }
            }
            ctx->pc = 0x6014u;
        }

        struct Unwind
        {
        };

        __attribute__((noinline)) uint32_t throwThrough(uint32_t depth, uint32_t value)
        {
            if (depth == 0u)
            {
                throw Unwind{};
            }
            return throwThrough(depth - 1u, value + depth) + 1u;
        }

        struct Workload
        {
            const char *name;
            mini::GuestFunction function;
            uint32_t instructionsPerIteration;
            uint32_t iterations;
            uint32_t stride;
        };

        bool g_perfCounters = false;

        void runWorkload(const Workload &workload, R5900Context &ctx)
        {
            const uint32_t passes = workload.stride != 0u ? workload.iterations / (kBufferWords * 4u / workload.stride) : 1u;
            const uint32_t perPass = workload.stride != 0u ? kBufferWords * 4u / workload.stride : workload.iterations;
            uint64_t executed = 0;
            if (g_perfCounters)
            {
                hal::perfStart(0u);
            }
            const uint64_t start = hal::clockTicks();
            for (uint32_t pass = 0; pass < passes; ++pass)
            {
                std::memset(static_cast<void *>(&ctx), 0, sizeof(ctx));
                if (workload.stride != 0u)
                {
                    SET_GPR_U32(&ctx, 5, kBufferA);
                    SET_GPR_U32(&ctx, 6, kBufferB);
                    SET_GPR_U32(&ctx, 4, kBufferA + perPass * workload.stride);
                }
                else
                {
                    SET_GPR_U32(&ctx, 4, perPass);
                }
                workload.function(mini::ram(), &ctx, mini::runtime());
                executed += static_cast<uint64_t>(perPass) * workload.instructionsPerIteration;
            }
            const uint64_t ticks = hal::clockTicks() - start;
            const hal::PerfSample sample = g_perfCounters ? hal::perfStop() : hal::PerfSample{};
            const double seconds = static_cast<double>(ticks) / static_cast<double>(hal::clockTicksPerSecond());
            reportf(" %-7s %7.2f  (%uM in %.0f ms) %08x\n", workload.name,
                        static_cast<double>(executed) / seconds / 1e6, static_cast<unsigned>(executed / 1000000u),
                        seconds * 1000.0, static_cast<unsigned>(getRegU32(&ctx, 9) ^ getRegU32(&ctx, 10) ^ getRegU32(&ctx, 2)));
            if (g_perfCounters)
            {
                reportf("   %s %u, %s %u\n   in %u cycles\n", hal::perfEventName(0u, 0u), static_cast<unsigned>(sample.count0),
                        hal::perfEventName(0u, 1u), static_cast<unsigned>(sample.count1), static_cast<unsigned>(sample.cycles));
            }
        }
    }

    void runSynthetic(bool perfCounters)
    {
        g_perfCounters = perfCounters;
        reportf("== synthetic guest loops (M insn/s)\n");
        if (!mini::initialise())
        {
            reportf(" FAILED: no memory for guest RAM\n");
            return;
        }
        mini::setVblankEnabled(false);

        for (uint32_t i = 0; i < kBufferWords; ++i)
        {
            const float a = 0.5f + static_cast<float>(i % 7u) * 0.0625f;
            const float b = 1.0f;
            std::memcpy(mini::ram() + kBufferA + i * 4u, &a, sizeof(a));
            std::memcpy(mini::ram() + kBufferB + i * 4u, &b, sizeof(b));
        }

        g_leafAddress = 0;
        for (uint32_t address = g_ps2RecompiledFunctionTableBase; address < g_ps2RecompiledFunctionTableEnd; address += 4u)
        {
            if (mini::lookup(address) == nullptr)
            {
                g_leafAddress = address;
                break;
            }
        }

        static R5900Context ctx;
        const Workload workloads[] = {
            {"alu32", guestAlu32, 8u, 1000000u, 0u},
            {"alu64", guestAlu64, 8u, 1000000u, 0u},
            {"memory", guestMemory, 8u, 1000000u, 8u},
            {"fpu", guestFpu, 8u, 1000000u, 4u},
            {"vu0", guestVu0, 8u, 250000u, 16u},
        };
        for (const Workload &workload : workloads)
        {
            runWorkload(workload, ctx);
        }
        if (g_leafAddress != 0u)
        {
            mini::replace(g_leafAddress, guestLeaf);
            runWorkload({"call", guestCaller, 8u, 500000u, 0u}, ctx);
            mini::replace(g_leafAddress, nullptr);
        }

        constexpr uint32_t kThrows = 2000u;
        uint32_t caught = 0;
        const uint64_t start = hal::clockTicks();
        for (uint32_t i = 0; i < kThrows; ++i)
        {
            try
            {
                caught += throwThrough(8u, i);
            }
            catch (const Unwind &)
            {
                ++caught;
            }
        }
        const double micros = 1e6 * static_cast<double>(hal::clockTicks() - start) / static_cast<double>(hal::clockTicksPerSecond());
        reportf(" exception %.1f us/throw (8 frames, %u)\n", micros / kThrows, static_cast<unsigned>(caught));
        mini::setVblankEnabled(true);
    }
}
