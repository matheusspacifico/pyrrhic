// SPDX-License-Identifier: GPL-3.0-only
//
// Read-only access to the files of the user's disc. Each platform provides one
// implementation (a host directory on PC, the SD card on 3DS); code outside src/platform/
// only sees this interface.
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
        // Reads up to `length` bytes starting at `offset`; returns the number of bytes read.
        virtual size_t readAt(uint64_t offset, void *destination, size_t length) = 0;
    };

    class FileSystem
    {
    public:
        virtual ~FileSystem() = default;
        // `name` is a file name in the disc's root directory (no path, no version suffix).
        // Returns null when the file does not exist.
        virtual std::unique_ptr<File> open(const char *name) = 0;
    };

    // Implemented once per platform in src/platform/<platform>/.
    std::unique_ptr<FileSystem> createDiscFileSystem(const char *rootDirectory);
}

#endif
