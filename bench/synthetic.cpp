// SPDX-License-Identifier: GPL-3.0-only
//
// Synthetic workloads: short MIPS-like loops written by hand in the form the recompiler
// emits (one statement group per guest instruction, every register in the CPU context,
// the same macros, a checkpoint on every backward branch). They need no game data and
// give instructions-per-second figures per kind of instruction. The comments name the
// instruction each group stands for.
#include "bench.h"

#include "hal/clock.h"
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
        constexpr uint32_t kBufferA = 0x00400000u; // guest addresses of two scratch buffers
        constexpr uint32_t kBufferB = 0x00500000u;
        constexpr uint32_t kBufferWords = 4096u;

        // Integer loop, 32-bit operations. 8 instructions per iteration, a0 iterations.
        void guestAlu32(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            (void)rdram;
        loop:
            ctx->pc = 0x1000u; // addiu t0, t0, 1
            SET_GPR_S32(ctx, 8, (int32_t)ADD32(GPR_U32(ctx, 8), 1));
            ctx->pc = 0x1004u; // addu t1, t1, t0
            SET_GPR_S32(ctx, 9, (int32_t)ADD32(GPR_U32(ctx, 9), GPR_U32(ctx, 8)));
            ctx->pc = 0x1008u; // sll t2, t1, 3
            SET_GPR_S32(ctx, 10, (int32_t)SLL32(GPR_U32(ctx, 9), 3));
            ctx->pc = 0x100Cu; // xor t1, t1, t2
            SET_GPR_U64(ctx, 9, GPR_U64(ctx, 9) ^ GPR_U64(ctx, 10));
            ctx->pc = 0x1010u; // sltu t3, t1, t0
            SET_GPR_U64(ctx, 11, GPR_U64(ctx, 9) < GPR_U64(ctx, 8) ? 1u : 0u);
            ctx->pc = 0x1014u; // addu t4, t4, t3
            SET_GPR_S32(ctx, 12, (int32_t)ADD32(GPR_U32(ctx, 12), GPR_U32(ctx, 11)));
            ctx->pc = 0x1018u; // bne t0, a0, loop
            {
                const bool taken = GPR_U64(ctx, 8) != GPR_U64(ctx, 4);
                ctx->in_delay_slot = true;
                ctx->branch_pc = 0x1018u;
                // andi t2, t2, 0xff (delay slot)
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

        // Integer loop, 64-bit operations. 8 instructions per iteration.
        void guestAlu64(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            (void)rdram;
        loop:
            ctx->pc = 0x2000u; // daddiu t0, t0, 1
            SET_GPR_U64(ctx, 8, GPR_U64(ctx, 8) + 1u);
            ctx->pc = 0x2004u; // daddu t1, t1, t0
            SET_GPR_U64(ctx, 9, GPR_U64(ctx, 9) + GPR_U64(ctx, 8));
            ctx->pc = 0x2008u; // dsll t2, t1, 7
            SET_GPR_U64(ctx, 10, GPR_U64(ctx, 9) << 7);
            ctx->pc = 0x200Cu; // dsrl t3, t1, 9
            SET_GPR_U64(ctx, 11, GPR_U64(ctx, 9) >> 9);
            ctx->pc = 0x2010u; // or t2, t2, t3
            SET_GPR_U64(ctx, 10, GPR_U64(ctx, 10) | GPR_U64(ctx, 11));
            ctx->pc = 0x2014u; // dsubu t1, t2, t0
            SET_GPR_U64(ctx, 9, GPR_U64(ctx, 10) - GPR_U64(ctx, 8));
            ctx->pc = 0x2018u; // bne t0, a0, loop
            {
                const bool taken = GPR_U64(ctx, 8) != GPR_U64(ctx, 4);
                ctx->in_delay_slot = true;
                ctx->branch_pc = 0x2018u;
                // and t3, t3, t1 (delay slot)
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

        // Word copy with a running sum. 8 instructions per iteration; a1 = source,
        // a2 = destination, a0 = end of source.
        void guestMemory(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
        loop:
            ctx->pc = 0x3000u; // lw t0, 0(a1)
            SET_GPR_S32(ctx, 8, (int32_t)READ32(ADD32(GPR_U32(ctx, 5), 0)));
            ctx->pc = 0x3004u; // lw t1, 4(a1)
            SET_GPR_S32(ctx, 9, (int32_t)READ32(ADD32(GPR_U32(ctx, 5), 4)));
            ctx->pc = 0x3008u; // addu t2, t2, t0
            SET_GPR_S32(ctx, 10, (int32_t)ADD32(GPR_U32(ctx, 10), GPR_U32(ctx, 8)));
            ctx->pc = 0x300Cu; // sw t0, 0(a2)
            WRITE32(ADD32(GPR_U32(ctx, 6), 0), GPR_U32(ctx, 8));
            ctx->pc = 0x3010u; // sw t1, 4(a2)
            WRITE32(ADD32(GPR_U32(ctx, 6), 4), GPR_U32(ctx, 9));
            ctx->pc = 0x3014u; // addiu a1, a1, 8
            SET_GPR_S32(ctx, 5, (int32_t)ADD32(GPR_U32(ctx, 5), 8));
            ctx->pc = 0x3018u; // bne a1, a0, loop
            {
                const bool taken = GPR_U64(ctx, 5) != GPR_U64(ctx, 4);
                ctx->in_delay_slot = true;
                ctx->branch_pc = 0x3018u;
                // addiu a2, a2, 8 (delay slot)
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

        // Scalar float: multiply-accumulate over two arrays. 8 instructions per iteration.
        void guestFpu(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
        loop:
            ctx->pc = 0x4000u; // lwc1 f0, 0(a1)
            { uint32_t bits = READ32(ADD32(GPR_U32(ctx, 5), 0)); float f; std::memcpy(&f, &bits, sizeof(f)); ctx->f[0] = f; }
            ctx->pc = 0x4004u; // lwc1 f1, 0(a2)
            { uint32_t bits = READ32(ADD32(GPR_U32(ctx, 6), 0)); float f; std::memcpy(&f, &bits, sizeof(f)); ctx->f[1] = f; }
            ctx->pc = 0x4008u; // mul.s f2, f0, f1
            ctx->f[2] = FPU_MUL_S(ctx->f[0], ctx->f[1]);
            ctx->pc = 0x400Cu; // add.s f3, f3, f2
            ctx->f[3] = FPU_ADD_S(ctx->f[3], ctx->f[2]);
            ctx->pc = 0x4010u; // swc1 f2, 0(a2)
            { float f = ctx->f[2]; uint32_t bits; std::memcpy(&bits, &f, sizeof(bits)); WRITE32(ADD32(GPR_U32(ctx, 6), 0), bits); }
            ctx->pc = 0x4014u; // addiu a1, a1, 4
            SET_GPR_S32(ctx, 5, (int32_t)ADD32(GPR_U32(ctx, 5), 4));
            ctx->pc = 0x4018u; // bne a1, a0, loop
            {
                const bool taken = GPR_U64(ctx, 5) != GPR_U64(ctx, 4);
                ctx->in_delay_slot = true;
                ctx->branch_pc = 0x4018u;
                // addiu a2, a2, 4 (delay slot)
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

        // VU0 macro mode: load two vectors, multiply-add all four lanes, store.
        // 8 instructions per iteration. The vector statements are the recompiler's own
        // shapes (operation, then a per-lane blend into the destination).
        void guestVu0(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
        loop:
            ctx->pc = 0x5000u; // lqc2 vf1, 0(a1)
            ctx->vu0_vf[1] = _mm_castsi128_ps(READ128(ADD32(GPR_U32(ctx, 5), 0)));
            ctx->pc = 0x5004u; // lqc2 vf2, 0(a2)
            ctx->vu0_vf[2] = _mm_castsi128_ps(READ128(ADD32(GPR_U32(ctx, 6), 0)));
            ctx->pc = 0x5008u; // vmul.xyzw vf3, vf1, vf2
            { __m128 res = PS2_VMUL(ctx->vu0_vf[1], ctx->vu0_vf[2]); __m128i mask = _mm_set_epi32(-1, -1, -1, -1); ctx->vu0_vf[3] = PS2_VBLEND(ctx->vu0_vf[3], res, _mm_castsi128_ps(mask)); }
            ctx->pc = 0x500Cu; // vaddx.xyz vf4, vf3, vf1x
            { __m128 res = PS2_VADD(ctx->vu0_vf[3], _mm_shuffle_ps(ctx->vu0_vf[1], ctx->vu0_vf[1], _MM_SHUFFLE(0, 0, 0, 0))); __m128i mask = _mm_set_epi32(0, -1, -1, -1); ctx->vu0_vf[4] = _mm_blendv_ps(ctx->vu0_vf[4], res, _mm_castsi128_ps(mask)); }
            ctx->pc = 0x5010u; // sqc2 vf4, 0(a2)
            WRITE128(ADD32(GPR_U32(ctx, 6), 0), _mm_castps_si128(ctx->vu0_vf[4]));
            ctx->pc = 0x5014u; // addiu a1, a1, 16
            SET_GPR_S32(ctx, 5, (int32_t)ADD32(GPR_U32(ctx, 5), 16));
            ctx->pc = 0x5018u; // bne a1, a0, loop
            {
                const bool taken = GPR_U64(ctx, 5) != GPR_U64(ctx, 4);
                ctx->in_delay_slot = true;
                ctx->branch_pc = 0x5018u;
                // addiu a2, a2, 16 (delay slot)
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

        // Call and return: a leaf of 3 instructions and a caller loop of 5 that calls it
        // through the runtime's dispatcher, as every recompiled call does.
        uint32_t g_leafAddress = 0;

        void guestLeaf(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            (void)rdram;
            (void)runtime;
            // addu v0, a1, a1
            SET_GPR_S32(ctx, 2, (int32_t)ADD32(GPR_U32(ctx, 5), GPR_U32(ctx, 5)));
            // jr ra
            {
                const uint32_t target = GPR_U32(ctx, 31);
                ctx->in_delay_slot = true;
                // addiu v0, v0, 1 (delay slot)
                SET_GPR_S32(ctx, 2, (int32_t)ADD32(GPR_U32(ctx, 2), 1));
                ctx->in_delay_slot = false;
                ctx->pc = target;
                return;
            }
        }

        void guestCaller(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
        loop:
            ctx->pc = 0x6000u; // jal leaf
            SET_GPR_U32(ctx, 31, 0x6008u);
            // addiu a1, a1, 1 (delay slot)
            SET_GPR_S32(ctx, 5, (int32_t)ADD32(GPR_U32(ctx, 5), 1));
            ctx->pc = g_leafAddress;
            if (!runtime->dispatchGuestBranch(rdram, ctx, g_leafAddress, 0x6000u, 0x6008u, PS2Runtime::GuestBranchKind::DirectCall, "JAL"))
            {
                return;
            }
            ctx->pc = 0x6008u; // addu t1, t1, v0
            SET_GPR_S32(ctx, 9, (int32_t)ADD32(GPR_U32(ctx, 9), GPR_U32(ctx, 2)));
            ctx->pc = 0x600Cu; // bne a1, a0, loop
            {
                const bool taken = GPR_U64(ctx, 5) != GPR_U64(ctx, 4);
                // nop (delay slot)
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

        // Host C++ exception through eight frames: what PS2Recomp's scheduler does to leave
        // guest code when a thread blocks.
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
            uint32_t stride; // bytes the source pointer advances per iteration (0: counter loop)
        };

        void runWorkload(const Workload &workload, R5900Context &ctx)
        {
            // Sized for about a second on the Old 3DS; repeated passes over a 16 KB buffer.
            const uint32_t passes = workload.stride != 0u ? workload.iterations / (kBufferWords * 4u / workload.stride) : 1u;
            const uint32_t perPass = workload.stride != 0u ? kBufferWords * 4u / workload.stride : workload.iterations;
            uint64_t executed = 0;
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
            const double seconds = static_cast<double>(ticks) / static_cast<double>(hal::clockTicksPerSecond());
            reportf(" %-7s %7.2f  (%uM in %.0f ms) %08x\n", workload.name,
                        static_cast<double>(executed) / seconds / 1e6, static_cast<unsigned>(executed / 1000000u),
                        seconds * 1000.0, static_cast<unsigned>(getRegU32(&ctx, 9) ^ getRegU32(&ctx, 10) ^ getRegU32(&ctx, 2)));
        }
    }

    void runSynthetic()
    {
        reportf("== synthetic guest loops (M insn/s)\n");
        if (!mini::initialise())
        {
            reportf(" FAILED: no memory for guest RAM\n");
            return;
        }
        mini::setVblankEnabled(false);

        // Fill the two buffers with small floats that stay in range under repeated products.
        for (uint32_t i = 0; i < kBufferWords; ++i)
        {
            const float a = 0.5f + static_cast<float>(i % 7u) * 0.0625f;
            const float b = 1.0f;
            std::memcpy(mini::ram() + kBufferA + i * 4u, &a, sizeof(a));
            std::memcpy(mini::ram() + kBufferB + i * 4u, &b, sizeof(b));
        }

        // The call test needs its leaf in the function table: borrow the first free slot.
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
