// SPDX-License-Identifier: GPL-3.0-only
#include "bench.h"
#include "platform/3ds/icache_probe_3ds.h"
#include "runtime/report.h"

#include <3ds.h>

#include <cstdio>
#include <cstdlib>
#include <malloc.h>

u32 __ctru_linear_heap_size = 2u * 1024u * 1024u;
u32 __stacksize__ = 1024u * 1024u;

extern "C" char __start__[];
extern "C" char __bss_start__[];
extern "C" char __bss_end__[];

#ifndef PYRRHIC_BENCH_LABEL
#define PYRRHIC_BENCH_LABEL ""
#endif

namespace
{
    using pyrrhic::reportf;

    constexpr char kLabel[] = PYRRHIC_BENCH_LABEL;
    char g_reportPath[96];

    void reportMemory(const char *label)
    {
        const struct mallinfo info = mallinfo();
        reportf(" [%s] heap %.2f/%.2f lin free %.2f/%.2f\n", label, info.uordblks / 1048576.0,
                envGetHeapSize() / 1048576.0, linearSpaceFree() / 1048576.0, envGetLinearHeapSize() / 1048576.0);
        reportf(" [%s] app %.2f used %.2f free /%.2f MB\n", label, osGetMemRegionUsed(MEMREGION_APPLICATION) / 1048576.0,
                osGetMemRegionFree(MEMREGION_APPLICATION) / 1048576.0, osGetMemRegionSize(MEMREGION_APPLICATION) / 1048576.0);
    }

    uint32_t largestFreeBlock()
    {
        uint32_t low = 0u;
        uint32_t high = 128u * 1024u * 1024u;
        while (high - low > 64u * 1024u)
        {
            const uint32_t middle = low + (high - low) / 2u;
            if (void *block = std::malloc(middle))
            {
                std::free(block);
                low = middle;
            }
            else
            {
                high = middle;
            }
        }
        return low;
    }

#ifdef PYRRHIC_WITH_GAME
    const char *findSnapshot()
    {
        static const char *const kPaths[] = {"romfs:/frame.pyrsnap", "sdmc:/3ds/pyrrhic/frame.pyrsnap"};
        for (const char *path : kPaths)
        {
            if (std::FILE *file = std::fopen(path, "rb"))
            {
                std::fclose(file);
                return path;
            }
        }
        return nullptr;
    }
#endif
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    gfxInitDefault();
    PrintConsole top;
    PrintConsole bottom;
    consoleInit(GFX_TOP, &top);
    consoleInit(GFX_BOTTOM, &bottom);
    consoleSelect(&top);
    const bool haveRomfs = R_SUCCEEDED(romfsInit());
    hidScanInput();
    const bool linked = (hidKeysHeld() & KEY_L) != 0u && link3dsStdio() >= 0;
#ifdef PYRRHIC_BENCH_PERF
    const bool missesEveryFrame = (hidKeysHeld() & KEY_X) != 0u;
#else
    const bool missesEveryFrame = false;
#endif
    std::snprintf(g_reportPath, sizeof(g_reportPath), "sdmc:/pyrrhic-bench%s%s.txt", kLabel, missesEveryFrame ? "-miss" : "");
    std::FILE *log = std::fopen(g_reportPath, "w");
    pyrrhic::setReportFile(log);

    bool isNew3ds = false;
    APT_CheckNew3DS(&isNew3ds);
    reportf("Pyrrhic logic benchmark (3DS)\n");
    if (kLabel[0] != '\0')
    {
        reportf(" variant %s\n", kLabel);
    }
    if (missesEveryFrame)
    {
        reportf(" X held: cache misses on every frame\n");
    }
    reportf(" %s 3DS, built %s %s\n", isNew3ds ? "New" : "Old", __DATE__, __TIME__);
    reportf(" image %.2f MB + bss %.2f MB\n", (__bss_start__ - __start__) / 1048576.0,
            (__bss_end__ - __bss_start__) / 1048576.0);
    reportMemory("start");
    reportf(" largest free block %.2f MB\n", largestFreeBlock() / 1048576.0);

#ifdef PYRRHIC_BENCH_PERF
    pyrrhic::bench::runSynthetic(true);
    pyrrhic::platform3ds::runIcacheProbe();
#else
    pyrrhic::bench::runSynthetic(false);
#endif
    reportMemory("ram");
    reportf(" largest free block %.2f MB\n", largestFreeBlock() / 1048576.0);

    consoleSelect(&bottom);
#ifdef PYRRHIC_WITH_GAME
    pyrrhic::bench::Config config = {};
    config.snapshotPath = findSnapshot();
    config.frames = PYRRHIC_BENCH_FRAMES;
    config.knownLogicInstructions = PYRRHIC_BENCH_INSTRUCTIONS;
    config.knownChecksum = PYRRHIC_BENCH_CHECKSUM;
#ifdef PYRRHIC_BENCH_PERF
    config.perfCounters = true;
#endif
    config.perfFixedPair = missesEveryFrame ? 0 : -1;
    if (config.snapshotPath != nullptr)
    {
        pyrrhic::bench::runReplay(config);
        reportMemory("end");
    }
    else
    {
        reportf("== frame replay\n SKIPPED: no snapshot found\n");
    }
#else
    reportf("== frame replay\n not built in (no game code)\n");
#endif

    reportf("done.%s\n", linked ? " (sent to 3dslink)" : "");
    if (log != nullptr)
    {
        std::fclose(log);
        pyrrhic::setReportFile(nullptr);
    }
    std::printf("START: exit. Report also in\n%s\n", g_reportPath);

    while (aptMainLoop())
    {
        hidScanInput();
        if (hidKeysDown() & KEY_START)
        {
            break;
        }
        gfxFlushBuffers();
        gfxSwapBuffers();
        gspWaitForVBlank();
    }

    if (haveRomfs)
    {
        romfsExit();
    }
    gfxExit();
    return 0;
}
