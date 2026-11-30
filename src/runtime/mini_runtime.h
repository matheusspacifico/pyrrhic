// SPDX-License-Identifier: GPL-3.0-only
//
// Minimal runtime core for the M2 logic benchmark: guest RAM, function-table dispatch,
// special-address memory, interrupt-handler calls and kernel-call stand-ins. It supplies
// its own definitions of the PS2Runtime entry points that recompiled code calls, so the
// recompiler output links without PS2Recomp's runtime library (no raylib, host threads,
// IOP, GS, VU1 or audio). It is a measuring tool, not the port's runtime:
//   - there is one guest thread; kernel calls that would block or switch threads return
//     at once ("ok") and are counted by name;
//   - hardware registers read back what was written, DMA transfers complete instantly and
//     the GS always reports FINISH;
//   - the PS2Runtime pointer handed to guest code is a dummy that is never dereferenced.
// Platform neutral (no <3ds.h>, no raylib).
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
        uint64_t calls;            // guest-to-guest calls dispatched
        uint64_t checkpoints;      // loop back-edge checkpoints passed
        uint64_t yields;           // returns to the run loop for a pending vertical blank
        uint64_t specialReads;     // loads from hardware / scratchpad / mirror addresses
        uint64_t specialWrites;
        uint64_t unmappedAccesses; // special addresses with nothing behind them
        uint64_t kernelCalls;
        uint64_t vblanks;
        uint64_t missingTargets;   // dispatches to an address without a function
    };

    // Guest "time" is counted as PS2Recomp does: 32 cycles per loop checkpoint, 8 per
    // dispatched call, one vertical blank per field's worth of EE clock.
    constexpr uint64_t kCyclesPerField = 294912000ull * 1001ull / 60000ull;

    // Allocates guest RAM. False if the memory is not available.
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

    // Called from the run loop each time a field's worth of guest cycles has passed.
    void setVblankCallback(void (*callback)());
    // Off: the guest clock no longer interrupts running code (synthetic workloads).
    void setVblankEnabled(bool enabled);
    void requestStop();
    bool stopRequested();
    void clearStop();

    // Runs the function at context->pc once: until it returns, jumps elsewhere or yields.
    // Returns false when a stop was requested or there is no function at that address.
    bool step(R5900Context *context);

    // Runs guest code on `context` from context->pc until a stop is requested or the
    // program counter reaches `untilPc` at a function boundary.
    void run(R5900Context *context, uint32_t untilPc);

    // Calls a guest routine the way the kernel calls an interrupt handler: its own context,
    // arguments in a0/a1, the given gp, no stack, runs to completion. Returns v0.
    uint32_t callHandler(uint32_t handler, uint32_t a0, uint32_t a1, uint32_t gp);

    // Names and hit counts of the kernel/SDK calls made since the last reset (for reports).
    struct KernelCallCount
    {
        const char *name;
        uint32_t count;
    };
    uint32_t kernelCallCounts(KernelCallCount *out, uint32_t capacity);
    void resetKernelCallCounts();
}

#endif // PYRRHIC_RUNTIME_MINI_RUNTIME_H
