// SPDX-License-Identifier: GPL-3.0-only
#ifndef PYRRHIC_RUNTIME_MINI_RUNTIME_H
#define PYRRHIC_RUNTIME_MINI_RUNTIME_H

#include <cstdint>

struct R5900Context;
class PS2Runtime;

namespace pyrrhic::mini
{
    using GuestFunction = void (*)(uint8_t *, R5900Context *, PS2Runtime *);

    struct Counters
    {
        uint64_t calls;
        uint64_t checkpoints;
        uint64_t yields;
        uint64_t specialReads;
        uint64_t specialWrites;
        uint64_t unmappedAccesses;
        uint64_t kernelCalls;
        uint64_t vblanks;
        uint64_t missingTargets;
    };

    constexpr uint64_t kCyclesPerField = 294912000ull * 1001ull / 60000ull;

    bool initialise();
    void shutdown();

    uint8_t *ram();
    uint8_t *scratchpad();
    PS2Runtime *runtime();
    Counters &counters();
    uint64_t cycles();
    void resetClock();

    GuestFunction lookup(uint32_t address);
    bool replace(uint32_t address, GuestFunction function);

    void setVblankCallback(void (*callback)());
    void setVblankEnabled(bool enabled);
    void requestStop();
    bool stopRequested();
    void clearStop();

    bool step(R5900Context *context);

    void run(R5900Context *context, uint32_t untilPc);

    uint32_t callHandler(uint32_t handler, uint32_t a0, uint32_t a1, uint32_t gp);

    struct KernelCallCount
    {
        const char *name;
        uint32_t count;
    };
    uint32_t kernelCallCounts(KernelCallCount *out, uint32_t capacity);
    void resetKernelCallCounts();
}

#endif
