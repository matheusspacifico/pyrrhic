// SPDX-License-Identifier: GPL-3.0-only
#include "runtime/mini_runtime.h"

#include "ps2_runtime_macros.h"
#include "ps2_runtime.h"
#include "ps2_stubs.h"
#include "ps2_syscalls.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace pyrrhic::mini
{
    namespace
    {
        constexpr uint32_t kMaxKernelNames = 96u;
        constexpr uint32_t kIoSize = PS2_IO_SIZE;
        constexpr uint32_t kGsSize = PS2_GS_PRIV_REG_SIZE;
        constexpr uint32_t kGsCsr = 0x1000u;       // offset of the GS status register
        constexpr uint64_t kGsCsrFinish = 0x2ull;  // "display list finished" event bit
        constexpr uint32_t kDmacFirst = 0x8000u;   // DMA channel registers, offsets in the I/O page
        constexpr uint32_t kDmacLast = 0xE000u;
        constexpr uint32_t kDmacStart = 0x100u;    // "transfer running" bit of a channel control register

        struct State
        {
            uint8_t *rdram = nullptr;
            uint8_t *scratchpad = nullptr;
            uint8_t *io = nullptr; // I/O page followed by the GS privileged registers
            Counters counters = {};
            uint64_t cycles = 0;
            uint64_t nextVblank = kCyclesPerField;
            void (*vblankCallback)() = nullptr;
            bool stop = false;
            bool inHandler = false;
            bool vblankPending = false;
            bool vblankEnabled = true;
            KernelCallCount kernelCalls[kMaxKernelNames] = {};
            uint32_t kernelNameCount = 0;
        };

        State g;
        alignas(16) uint8_t g_dummyRuntime[16];

        inline bool tableSlot(uint32_t address, uint32_t &slot)
        {
            const uint32_t offset = address - g_ps2RecompiledFunctionTableBase;
            slot = offset >> 2;
            return (address & 3u) == 0u && slot < g_ps2RecompiledFunctionTableSlotCount;
        }

        void countKernelCall(const char *name)
        {
            ++g.counters.kernelCalls;
            for (uint32_t i = 0; i < g.kernelNameCount; ++i)
            {
                if (g.kernelCalls[i].name == name)
                {
                    ++g.kernelCalls[i].count;
                    return;
                }
            }
            if (g.kernelNameCount < kMaxKernelNames)
            {
                g.kernelCalls[g.kernelNameCount++] = {name, 1u};
            }
        }

        // Where a special address lives on the host, or null. `size` bytes must fit.
        uint8_t *specialPointer(uint32_t address, uint32_t size, bool write)
        {
            if (ps2IsScratchpadAddress(address))
            {
                const uint32_t offset = ps2ScratchpadOffset(address);
                return offset <= PS2_SCRATCHPAD_SIZE - size ? g.scratchpad + offset : nullptr;
            }
            if (Ps2IsKseg23Address(address))
            {
                return nullptr;
            }
            const uint32_t physical = Ps2PhysicalAddress(address);
            if (physical - PS2_IO_BASE <= kIoSize - size)
            {
                return g.io + (physical - PS2_IO_BASE);
            }
            if (physical - PS2_GS_PRIV_REG_BASE <= kGsSize - size)
            {
                return g.io + kIoSize + (physical - PS2_GS_PRIV_REG_BASE);
            }
            (void)write;
            return nullptr;
        }

        template <typename T>
        T specialRead(uint32_t address)
        {
            ++g.counters.specialReads;
            T value = {};
            if (const uint8_t *src = specialPointer(address, sizeof(T), false))
            {
                std::memcpy(&value, src, sizeof(T));
                if (src == g.io + kIoSize + kGsCsr && sizeof(T) >= 4)
                {
                    // The GS has always finished: nothing is drawn here.
                    uint32_t low;
                    std::memcpy(&low, &value, sizeof(low));
                    low |= static_cast<uint32_t>(kGsCsrFinish);
                    std::memcpy(&value, &low, sizeof(low));
                }
            }
            else
            {
                ++g.counters.unmappedAccesses;
            }
            return value;
        }

        template <typename T>
        void specialWrite(uint32_t address, const T &value)
        {
            ++g.counters.specialWrites;
            uint8_t *dst = specialPointer(address, sizeof(T), true);
            if (dst == nullptr)
            {
                ++g.counters.unmappedAccesses;
                return;
            }
            std::memcpy(dst, &value, sizeof(T));
            const uint32_t offset = static_cast<uint32_t>(dst - g.io);
            if (sizeof(T) == 4 && offset >= kDmacFirst && offset < kDmacLast && (offset & 0xFFu) == 0u)
            {
                // Channel control register: the transfer is over as soon as it is started.
                uint32_t control;
                std::memcpy(&control, dst, sizeof(control));
                control &= ~kDmacStart;
                std::memcpy(dst, &control, sizeof(control));
            }
        }

        void serviceVblank()
        {
            g.vblankPending = false;
            while (g.cycles >= g.nextVblank)
            {
                g.nextVblank += kCyclesPerField;
                ++g.counters.vblanks;
                if (g.vblankCallback != nullptr)
                {
                    g.vblankCallback();
                }
            }
        }

        void kernelCall(const char *name, R5900Context *ctx)
        {
            countKernelCall(name);
            setReturnS32(ctx, 0);
        }
    }

    bool initialise()
    {
        if (g.rdram != nullptr)
        {
            return true;
        }
        g.rdram = static_cast<uint8_t *>(std::calloc(PS2_RAM_SIZE, 1));
        g.scratchpad = static_cast<uint8_t *>(std::calloc(PS2_SCRATCHPAD_SIZE, 1));
        g.io = static_cast<uint8_t *>(std::calloc(kIoSize + kGsSize, 1));
        if (g.rdram == nullptr || g.scratchpad == nullptr || g.io == nullptr)
        {
            shutdown();
            return false;
        }
        ps2SetScratchpadHostPtr(g.scratchpad);
        return true;
    }

    void shutdown()
    {
        std::free(g.rdram);
        std::free(g.scratchpad);
        std::free(g.io);
        g.rdram = nullptr;
        g.scratchpad = nullptr;
        g.io = nullptr;
    }

    uint8_t *ram() { return g.rdram; }
    uint8_t *scratchpad() { return g.scratchpad; }
    PS2Runtime *runtime() { return reinterpret_cast<PS2Runtime *>(g_dummyRuntime); }
    Counters &counters() { return g.counters; }
    uint64_t cycles() { return g.cycles; }

    void resetClock()
    {
        g.cycles = 0;
        g.nextVblank = kCyclesPerField;
        g.vblankPending = false;
    }

    GuestFunction lookup(uint32_t address)
    {
        uint32_t slot = 0;
        return tableSlot(address, slot) ? g_ps2RecompiledFunctionTable[slot] : nullptr;
    }

    bool replace(uint32_t address, GuestFunction function)
    {
        uint32_t slot = 0;
        if (!tableSlot(address, slot))
        {
            return false;
        }
        g_ps2RecompiledFunctionTable[slot] = function;
        return true;
    }

    void setVblankCallback(void (*callback)()) { g.vblankCallback = callback; }
    void setVblankEnabled(bool enabled) { g.vblankEnabled = enabled; }
    void requestStop() { g.stop = true; }
    bool stopRequested() { return g.stop; }
    void clearStop() { g.stop = false; }

    bool step(R5900Context *context)
    {
        if (g.stop)
        {
            return false;
        }
        const GuestFunction function = lookup(context->pc);
        if (function == nullptr)
        {
            ++g.counters.missingTargets;
            std::fprintf(stderr, "[mini] no function for guest pc 0x%08x\n", static_cast<unsigned>(context->pc));
            g.stop = true;
            return false;
        }
        function(g.rdram, context, runtime());
        if (g.vblankPending && !g.inHandler)
        {
            serviceVblank();
        }
        return !g.stop;
    }

    void run(R5900Context *context, uint32_t untilPc)
    {
        while (context->pc != untilPc && step(context))
        {
        }
    }

    uint32_t callHandler(uint32_t handler, uint32_t a0, uint32_t a1, uint32_t gp)
    {
        static R5900Context context;
        const bool nested = g.inHandler;
        if (nested)
        {
            return 0u; // handlers do not nest
        }
        std::memset(static_cast<void *>(&context), 0, sizeof(context));
        context.pc = handler;
        SET_GPR_U32(&context, 4, a0);
        SET_GPR_U32(&context, 5, a1);
        SET_GPR_U32(&context, 28, gp);
        g.inHandler = true;
        run(&context, 0u);
        g.inHandler = false;
        return getRegU32(&context, 2);
    }

    uint32_t kernelCallCounts(KernelCallCount *out, uint32_t capacity)
    {
        const uint32_t count = g.kernelNameCount < capacity ? g.kernelNameCount : capacity;
        std::memcpy(out, g.kernelCalls, count * sizeof(KernelCallCount));
        return count;
    }

    void resetKernelCallCounts()
    {
        g.kernelNameCount = 0;
        g.counters.kernelCalls = 0;
    }

    namespace detail
    {
        inline bool chargeCycles(uint32_t cycles)
        {
            g.cycles += cycles;
            if (g.cycles >= g.nextVblank && !g.inHandler && g.vblankEnabled)
            {
                g.vblankPending = true;
                return true;
            }
            return g.stop;
        }

        void kernelCallByName(const char *name, R5900Context *ctx) { kernelCall(name, ctx); }
        template <typename T> T read(uint32_t address) { return specialRead<T>(address); }
        template <typename T> void write(uint32_t address, const T &value) { specialWrite<T>(address, value); }
        Counters &count() { return g.counters; }
        bool stopped() { return g.stop; }
    }
}

// ---------------------------------------------------------------------------------------
// The PS2Runtime entry points that recompiled code calls. Same contracts as PS2Recomp's.
// ---------------------------------------------------------------------------------------

using namespace pyrrhic::mini;

bool PS2Runtime::dispatchGuestBranch(uint8_t *rdram, R5900Context *ctx, uint32_t targetPc, uint32_t sourcePc,
                                     uint32_t fallthroughPc, GuestBranchKind kind, const char *debugName)
{
    (void)sourcePc;
    (void)debugName;
    ctx->pc = targetPc;
    // A dispatch is a safe point: leave for the run loop when a vertical blank is due.
    if (detail::chargeCycles(8u))
    {
        return false;
    }
    if (kind != GuestBranchKind::DirectCall && kind != GuestBranchKind::IndirectCall)
    {
        return false; // jumps continue from the run loop
    }

    const GuestFunction target = lookup(targetPc);
    if (target == nullptr)
    {
        ++detail::count().missingTargets;
        std::fprintf(stderr, "[mini] call to 0x%08x: no function\n", static_cast<unsigned>(targetPc));
        pyrrhic::mini::requestStop();
        return false;
    }
    ++detail::count().calls;
    target(rdram, ctx, this);
    if (detail::stopped() || ctx->pc == 0u)
    {
        return false;
    }
    if (ctx->pc == targetPc)
    {
        ctx->pc = fallthroughPc; // host routine that returned without touching pc
    }
    return ctx->pc == fallthroughPc;
}

bool PS2Runtime::eeCheckpointDue(uint32_t cycles) noexcept
{
    ++detail::count().checkpoints;
    if (detail::chargeCycles(cycles))
    {
        ++detail::count().yields;
        return true;
    }
    return false;
}

PS2Runtime::RecompiledFunction PS2Runtime::lookupFunction(uint32_t address) { return lookup(address); }
bool PS2Runtime::replaceFunction(uint32_t address, RecompiledFunction func) { return replace(address, func); }
bool PS2Runtime::hasFunction(uint32_t address) const { return lookup(address) != nullptr; }

uint8_t PS2Runtime::Load8(uint8_t *, R5900Context *, uint32_t vaddr) { return detail::read<uint8_t>(vaddr); }
uint16_t PS2Runtime::Load16(uint8_t *, R5900Context *, uint32_t vaddr) { return detail::read<uint16_t>(vaddr); }
uint32_t PS2Runtime::Load32(uint8_t *, R5900Context *, uint32_t vaddr) { return detail::read<uint32_t>(vaddr); }
uint64_t PS2Runtime::Load64(uint8_t *, R5900Context *, uint32_t vaddr) { return detail::read<uint64_t>(vaddr); }
__m128i PS2Runtime::Load128(uint8_t *, R5900Context *, uint32_t vaddr) { return detail::read<__m128i>(vaddr); }
void PS2Runtime::Store8(uint8_t *, R5900Context *, uint32_t vaddr, uint8_t value) { detail::write(vaddr, value); }
void PS2Runtime::Store16(uint8_t *, R5900Context *, uint32_t vaddr, uint16_t value) { detail::write(vaddr, value); }
void PS2Runtime::Store32(uint8_t *, R5900Context *, uint32_t vaddr, uint32_t value) { detail::write(vaddr, value); }
void PS2Runtime::Store64(uint8_t *, R5900Context *, uint32_t vaddr, uint64_t value) { detail::write(vaddr, value); }
void PS2Runtime::Store128(uint8_t *, R5900Context *, uint32_t vaddr, __m128i value) { detail::write(vaddr, value); }

void PS2Runtime::SignalException(R5900Context *ctx, PS2Exception exception)
{
    std::fprintf(stderr, "[mini] guest exception %d at pc 0x%08x\n", static_cast<int>(exception), static_cast<unsigned>(ctx->pc));
    pyrrhic::mini::requestStop();
}

void PS2Runtime::handleBreak(uint8_t *, R5900Context *ctx)
{
    std::fprintf(stderr, "[mini] guest break at pc 0x%08x\n", static_cast<unsigned>(ctx->pc));
    pyrrhic::mini::requestStop();
}

void PS2Runtime::handleSyscall(uint8_t *, R5900Context *ctx, uint32_t)
{
    detail::kernelCallByName("raw syscall", ctx);
}

void PS2Runtime::clearLLBit(R5900Context *ctx) { ctx->llbit = 0u; }
void PS2Runtime::handleTLBP(uint8_t *, R5900Context *) {}
void PS2Runtime::handleTLBR(uint8_t *, R5900Context *) {}
void PS2Runtime::handleTLBWI(uint8_t *, R5900Context *) {}
void PS2Runtime::handleTLBWR(uint8_t *, R5900Context *) {}

// The kernel calls and SDK stubs that this game's kernel-call wrappers are bound to: count
// the call and return 0 ("ok"). (PS2Recomp's full lists cannot be instantiated wholesale:
// one of them names a routine twice.)
#define PYR_MINI_CALL(name)                                             \
    void name(uint8_t *, R5900Context *ctx, PS2Runtime *)               \
    {                                                                   \
        static const char kName[] = #name;                              \
        pyrrhic::mini::detail::kernelCallByName(kName, ctx);            \
    }

#define PYR_MINI_SYSCALLS(X)                                                                  \
    X(AddDmacHandler) X(AddIntcHandler) X(ChangeThreadPriority) X(CreateSema) X(CreateThread) \
    X(Deci2Call) X(DeleteSema) X(DeleteThread) X(DisableDmac) X(DisableIntc) X(EnableDmac)    \
    X(EnableIntc) X(EndOfHeap) X(FlushCache) X(GetMemorySize) X(GetOsdConfigParam)            \
    X(GetThreadId) X(GsGetIMR) X(GsPutIMR) X(InitTLB) X(PollSema) X(ReferThreadStatus)        \
    X(RemoveDmacHandler) X(RemoveIntcHandler) X(RotateThreadReadyQueue) X(SetGsCrt)           \
    X(SetOsdConfigParam) X(SetVSyncFlag) X(SignalSema) X(StartThread) X(SuspendThread)        \
    X(TerminateThread) X(WaitSema) X(WakeupThread) X(iFlushCache) X(iSignalSema)              \
    X(iWakeupThread)

#define PYR_MINI_STUBS(X)                                                                     \
    X(isceSifSetDChain) X(isceSifSetDma) X(sceSifDmaStat) X(sceSifGetReg) X(sceSifSetDChain)  \
    X(sceSifSetDma) X(sceSifSetReg) X(sceSifStopDma)

namespace ps2_syscalls
{
    PYR_MINI_SYSCALLS(PYR_MINI_CALL)
}

namespace ps2_stubs
{
    PYR_MINI_STUBS(PYR_MINI_CALL)
}
