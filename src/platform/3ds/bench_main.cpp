// SPDX-License-Identifier: GPL-3.0-only
//
// 3DS build of the M2 logic benchmark. Runs once and reports on both screens (memory and
// synthetic loops on top, frame replay below) and to sdmc:/pyrrhic-bench.txt; START exits.
// Hold L while it starts to also send the report to a PC running "3dslink -s" (not the
// default: without a listener the connection attempt can block for a long time).
// The snapshot to replay is read from romfs (embedded at build time when present) or from
// sdmc:/3ds/pyrrhic/frame.pyrsnap.
#include "bench.h"
#include "runtime/report.h"

#include <3ds.h>

#include <cstdio>
#include <cstdlib>
#include <malloc.h>

// Give the application heap everything except a small linear heap: the benchmark draws
// nothing, and guest RAM alone is 32 MB.
u32 __ctru_linear_heap_size = 2u * 1024u * 1024u;
// Recompiled code nests one host frame per guest call; the default 32 KB is not enough.
u32 __stacksize__ = 1024u * 1024u;

extern "C" char __start__[];
extern "C" char __bss_start__[];
extern "C" char __bss_end__[];

namespace
{
    using pyrrhic::reportf;

    void reportMemory(const char *label)
    {
        const struct mallinfo info = mallinfo();
        reportf(" [%s] heap %.2f/%.2f lin free %.2f/%.2f\n", label, info.uordblks / 1048576.0,
                envGetHeapSize() / 1048576.0, linearSpaceFree() / 1048576.0, envGetLinearHeapSize() / 1048576.0);
        reportf(" [%s] app %.2f used %.2f free /%.2f MB\n", label, osGetMemRegionUsed(MEMREGION_APPLICATION) / 1048576.0,
                osGetMemRegionFree(MEMREGION_APPLICATION) / 1048576.0, osGetMemRegionSize(MEMREGION_APPLICATION) / 1048576.0);
    }

    // Largest single block the heap can still hand out, found by bisection.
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
    std::FILE *log = std::fopen("sdmc:/pyrrhic-bench.txt", "w");
    pyrrhic::setReportFile(log);

    bool isNew3ds = false;
    APT_CheckNew3DS(&isNew3ds);
    reportf("Pyrrhic logic benchmark (3DS)\n");
    reportf(" %s 3DS, built %s %s\n", isNew3ds ? "New" : "Old", __DATE__, __TIME__);
    reportf(" image %.2f MB + bss %.2f MB\n", (__bss_start__ - __start__) / 1048576.0,
            (__bss_end__ - __bss_start__) / 1048576.0);
    reportMemory("start");
    reportf(" largest free block %.2f MB\n", largestFreeBlock() / 1048576.0);

    pyrrhic::bench::runSynthetic();
    reportMemory("ram");
    reportf(" largest free block %.2f MB\n", largestFreeBlock() / 1048576.0);

    consoleSelect(&bottom);
#ifdef PYRRHIC_WITH_GAME
    pyrrhic::bench::Config config = {};
    config.snapshotPath = findSnapshot();
    config.frames = PYRRHIC_BENCH_FRAMES;
    config.knownLogicInstructions = PYRRHIC_BENCH_INSTRUCTIONS;
    config.knownChecksum = PYRRHIC_BENCH_CHECKSUM;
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
    std::printf("START: exit. Report also in\nsdmc:/pyrrhic-bench.txt\n");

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
