// SPDX-License-Identifier: GPL-3.0-only
//
// Guest state snapshot: the main thread's CPU context, guest RAM (non-zero 4 KB pages
// only), the scratchpad and the registered interrupt handlers, taken at a frame boundary
// by the PC runner and replayed by the benchmark on PC and 3DS. The file is game-derived:
// it lives in generated/ or build/ and on the user's own SD card, never in the repository.
#ifndef PYRRHIC_RUNTIME_SNAPSHOT_H
#define PYRRHIC_RUNTIME_SNAPSHOT_H

#include <cstdint>

struct R5900Context;

namespace pyrrhic
{
    struct SnapshotIrqHandler
    {
        uint32_t cause;
        uint32_t handler;
        uint32_t argument;
        uint32_t gp;
    };

    constexpr uint32_t kSnapshotMagic = 0x53525950u; // "PYRS"
    constexpr uint32_t kSnapshotVersion = 1u;
    constexpr uint32_t kSnapshotPageSize = 4096u;
    constexpr uint32_t kSnapshotMaxIrqHandlers = 16u;

    struct SnapshotHeader
    {
        uint32_t magic;
        uint32_t version;
        uint32_t ramSize;
        uint32_t pageSize;
        uint32_t pageCount;      // pages stored (those with any non-zero byte)
        uint32_t contextSize;    // sizeof(R5900Context) of the writer
        uint32_t scratchpadSize;
        uint32_t irqHandlerCount;
        uint32_t frame;          // frame number at which it was taken
        uint32_t reserved[7];
    };

    struct SnapshotInfo
    {
        SnapshotHeader header;
        SnapshotIrqHandler irqHandlers[kSnapshotMaxIrqHandlers];
    };

    bool writeSnapshot(const char *path, const uint8_t *rdram, const uint8_t *scratchpad,
                       const R5900Context &context, const SnapshotIrqHandler *irqHandlers,
                       uint32_t irqHandlerCount, uint32_t frame);

    // rdram must hold PS2_RAM_SIZE bytes and scratchpad PS2_SCRATCHPAD_SIZE bytes; both are
    // overwritten completely. On failure `error` (if not null) points at a static reason.
    bool readSnapshot(const char *path, uint8_t *rdram, uint8_t *scratchpad, R5900Context *context,
                      SnapshotInfo *info, const char **error);
}

#endif // PYRRHIC_RUNTIME_SNAPSHOT_H
