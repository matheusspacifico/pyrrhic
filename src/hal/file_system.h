// SPDX-License-Identifier: GPL-3.0-only
#ifndef PYRRHIC_HAL_FILE_SYSTEM_H
#define PYRRHIC_HAL_FILE_SYSTEM_H

#include <cstddef>
#include <cstdint>
#include <memory>

namespace pyrrhic::hal
{
    class File
    {
    public:
        virtual ~File() = default;
        virtual uint64_t size() const = 0;
        virtual size_t readAt(uint64_t offset, void *destination, size_t length) = 0;
    };

    class FileSystem
    {
    public:
        virtual ~FileSystem() = default;
        virtual std::unique_ptr<File> open(const char *name) = 0;
    };

    std::unique_ptr<FileSystem> createDiscFileSystem(const char *rootDirectory);
}

#endif
