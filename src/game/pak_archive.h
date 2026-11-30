// SPDX-License-Identifier: GPL-3.0-only
//
// The game's data container, as used by SCUS-97399: a table of contents plus two archive
// files (one per disc layer). Platform neutral; files come from the HAL.
//
// Layout (measured on the user's own disc, see docs/M1-NOTES.md): the table is an array of
// 24-byte records - a 12-byte name (zero padded, not terminated when 12 characters long),
// the archive index, the size in bytes and the start as a 2048-byte sector number inside
// that archive - ended by a record with an empty name. A name may appear several times;
// the copies are identical, so the first one is used.
#ifndef PYRRHIC_GAME_PAK_ARCHIVE_H
#define PYRRHIC_GAME_PAK_ARCHIVE_H

#include "hal/file_system.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>

namespace pyrrhic::game
{
    class PakArchive
    {
    public:
        static constexpr int kArchiveCount = 2;
        static constexpr int kMaxOpenFiles = 6;

        bool mount(hal::FileSystem &fileSystem, int preferredArchive = -1);
        bool mounted() const
        {
            return m_fileSystem != nullptr;
        }
        size_t entryCount() const
        {
            return m_entries.size();
        }

        int open(const char *name);
        void close(int handle);
        bool isOpen(int handle) const;
        uint32_t size(int handle) const;
        uint32_t position(int handle) const;
        void seek(int handle, uint32_t position);
        uint32_t read(int handle, void *destination, uint32_t length);
        int archiveOf(int handle) const;

    private:
        struct Entry
        {
            int archive = -1;
            uint32_t size = 0;
            uint64_t offset = 0;
        };

        struct OpenFile
        {
            bool used = false;
            Entry entry;
            uint32_t position = 0;
            std::unique_ptr<hal::File> loose;
        };

        hal::File *archiveFile(int archive);

        hal::FileSystem *m_fileSystem = nullptr;
        std::unordered_map<std::string, Entry> m_entries;
        std::unique_ptr<hal::File> m_archives[kArchiveCount];
        OpenFile m_open[kMaxOpenFiles];
    };
}

#endif
