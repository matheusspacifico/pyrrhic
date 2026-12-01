// SPDX-License-Identifier: GPL-3.0-only
#include "bench.h"

#include "game/scus_97399_bench.h"
#include "hal/clock.h"
#include "hal/perf_counters.h"
#include "runtime/mini_runtime.h"
#include "runtime/report.h"

#include <cinttypes>
#include <cstdio>

namespace pyrrhic::bench
{
    namespace
    {
        double milliseconds(uint64_t ticks)
        {
            return 1000.0 * static_cast<double>(ticks) / static_cast<double>(hal::clockTicksPerSecond());
        }
    }

    void runReplay(const Config &config)
    {
        reportf("== frame replay\n");
        if (!mini::initialise())
        {
            reportf(" FAILED: no memory for guest RAM\n");
            return;
        }
        const char *error = "";
        const uint64_t loadStart = hal::clockTicks();
        if (!game::loadReplaySnapshot(config.snapshotPath, &error))
        {
            reportf(" FAILED: %s\n  (%s)\n", error, config.snapshotPath);
            return;
        }
        reportf(" loaded in %.0f ms\n", milliseconds(hal::clockTicks() - loadStart));

        game::setReplayPerfCounters(config.perfCounters);
        game::setReplayPerfPair(config.perfFixedPair);
        const game::ReplayResult result = game::replayFrames(config.frames);
        const mini::Counters &counters = mini::counters();
        if (result.framesRun == 0u)
        {
            reportf(" FAILED: no frame completed\n");
            return;
        }

        const uint64_t logicTicks = result.totalTicks - result.waitTicks;
        const double logicMs = milliseconds(logicTicks);
        reportf(" frames %u, guest fields %u\n", static_cast<unsigned>(result.framesRun), static_cast<unsigned>(result.fieldsElapsed));
        reportf(" logic %.2f ms/frame\n", logicMs / result.framesRun);
        reportf("  best %.2f worst %.2f\n", milliseconds(result.bestFrameTicks), milliseconds(result.worstFrameTicks));
        reportf(" wait %.2f ms/frame (excluded)\n", milliseconds(result.waitTicks) / result.framesRun);

        uint64_t instructions = result.logicInstructions;
        const char *source = "counted";
        if (instructions == 0u && config.knownLogicInstructions != 0u)
        {
            instructions = config.knownLogicInstructions;
            source = "PC count";
        }
        if (instructions != 0u)
        {
            reportf(" insns %" PRIu64 " (%s)\n", instructions, source);
            reportf("  %" PRIu64 " per frame\n", instructions / result.framesRun);
            reportf(" => %.2f M guest insn/s\n", static_cast<double>(instructions) / (logicMs / 1000.0) / 1e6);
        }
        if (result.waitInstructions != 0u)
        {
            reportf(" wait insns %" PRIu64 "/frame\n", result.waitInstructions / result.framesRun);
        }
        reportf(" calls %" PRIu64 " chk %" PRIu64 "\n", counters.calls, counters.checkpoints);
        reportf(" yields %" PRIu64 " special %" PRIu64 "/%" PRIu64 "\n", counters.yields, counters.specialReads, counters.specialWrites);
        reportf(" unmapped %" PRIu64 " missing %" PRIu64 "\n", counters.unmappedAccesses, counters.missingTargets);

        mini::KernelCallCount calls[96];
        const uint32_t count = mini::kernelCallCounts(calls, 96);
        for (uint32_t i = 0; i < count; ++i)
        {
            reportf(" kernel: %s %u\n", calls[i].name, static_cast<unsigned>(calls[i].count));
        }

        if (config.perfCounters)
        {
            reportf(" perf via %s\n", hal::perfEventName(hal::perfPairCount(), 0u));
        }
        for (uint32_t pair = 0; pair < game::kMaxPerfPairs; ++pair)
        {
            const game::ReplayPerf &perf = result.perf[pair];
            if (perf.frames == 0u)
            {
                continue;
            }
            reportf(" perf %u fr cyc %" PRIu64 "\n", static_cast<unsigned>(perf.frames), perf.cycles / perf.frames);
            reportf("  %s %" PRIu64 "\n", hal::perfEventName(pair, 0u), perf.count0 / perf.frames);
            reportf("  %s %" PRIu64 "\n", hal::perfEventName(pair, 1u), perf.count1 / perf.frames);
        }
        if (config.perfCounters && config.perfFixedPair >= 0)
        {
            reportf(" %s by frame\n", hal::perfEventName(static_cast<uint32_t>(config.perfFixedPair), 0u));
            for (uint32_t frame = 0; frame < result.framesRun && frame < game::kMaxPerfFrames; ++frame)
            {
                reportf(" %7u%s", static_cast<unsigned>(result.perfFrameCount0[frame]), frame % 5u == 4u ? "\n" : "");
            }
            if (result.framesRun % 5u != 0u)
            {
                reportf("\n");
            }
        }
        reportf(" checksum %016" PRIx64 "\n", result.ramChecksum);
        if (config.knownChecksum != 0u)
        {
            reportf(result.ramChecksum == config.knownChecksum ? "  matches the PC run\n" : "  DIFFERS from the PC run\n");
        }
    }
}
