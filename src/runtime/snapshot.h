// SPDX-License-Identifier: GPL-3.0-only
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

    constexpr uint32_t kSnapshotMagic = 0x53525950u;
    constexpr uint32_t kSnapshotVersion = 1u;
    constexpr uint32_t kSnapshotPageSize = 4096u;
    constexpr uint32_t kSnapshotMaxIrqHandlers = 16u;

    struct SnapshotHeader
    {
        uint32_t magic;
        uint32_t version;
        uint32_t ramSize;
        uint32_t pageSize;
        uint32_t pageCount;
        uint32_t contextSize;
        uint32_t scratchpadSize;
        uint32_t irqHandlerCount;
        uint32_t frame;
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

    bool readSnapshot(const char *path, uint8_t *rdram, uint8_t *scratchpad, R5900Context *context,
                      SnapshotInfo *info, const char **error);
}

#endif
