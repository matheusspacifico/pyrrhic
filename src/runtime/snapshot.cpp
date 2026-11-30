// SPDX-License-Identifier: GPL-3.0-only
#include "runtime/snapshot.h"

#include "ps2_runtime.h"

#include <cstdio>
#include <cstring>

namespace pyrrhic
{
    namespace
    {
        bool pageIsZero(const uint8_t *page)
        {
            static const uint8_t zero[kSnapshotPageSize] = {};
            return std::memcmp(page, zero, kSnapshotPageSize) == 0;
        }

        bool fail(std::FILE *file, const char **error, const char *reason)
        {
            if (file != nullptr)
            {
                std::fclose(file);
            }
            if (error != nullptr)
            {
                *error = reason;
            }
            return false;
        }
    }

    bool writeSnapshot(const char *path, const uint8_t *rdram, const uint8_t *scratchpad,
                       const R5900Context &context, const SnapshotIrqHandler *irqHandlers,
                       uint32_t irqHandlerCount, uint32_t frame)
    {
        std::FILE *file = std::fopen(path, "wb");
        if (file == nullptr)
        {
            return false;
        }

        SnapshotHeader header = {};
        header.magic = kSnapshotMagic;
        header.version = kSnapshotVersion;
        header.ramSize = PS2_RAM_SIZE;
        header.pageSize = kSnapshotPageSize;
        header.contextSize = sizeof(R5900Context);
        header.scratchpadSize = PS2_SCRATCHPAD_SIZE;
        header.irqHandlerCount = irqHandlerCount < kSnapshotMaxIrqHandlers ? irqHandlerCount : kSnapshotMaxIrqHandlers;
        header.frame = frame;
        for (uint32_t offset = 0; offset < PS2_RAM_SIZE; offset += kSnapshotPageSize)
        {
            if (!pageIsZero(rdram + offset))
            {
                ++header.pageCount;
            }
        }

        bool ok = std::fwrite(&header, sizeof(header), 1, file) == 1;
        ok = ok && std::fwrite(&context, sizeof(R5900Context), 1, file) == 1;
        ok = ok && std::fwrite(scratchpad, PS2_SCRATCHPAD_SIZE, 1, file) == 1;
        ok = ok && (header.irqHandlerCount == 0u ||
                    std::fwrite(irqHandlers, sizeof(SnapshotIrqHandler), header.irqHandlerCount, file) == header.irqHandlerCount);
        for (uint32_t offset = 0; ok && offset < PS2_RAM_SIZE; offset += kSnapshotPageSize)
        {
            if (!pageIsZero(rdram + offset))
            {
                const uint32_t index = offset / kSnapshotPageSize;
                ok = std::fwrite(&index, sizeof(index), 1, file) == 1 &&
                     std::fwrite(rdram + offset, kSnapshotPageSize, 1, file) == 1;
            }
        }
        return (std::fclose(file) == 0) && ok;
    }

    bool readSnapshot(const char *path, uint8_t *rdram, uint8_t *scratchpad, R5900Context *context,
                      SnapshotInfo *info, const char **error)
    {
        std::FILE *file = std::fopen(path, "rb");
        if (file == nullptr)
        {
            return fail(nullptr, error, "cannot open the snapshot file");
        }

        // One large buffer: reading 4 KB at a time took 46 s for 12 MB from the 3DS SD card.
        static char buffer[512 * 1024];
        std::setvbuf(file, buffer, _IOFBF, sizeof(buffer));

        SnapshotHeader header = {};
        if (std::fread(&header, sizeof(header), 1, file) != 1 || header.magic != kSnapshotMagic)
        {
            return fail(file, error, "not a snapshot file");
        }
        if (header.version != kSnapshotVersion || header.ramSize != PS2_RAM_SIZE ||
            header.pageSize != kSnapshotPageSize || header.scratchpadSize != PS2_SCRATCHPAD_SIZE ||
            header.irqHandlerCount > kSnapshotMaxIrqHandlers)
        {
            return fail(file, error, "snapshot version or memory layout mismatch");
        }
        if (header.contextSize != sizeof(R5900Context))
        {
            return fail(file, error, "CPU context layout differs from the build that wrote the snapshot");
        }

        SnapshotInfo local = {};
        local.header = header;
        bool ok = std::fread(context, sizeof(R5900Context), 1, file) == 1;
        ok = ok && std::fread(scratchpad, PS2_SCRATCHPAD_SIZE, 1, file) == 1;
        ok = ok && (header.irqHandlerCount == 0u ||
                    std::fread(local.irqHandlers, sizeof(SnapshotIrqHandler), header.irqHandlerCount, file) == header.irqHandlerCount);
        if (!ok)
        {
            return fail(file, error, "snapshot file is truncated");
        }

        std::memset(rdram, 0, PS2_RAM_SIZE);
        for (uint32_t i = 0; i < header.pageCount; ++i)
        {
            uint32_t index = 0;
            if (std::fread(&index, sizeof(index), 1, file) != 1 || index >= PS2_RAM_SIZE / kSnapshotPageSize ||
                std::fread(rdram + index * kSnapshotPageSize, kSnapshotPageSize, 1, file) != 1)
            {
                return fail(file, error, "snapshot file is truncated");
            }
        }
        std::fclose(file);
        if (info != nullptr)
        {
            *info = local;
        }
        return true;
    }
}
