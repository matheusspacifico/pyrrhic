// SPDX-License-Identifier: GPL-3.0-only
#include "scus_97399_bench.h"

#include "hal/clock.h"
#include "hal/perf_counters.h"
#include "ps2_runtime_macros.h"
#include "ps2_runtime.h"
#include "runtime/mini_runtime.h"
#include "runtime/report.h"
#include "runtime/snapshot.h"

#include <cstdio>
#include <cstring>

namespace pyrrhic
{
    extern uint64_t g_insnCounts[] __attribute__((weak));
}

namespace pyrrhic::game
{
    namespace
    {
        using mini::GuestFunction;

        // The game's frame structure, as far as the benchmark needs it (addresses are for
        // this build only; behaviour described from docs/M1-NOTES.md and M2-NOTES.md):
        //  - the end-of-frame routine is entered once per frame; it first waits for the
        //    display list sent last to be finished;
        //  - a separate routine waits for the same thing;
        //  - a third routine waits for a number of vertical blanks by polling a counter
        //    that the game's vertical-blank interrupt handler advances, with a delay loop
        //    between polls. Time spent in it is waiting, not logic.
        constexpr uint32_t kEndOfFrame = 0x0017A2A0u;
        constexpr uint32_t kDrawWait = 0x00183878u;
        constexpr uint32_t kVblankWait = 0x0017A1D0u;
        constexpr uint32_t kVblankWaitEnd = 0x0017A2A0u; // first address after the routine
        // Word the game sets to 1 when it sends a display list; its GS interrupt handler
        // moves it to 2 on the FINISH event.
        constexpr uint32_t kDrawPendingAddress = 0x0029C7D0u;
        constexpr uint32_t kIntcGs = 0u;
        constexpr uint32_t kIntcVblankStart = 2u;
        constexpr uint32_t kIntcVblankEnd = 3u;
        constexpr uint32_t kInsnCountSlots = 1u << 19;
        constexpr uint32_t kInsnCountBase = 0x00100000u;

        // Routines that the PC runner rebinds to PS2Recomp's SDK implementations or replaces
        // (src/game/scus_97399.cpp, scus_97399_files.cpp). Their original code talks to the
        // IOP and would never finish here, so each becomes "count the call, return 0".
        struct Binding
        {
            uint32_t address;
            const char *name;
        };
        constexpr Binding kHostRoutines[] = {
            {0x00296518u, "sceSifInitCmd"}, {0x00296798u, "sceSifExitCmd"},
            {0x002967D0u, "sceSifAddCmdHandler"}, {0x00296848u, "sceSifRemoveCmdHandler"},
            {0x002969D0u, "sceSifSendCmd"}, {0x00296C48u, "sceSifInitRpc"},
            {0x00297290u, "sceSifBindRpc"}, {0x00297470u, "sceSifCallRpc"},
            {0x00297670u, "sceSifCheckStatRpc"}, {0x00298770u, "sceSifInitIopHeap"},
            {0x002987F8u, "sceSifAllocIopHeap"}, {0x00298AA0u, "sceSifLoadFileReset"},
            {0x00298AD8u, "_sceSifLoadModuleBuffer"}, {0x00298D08u, "_sceSifLoadModule"},
            {0x00298F78u, "sceSifResetIop"}, {0x002990D0u, "sceSifSyncIop"},
            {0x00299120u, "sceSifRebootIop"}, {0x0027A5A8u, "sceCdSync"},
            {0x0027A648u, "sceCdSyncS"}, {0x0027A810u, "sceCdInit"},
            {0x0027ABD0u, "sceCdMmode"}, {0x00297DC0u, "sceFsInit"},
            {0x00298058u, "sceFsReset"}, {0x00298090u, "sceOpen"},
            {0x00298320u, "sceClose"}, {0x002984A0u, "sceRead"},
            {0x0027AB00u, "sceCdReadDvdDualInfo"}, {0x00294ED8u, "debug console write"},
            {0x0027B2B8u, "sceDbcGetConnection"},
        };
        constexpr uint32_t kHostRoutineCount = sizeof(kHostRoutines) / sizeof(kHostRoutines[0]);
        uint32_t g_hostRoutineHits[kHostRoutineCount] = {};

        struct ReplayState
        {
            R5900Context context;
            SnapshotInfo info = {};
            bool loaded = false;
            GuestFunction originalEndOfFrame = nullptr;
            GuestFunction originalDrawWait = nullptr;
            GuestFunction originalVblankWait = nullptr;
            uint32_t framesWanted = 0;
            uint32_t framesSeen = 0;
            uint64_t frameStartTicks = 0;
            uint64_t frameWaitTicks = 0;
            uint64_t waitStartTicks = 0;
            uint64_t waitStartInstructions = 0;
            bool waiting = false;
            ReplayResult result = {};
        };
        ReplayState s;
        bool g_perfEnabled = false;
        bool g_perfRunning = false;
        uint32_t g_perfPair = 0;
        uint32_t g_perfFrame = 0;
        int32_t g_perfFixedPair = -1;

        void perfCloseFrame()
        {
            if (!g_perfRunning)
            {
                return;
            }
            const hal::PerfSample sample = hal::perfStop();
            g_perfRunning = false;
            ReplayPerf &total = s.result.perf[g_perfPair];
            total.cycles += sample.cycles;
            total.count0 += sample.count0;
            total.count1 += sample.count1;
            ++total.frames;
            if (g_perfFrame < kMaxPerfFrames)
            {
                s.result.perfFrameCount0[g_perfFrame] = sample.count0;
            }
        }

        void perfOpenFrame(uint32_t frame)
        {
            const uint32_t pairs = hal::perfPairCount() < kMaxPerfPairs ? hal::perfPairCount() : kMaxPerfPairs;
            if (!g_perfEnabled || pairs == 0u)
            {
                return;
            }
            g_perfPair = g_perfFixedPair >= 0 ? static_cast<uint32_t>(g_perfFixedPair) % pairs : frame % pairs;
            g_perfFrame = frame;
            g_perfRunning = true;
            hal::perfStart(g_perfPair);
        }

        uint64_t countedInstructions()
        {
            if (g_insnCounts == nullptr)
            {
                return 0u;
            }
            uint64_t total = 0;
            for (uint32_t i = 0; i < kInsnCountSlots; ++i)
            {
                total += g_insnCounts[i];
            }
            return total;
        }

        template <uint32_t Index>
        void hostRoutine(uint8_t *, R5900Context *ctx, PS2Runtime *)
        {
            ++g_hostRoutineHits[Index];
            setReturnS32(ctx, 0);
            ctx->pc = getRegU32(ctx, 31);
        }

        // The sound client's "module command" submit routines and its reply pump (see
        // scus_97399_files.cpp). The game queues a few commands every frame, some with a
        // completion routine that the pump is expected to call later with the reply, and
        // eventually waits for those replies. Here every command "succeeds" with result 0
        // and no data: the completion routines run at the next pump, as on the PC runner,
        // but nothing is loaded or played.
        constexpr uint32_t kSubmitShort[3] = {0x0026C940u, 0x0026C980u, 0x0026C9C8u};
        constexpr uint32_t kSubmitData[3] = {0x0026CA18u, 0x0026CA50u, 0x0026CA90u};
        constexpr uint32_t kPump = 0x0026B918u;
        struct Completion
        {
            uint32_t routine;
            uint64_t argument;
        };
        constexpr uint32_t kMaxCompletions = 64u;
        Completion g_completions[kMaxCompletions];
        uint32_t g_completionCount = 0;
        uint32_t g_moduleCommands = 0;
        uint32_t g_pumpCalls = 0;
        uint32_t g_completionsRun = 0;
        GuestFunction g_originalPump = nullptr;

        // Kind 0: short command, 1: short with completion (routine in the eighth argument
        // register, its 64-bit argument in the caller's first stack slot), 2: data command,
        // 3: data with completion (routine and argument in the fifth and sixth registers).
        template <int Kind>
        void submitCommand(uint8_t *rdram, R5900Context *ctx, PS2Runtime *)
        {
            ++g_moduleCommands;
            uint32_t routine = 0;
            uint64_t argument = 0;
            if (Kind == 1)
            {
                routine = getRegU32(ctx, 11);
                if (const uint8_t *slot = getConstMemPtr(rdram, getRegU32(ctx, 29)))
                {
                    std::memcpy(&argument, slot, sizeof(argument));
                }
            }
            else if (Kind == 3)
            {
                routine = getRegU32(ctx, 8);
                argument = GPR_U64(ctx, 9);
            }
            if (routine != 0u && g_completionCount < kMaxCompletions)
            {
                g_completions[g_completionCount++] = {routine, argument};
            }
            setReturnS32(ctx, 0);
            ctx->pc = getRegU32(ctx, 31);
        }

        void pumpReplies(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            ++g_pumpCalls;
            const uint32_t returnAddress = getRegU32(ctx, 31);
            while (g_completionCount > 0u)
            {
                const Completion completion = g_completions[0];
                --g_completionCount;
                std::memmove(&g_completions[0], &g_completions[1], sizeof(Completion) * g_completionCount);
                const GuestFunction routine = mini::lookup(completion.routine);
                if (routine == nullptr)
                {
                    continue;
                }
                ++g_completionsRun;
                SET_GPR_S32(ctx, 4, 0);
                SET_GPR_U64(ctx, 5, completion.argument);
                SET_GPR_U32(ctx, 31, returnAddress);
                ctx->pc = completion.routine;
                routine(rdram, ctx, runtime);
                if (ctx->pc != returnAddress)
                {
                    return;
                }
            }
            // The original pump also flushes the client's queue of ordinary sound commands
            // (through the SIF RPC routines, which are host stand-ins here); without it
            // that queue fills up and the game waits for room forever.
            SET_GPR_U32(ctx, 31, returnAddress);
            ctx->pc = kPump;
            g_originalPump(rdram, ctx, runtime);
        }

        void raiseInterrupt(uint32_t cause)
        {
            for (uint32_t i = 0; i < s.info.header.irqHandlerCount; ++i)
            {
                const SnapshotIrqHandler &handler = s.info.irqHandlers[i];
                if (handler.cause == cause && mini::lookup(handler.handler) != nullptr)
                {
                    mini::callHandler(handler.handler, cause, handler.argument, handler.gp);
                }
            }
        }

        void finishPendingDraw()
        {
            uint32_t pending;
            std::memcpy(&pending, mini::ram() + kDrawPendingAddress, sizeof(pending));
            if (pending == 1u)
            {
                raiseInterrupt(kIntcGs);
            }
        }

        void onVblank()
        {
            raiseInterrupt(kIntcVblankStart);
            raiseInterrupt(kIntcVblankEnd);
            finishPendingDraw(); // covers wait loops the compiler inlined elsewhere
            ++s.result.fieldsElapsed;
        }

        void leaveWait()
        {
            s.waiting = false;
            s.frameWaitTicks += hal::clockTicks() - s.waitStartTicks;
            if (g_perfRunning)
            {
                hal::perfResume();
            }
            s.result.waitInstructions += countedInstructions() - s.waitStartInstructions;
        }

        bool insideVblankWait(uint32_t pc)
        {
            return pc - kVblankWait < kVblankWaitEnd - kVblankWait;
        }

        void vblankWait(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            if (ctx == &s.context && !s.waiting)
            {
                s.waiting = true;
                if (g_perfRunning)
                {
                    hal::perfPause();
                }
                s.waitStartTicks = hal::clockTicks();
                s.waitStartInstructions = countedInstructions();
            }
            s.originalVblankWait(rdram, ctx, runtime);
            if (ctx == &s.context && s.waiting && !insideVblankWait(ctx->pc))
            {
                leaveWait();
            }
        }

        void drawWait(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            finishPendingDraw();
            s.originalDrawWait(rdram, ctx, runtime);
        }

        void endOfFrame(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            perfCloseFrame();
            const uint64_t now = hal::clockTicks();
            if (s.framesSeen != 0u)
            {
                const uint64_t logic = (now - s.frameStartTicks) - s.frameWaitTicks;
                s.result.waitTicks += s.frameWaitTicks;
                if (logic > s.result.worstFrameTicks)
                {
                    s.result.worstFrameTicks = logic;
                }
                if (s.framesSeen == 1u || logic < s.result.bestFrameTicks)
                {
                    s.result.bestFrameTicks = logic;
                }
                ++s.result.framesRun;
            }
            if (s.framesSeen == s.framesWanted)
            {
                mini::requestStop();
                return;
            }
            ++s.framesSeen;
            s.frameStartTicks = hal::clockTicks();
            s.frameWaitTicks = 0;
            perfOpenFrame(s.framesSeen - 1u);
            finishPendingDraw();
            s.originalEndOfFrame(rdram, ctx, runtime);
        }

        uint64_t checksum(const uint8_t *data, size_t size, uint64_t hash)
        {
            for (size_t i = 0; i + 8 <= size; i += 8)
            {
                uint64_t word;
                std::memcpy(&word, data + i, sizeof(word));
                hash = (hash ^ word) * 0x100000001B3ull;
            }
            return hash;
        }
    }

    void setReplayPerfCounters(bool enabled)
    {
        g_perfEnabled = enabled;
    }

    void setReplayPerfPair(int32_t pair)
    {
        g_perfFixedPair = pair;
    }

    bool loadReplaySnapshot(const char *path, const char **error)
    {
        if (!readSnapshot(path, mini::ram(), mini::scratchpad(), &s.context, &s.info, error))
        {
            return false;
        }
        if (s.context.pc != kEndOfFrame)
        {
            *error = "snapshot was not taken at the end-of-frame routine";
            return false;
        }
        s.loaded = true;
        return true;
    }

    template <uint32_t Index>
    struct InstallHostRoutines
    {
        static void install()
        {
            mini::replace(kHostRoutines[Index].address, hostRoutine<Index>);
            InstallHostRoutines<Index + 1u>::install();
        }
    };
    template <>
    struct InstallHostRoutines<kHostRoutineCount>
    {
        static void install() {}
    };

    ReplayResult replayFrames(uint32_t frames)
    {
        s.result = {};
        if (!s.loaded || frames == 0u)
        {
            return s.result;
        }
        s.loaded = false;

        InstallHostRoutines<0u>::install();
        mini::replace(kSubmitShort[0], submitCommand<0>);
        mini::replace(kSubmitShort[1], submitCommand<0>);
        mini::replace(kSubmitShort[2], submitCommand<1>);
        mini::replace(kSubmitData[0], submitCommand<2>);
        mini::replace(kSubmitData[1], submitCommand<2>);
        mini::replace(kSubmitData[2], submitCommand<3>);
        g_originalPump = mini::lookup(kPump);
        mini::replace(kPump, pumpReplies);
        s.originalEndOfFrame = mini::lookup(kEndOfFrame);
        s.originalDrawWait = mini::lookup(kDrawWait);
        s.originalVblankWait = mini::lookup(kVblankWait);
        mini::replace(kEndOfFrame, endOfFrame);
        mini::replace(kDrawWait, drawWait);
        mini::replace(kVblankWait, vblankWait);
        mini::setVblankCallback(onVblank);
        mini::resetClock();
        mini::resetKernelCallCounts();
        mini::clearStop();

        s.framesWanted = frames;
        s.framesSeen = 0;
        s.waiting = false;
        constexpr uint32_t kMaxStepsPerFrame = 20000000u;
        constexpr uint32_t kMaxFieldsPerFrame = 120u;
        uint32_t fieldsAtFrameStart = 0;
        uint32_t stepsThisFrame = 0;
        uint32_t lastFrame = 0;
        const uint64_t startInstructions = countedInstructions();
        const uint64_t start = hal::clockTicks();
        while (!mini::stopRequested())
        {
            mini::step(&s.context);
            if (++stepsThisFrame > kMaxStepsPerFrame || s.result.fieldsElapsed - fieldsAtFrameStart > kMaxFieldsPerFrame ||
                lastFrame != s.framesSeen)
            {
                if (lastFrame == s.framesSeen)
                {
                    reportf(" STUCK frame %u pc %08x ra %08x\n  waiting %d fields %u\n",
                                static_cast<unsigned>(s.framesSeen), static_cast<unsigned>(s.context.pc),
                                static_cast<unsigned>(getRegU32(&s.context, 31)), s.waiting ? 1 : 0,
                                static_cast<unsigned>(s.result.fieldsElapsed));
                    mini::requestStop();
                }
                lastFrame = s.framesSeen;
                stepsThisFrame = 0;
                fieldsAtFrameStart = s.result.fieldsElapsed;
            }
            if (s.waiting && !insideVblankWait(s.context.pc))
            {
                leaveWait();
            }
        }
        s.result.totalTicks = hal::clockTicks() - start;
        s.result.logicInstructions = countedInstructions() - startInstructions - s.result.waitInstructions;

        uint64_t hash = checksum(mini::ram(), PS2_RAM_SIZE, 0xCBF29CE484222325ull);
        hash = checksum(reinterpret_cast<const uint8_t *>(s.context.r), sizeof(s.context.r), hash);
        s.result.ramChecksum = hash;

        reportf(" cmds %u pump %u completions %u\n", static_cast<unsigned>(g_moduleCommands),
                    static_cast<unsigned>(g_pumpCalls), static_cast<unsigned>(g_completionsRun));
        for (uint32_t i = 0; i < kHostRoutineCount; ++i)
        {
            if (g_hostRoutineHits[i] != 0u)
            {
                reportf(" host: %s %u\n", kHostRoutines[i].name, static_cast<unsigned>(g_hostRoutineHits[i]));
            }
        }
        return s.result;
    }
}
