// SPDX-License-Identifier: GPL-3.0-only
//
// Game overrides for SCUS-97399 (NTSC-U). The boot ELF is stripped, so the Ghidra export only
// binds the kernel syscall wrappers. The statically linked Sony SDK routines below talk to
// the IOP through the raw SIF command protocol, which the runtime does not emulate; each one
// is rebound to the runtime's own implementation of the same SDK call.
//
// Addresses were identified by PS2Recomp's analyzer (SDK signature scan) on the user's own
// ELF and are only valid for the build matched by the descriptor at the bottom.
//
// Beyond the SDK bindings this file works around three gaps of the stock runtime that
// stopped the boot (docs/M1-NOTES.md, "Boot on PC"): no GS FINISH interrupt, a
// controller-bus IOP service that never answers, and the game's own file module, which
// is replaced natively in scus_97399_files.cpp.
#include "game_overrides.h"
#include "scus_97399_files.h"
#include "scus_97399_input.h"
#include "ps2_runtime.h"
#include "ps2_runtime_macros.h"
#include "runtime/ee_scheduler.h"
#include "runtime/ps2_memory.h"
#include "runtime/snapshot.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <iostream>
#include <map>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace pyrrhic
{
    // Defined only in instruction-counting builds (src/runtime/insn_count.cpp).
    void countedFrameBoundary() __attribute__((weak));
}

namespace
{
    struct Binding
    {
        uint32_t address;
        const char *handler;
    };

    constexpr Binding kSdkBindings[] = {
        // SIF command layer: sets up the EE<->IOP command channel and its handler table.
        {0x00296518u, "sceSifInitCmd"},
        {0x00296798u, "sceSifExitCmd"},
        {0x002967D0u, "sceSifAddCmdHandler"},
        {0x00296848u, "sceSifRemoveCmdHandler"},
        {0x002969D0u, "sceSifSendCmd"},
        // SIF RPC layer: initialises RPC, binds a client to an IOP service, calls it and
        // polls for completion. Everything the game asks of the IOP goes through these.
        {0x00296C48u, "sceSifInitRpc"},
        {0x00297290u, "sceSifBindRpc"},
        {0x00297470u, "sceSifCallRpc"},
        {0x00297670u, "sceSifCheckStatRpc"},
        // IOP heap and module loading.
        {0x00298770u, "sceSifInitIopHeap"},
        {0x002987F8u, "sceSifAllocIopHeap"},
        {0x00298AA0u, "sceSifLoadFileReset"},
        {0x00298AD8u, "_sceSifLoadModuleBuffer"},
        {0x00298D08u, "_sceSifLoadModule"},
        // IOP reset / reboot handshake.
        {0x00298F78u, "sceSifResetIop"},
        {0x002990D0u, "sceSifSyncIop"},
        {0x00299120u, "sceSifRebootIop"},
        // Disc drive control. The SDK versions issue drive commands over SIF RPC to an IOP
        // service that the runtime does not provide.
        {0x0027A5A8u, "sceCdSync"},
        {0x0027A648u, "sceCdSyncS"},
        {0x0027A810u, "sceCdInit"},
        {0x0027ABD0u, "sceCdMmode"},
        // File I/O (the SDK's fileio RPC client): served from the host directory instead.
        {0x00297DC0u, "sceFsInit"},
        {0x00298058u, "sceFsReset"},
        {0x00298090u, "sceOpen"},
        {0x00298320u, "sceClose"},
        {0x002984A0u, "sceRead"},
    };

    // SDK routine that asks the drive whether the disc is dual layer and where the second
    // layer starts: (int *isDual, uint32_t *layer1Start) -> nonzero on success. The runtime
    // has no handler for it. The game only forwards the two values to its file module,
    // which uses them to find the second archive on the disc; the native file service
    // opens both archives by name instead, so "single layer" is a safe answer (checked by
    // booting with a file taken from the second archive, docs/M1-NOTES.md).
    constexpr uint32_t kReadDvdDualInfoAddress = 0x0027AB00u;

    void readDvdDualInfo(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)runtime;
        const uint32_t zero = 0u;
        for (int reg = 4; reg <= 5; ++reg)
        {
            const uint32_t address = getRegU32(ctx, reg);
            if (uint8_t *dst = address != 0u ? getMemPtr(rdram, address) : nullptr)
            {
                std::memcpy(dst, &zero, sizeof(zero));
            }
        }
        std::cerr << "[pyrrhic] sceCdReadDvdDualInfo -> single layer" << std::endl;
        setReturnS32(ctx, 1);
    }

    // Boot diagnostics, only installed when PYRRHIC_TRACE_RPC is set: print the first SIF RPC
    // binds and calls (service id, function number, payload sizes) before handing them to
    // the runtime. This is how the list of IOP services in docs/M1-NOTES.md was obtained.
    constexpr uint32_t kSifBindRpcAddress = 0x00297290u;
    constexpr uint32_t kSifCallRpcAddress = 0x00297470u;
    PS2Runtime::RecompiledFunction g_runtimeSifBindRpc = nullptr;
    PS2Runtime::RecompiledFunction g_runtimeSifCallRpc = nullptr;
    int g_rpcTraceBudget = 400;

    void tracedSifBindRpc(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        if (g_rpcTraceBudget > 0)
        {
            --g_rpcTraceBudget;
            std::cerr << "[pyrrhic:rpc] bind client=0x" << std::hex << getRegU32(ctx, 4)
                      << " sid=0x" << getRegU32(ctx, 5) << std::dec << std::endl;
        }
        g_runtimeSifBindRpc(rdram, ctx, runtime);
    }

    void tracedSifCallRpc(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        if (g_rpcTraceBudget > 0)
        {
            --g_rpcTraceBudget;
            std::cerr << "[pyrrhic:rpc] call client=0x" << std::hex << getRegU32(ctx, 4)
                      << " fn=0x" << getRegU32(ctx, 5) << " mode=0x" << getRegU32(ctx, 6)
                      << std::dec << " send=" << getRegU32(ctx, 8) << " recv=" << getRegU32(ctx, 10)
                      << std::endl;
        }
        const bool traced = g_rpcTraceBudget > 0;
        const auto start = std::chrono::steady_clock::now();
        g_runtimeSifCallRpc(rdram, ctx, runtime);
        if (traced)
        {
            const auto micros = std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now() - start).count();
            std::cerr << "[pyrrhic:rpc]   -> " << static_cast<int32_t>(getRegU32(ctx, 2)) << " after " << micros
                      << " us, pc=0x" << std::hex << ctx->pc << std::dec << std::endl;
        }
    }

    // SDK debug-console write: (const char *text, int length) -> bytes written. The SDK
    // version blocks on a debug-host channel that does not exist here and the runtime's
    // handler for it is a hard error, so print the text on the host instead.
    // ASSUMPTION: argument order inferred from the values seen at the first call.
    // A line that repeats is printed once and then counted, because the game retries some
    // failed operations in a tight loop.
    constexpr uint32_t kTtyWriteAddress = 0x00294ED8u;
    std::string g_lastTtyLine;
    uint64_t g_ttyRepeats = 0u;

    void ttyWrite(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)runtime;
        const uint32_t address = getRegU32(ctx, 4);
        const uint32_t length = getRegU32(ctx, 5);
        const uint8_t *text = (address != 0u && length <= 4096u) ? getMemPtr(rdram, address) : nullptr;
        if (text != nullptr && length != 0u)
        {
            const std::string line(reinterpret_cast<const char *>(text), length);
            if (line == g_lastTtyLine)
            {
                // Report progress at 1, 10, 100, ... repeats.
                ++g_ttyRepeats;
                uint64_t power = 1u;
                while (power * 10u <= g_ttyRepeats)
                {
                    power *= 10u;
                }
                if (g_ttyRepeats == power)
                {
                    std::cout << "[tty] (previous line repeated " << g_ttyRepeats << " times)" << std::endl;
                }
            }
            else
            {
                g_lastTtyLine = line;
                g_ttyRepeats = 0u;
                std::cout << "[tty] " << line;
                if (line.back() != '\n')
                {
                    std::cout << '\n';
                }
                std::cout.flush();
            }
        }
        setReturnS32(ctx, static_cast<int32_t>(length));
    }

    // Game routine that receives main's (argc, argv) and picks where files come from: the
    // disc when argv[0] names the disc drive, a development host otherwise (which expects a
    // different directory layout). The runtime starts the game without arguments, so call
    // the original with the argv[0] a retail boot would pass.
    constexpr uint32_t kSelectFileDeviceAddress = 0x0017AA88u;
    constexpr char kBootPath[] = "cdrom0:\\SCUS_973.99;1";
    PS2Runtime::RecompiledFunction g_originalSelectFileDevice = nullptr;

    void selectFileDeviceWithDiscArgs(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        // Borrow 64 bytes of guest stack for argv[0]'s pointer and text; the callee's own
        // frames grow below the lowered stack pointer and cannot overwrite them.
        constexpr uint32_t kScratch = 64u;
        const uint32_t savedSp = getRegU32(ctx, 29);
        const uint32_t scratch = savedSp - kScratch;
        uint8_t *host = getMemPtr(rdram, scratch);
        if (g_originalSelectFileDevice == nullptr || host == nullptr)
        {
            setReturnS32(ctx, 1);
            return;
        }

        const uint32_t textAddress = scratch + 8u;
        std::memcpy(host, &textAddress, sizeof(textAddress));
        std::memcpy(host + 8, kBootPath, sizeof(kBootPath));

        SET_GPR_U32(ctx, 29, scratch);
        SET_GPR_U32(ctx, 4, 1u);
        SET_GPR_U32(ctx, 5, scratch);
        g_originalSelectFileDevice(rdram, ctx, runtime);
        SET_GPR_U32(ctx, 29, savedSp);
    }

    // The game's GS interrupt handler watches for the FINISH event of the display list sent
    // last and moves a "draw pending" word from 1 to 2; several places in the game spin
    // until that has happened (two routines of their own and loops inlined elsewhere).
    // The runtime sets the FINISH bit in the GS status register when a list has been
    // processed but raises no GS interrupt, so the handler never runs. Raise it through
    // the scheduler: on entry to the two wait routines (no delay) and from the game's
    // vertical-blank handler (covers the inlined loops, at most one field late). The
    // original routines run unchanged afterwards.
    constexpr uint32_t kDrawWaitAddresses[] = {
        0x00183878u, // wait routine
        0x0017A2A0u, // end-of-frame routine, waits first
        0x00182F28u, // vertical-blank interrupt handler
    };
    constexpr int kDrawWaitCount = 3;
    constexpr uint32_t kDrawPendingAddress = 0x0029C7D0u;
    constexpr uint32_t kIntcCauseGs = 0u;
    constexpr uint64_t kGsCsrFinish = 0x2u;
    PS2Runtime::RecompiledFunction g_originalDrawWait[kDrawWaitCount] = {};
    uint64_t g_drawWaitRaised[kDrawWaitCount] = {};
    bool g_traceFrames = false;

    // PYRRHIC_PROFILE=1: a host thread samples the main guest thread's program counter
    // every millisecond and prints the busiest 256-byte code blocks every 20 seconds.
    // Diagnostic only; the read of the counter is deliberately unsynchronised.
    std::atomic<const R5900Context *> g_profiledContext{nullptr};

    void profileLoop()
    {
        std::map<uint32_t, uint32_t> blocks;
        std::map<uint32_t, uint32_t> returns;
        uint32_t samples = 0;
        auto nextReport = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        for (;;)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            const R5900Context *ctx = g_profiledContext.load(std::memory_order_relaxed);
            if (ctx == nullptr)
            {
                continue;
            }
            ++blocks[ctx->pc >> 8];
            ++returns[getRegU32(ctx, 31) >> 8];
            ++samples;
            if (std::chrono::steady_clock::now() < nextReport)
            {
                continue;
            }
            for (const auto *table : {&blocks, &returns})
            {
                std::vector<std::pair<uint32_t, uint32_t>> sorted(table->begin(), table->end());
                std::sort(sorted.begin(), sorted.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
                std::cerr << (table == &blocks ? "[pyrrhic:profile] pc " : "[pyrrhic:profile] ra ") << samples << " samples:";
                for (size_t i = 0; i < sorted.size() && i < 12; ++i)
                {
                    std::cerr << " 0x" << std::hex << (sorted[i].first << 8) << std::dec << "=" << sorted[i].second;
                }
                std::cerr << std::endl;
            }
            blocks.clear();
            returns.clear();
            samples = 0;
            nextReport += std::chrono::seconds(20);
        }
    }

    // Benchmark support (docs/M2-NOTES.md): PYRRHIC_SNAPSHOT_FRAME=N writes the guest state
    // at the start of the N-th end-of-frame routine to PYRRHIC_SNAPSHOT_PATH (default
    // frame.pyrsnap in the working directory). The interrupt handlers the game registered
    // are part of it, so the two kernel "add interrupt handler" wrappers are watched:
    // (cause, handler, next, argument); the second variant is the one that passes an argument.
    constexpr uint32_t kAddIntcHandlerAddresses[2] = {0x00293900u, 0x00293910u};
    PS2Runtime::RecompiledFunction g_originalAddIntcHandler[2] = {};
    pyrrhic::SnapshotIrqHandler g_irqHandlers[pyrrhic::kSnapshotMaxIrqHandlers] = {};
    uint32_t g_irqHandlerCount = 0u;
    uint32_t g_snapshotFrame = 0u;

    template <int Index>
    void watchedAddIntcHandler(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        if (g_irqHandlerCount < pyrrhic::kSnapshotMaxIrqHandlers)
        {
            g_irqHandlers[g_irqHandlerCount++] = {getRegU32(ctx, 4), getRegU32(ctx, 5),
                                                  Index == 1 ? getRegU32(ctx, 7) : 0u, getRegU32(ctx, 28)};
        }
        g_originalAddIntcHandler[Index](rdram, ctx, runtime);
    }

    void maybeWriteSnapshot(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        static uint32_t frame = 0u;
        if (++frame != g_snapshotFrame)
        {
            return;
        }
        const char *path = std::getenv("PYRRHIC_SNAPSHOT_PATH");
        if (path == nullptr || path[0] == '\0')
        {
            path = "frame.pyrsnap";
        }
        const bool ok = pyrrhic::writeSnapshot(path, rdram, runtime->memory().getScratchpad(), *ctx,
                                               g_irqHandlers, g_irqHandlerCount, frame);
        std::cerr << "[pyrrhic:snapshot] frame " << frame << (ok ? " written to " : " NOT written to ") << path
                  << " (" << g_irqHandlerCount << " interrupt handlers)" << std::endl;
    }

    template <int Index>
    void drawWait(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        if (Index == 1)
        {
            g_profiledContext.store(ctx, std::memory_order_relaxed);
        }
        uint32_t pending = 0u;
        if (const uint8_t *src = getConstMemPtr(rdram, kDrawPendingAddress))
        {
            std::memcpy(&pending, src, sizeof(pending));
        }
        if (pending == 1u)
        {
            // Measured: the bit is always set by the time the game gets here.
            const std::atomic<uint64_t> &csr = runtime->memory().gs().csr;
            if ((csr.load() & kGsCsrFinish) != 0u)
            {
                runtime->eeScheduler().dispatchIrq(false, kIntcCauseGs);
                ++g_drawWaitRaised[Index];
            }
        }
        if (Index == 1)
        {
            pyrrhic::game::inputFrameBoundary(runtime);
        }
        if (Index == 1 && g_snapshotFrame != 0u)
        {
            maybeWriteSnapshot(rdram, ctx, runtime);
        }
        if (Index == 1 && pyrrhic::countedFrameBoundary != nullptr)
        {
            pyrrhic::countedFrameBoundary();
        }
        if (Index == 1 && g_traceFrames)
        {
            // End-of-frame routine: report pacing every 60 frames.
            static auto last = std::chrono::steady_clock::now();
            static uint32_t frames = 0;
            if (++frames % 60u == 0u)
            {
                const auto now = std::chrono::steady_clock::now();
                std::cerr << "[pyrrhic:frame] " << frames << " frames, last 60 in "
                          << std::chrono::duration_cast<std::chrono::milliseconds>(now - last).count()
                          << " ms; gs irq raised wait/frame/vblank " << g_drawWaitRaised[0] << "/"
                          << g_drawWaitRaised[1] << "/" << g_drawWaitRaised[2] << std::endl;
                last = now;
            }
        }
        g_originalDrawWait[Index](rdram, ctx, runtime);
    }

    // SDK controller-bus routine: (socket) -> 1 when a device is connected on that socket,
    // 3 otherwise. The SDK's memory-card routines ask it first and give up at once on 3;
    // on 1 they send a request to the controller-bus IOP service and wait for the reply.
    // That service is one of the original IOP modules running on the IOP interpreter
    // without the serial hardware behind it, and its request handler never completes, which
    // freezes the whole runtime. Report "nothing connected" until pads and memory cards
    // are implemented natively (M3/M6).
    constexpr uint32_t kDbcGetConnectionAddress = 0x0027B2B8u;

    void dbcGetConnection(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        setReturnS32(ctx, 3);
    }

    void applyScus97399(PS2Runtime &runtime)
    {
        for (const Binding &binding : kSdkBindings)
        {
            if (!ps2_game_overrides::bindAddressHandler(runtime, binding.address, binding.handler))
            {
                std::cerr << "[pyrrhic] could not bind " << binding.handler << std::endl;
            }
        }
        runtime.replaceFunction(kReadDvdDualInfoAddress, readDvdDualInfo);

        runtime.replaceFunction(kTtyWriteAddress, ttyWrite);
        runtime.replaceFunction(kDbcGetConnectionAddress, dbcGetConnection);

        if (std::getenv("PYRRHIC_TRACE_RPC") != nullptr)
        {
            g_runtimeSifBindRpc = runtime.lookupFunction(kSifBindRpcAddress);
            g_runtimeSifCallRpc = runtime.lookupFunction(kSifCallRpcAddress);
            if (g_runtimeSifBindRpc != nullptr && g_runtimeSifCallRpc != nullptr)
            {
                runtime.replaceFunction(kSifBindRpcAddress, tracedSifBindRpc);
                runtime.replaceFunction(kSifCallRpcAddress, tracedSifCallRpc);
            }
        }

        pyrrhic::game::installScus97399FileService(runtime);
        pyrrhic::game::installScus97399Input(runtime);

        if (const char *frame = std::getenv("PYRRHIC_SNAPSHOT_FRAME"))
        {
            g_snapshotFrame = static_cast<uint32_t>(std::strtoul(frame, nullptr, 10));
            static constexpr PS2Runtime::RecompiledFunction kWatched[2] = {
                watchedAddIntcHandler<0>, watchedAddIntcHandler<1>};
            for (int i = 0; i < 2; ++i)
            {
                g_originalAddIntcHandler[i] = runtime.lookupFunction(kAddIntcHandlerAddresses[i]);
                if (g_originalAddIntcHandler[i] != nullptr)
                {
                    runtime.replaceFunction(kAddIntcHandlerAddresses[i], kWatched[i]);
                }
            }
        }

        g_traceFrames = std::getenv("PYRRHIC_TRACE_FRAMES") != nullptr;
        if (std::getenv("PYRRHIC_PROFILE") != nullptr)
        {
            std::thread(profileLoop).detach();
        }
        static constexpr PS2Runtime::RecompiledFunction kDrawWaits[kDrawWaitCount] = {
            drawWait<0>, drawWait<1>, drawWait<2>};
        for (int i = 0; i < kDrawWaitCount; ++i)
        {
            g_originalDrawWait[i] = runtime.lookupFunction(kDrawWaitAddresses[i]);
            if (g_originalDrawWait[i] != nullptr)
            {
                runtime.replaceFunction(kDrawWaitAddresses[i], kDrawWaits[i]);
            }
        }

        g_originalSelectFileDevice = runtime.lookupFunction(kSelectFileDeviceAddress);
        runtime.replaceFunction(kSelectFileDeviceAddress, selectFileDeviceWithDiscArgs);
    }
}

PS2_REGISTER_GAME_OVERRIDE("Pyrrhic SCUS-97399 SDK bindings", "SCUS_973.99", 0x00100008u, 0x822956F8u, applyScus97399)
