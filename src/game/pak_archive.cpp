// SPDX-License-Identifier: GPL-3.0-only
#include "pak_archive.h"

#include <cctype>
#include <cstring>
#include <vector>

namespace pyrrhic::game
{
    namespace
    {
        constexpr char kTocName[] = "GODOFWAR.TOC";
        constexpr const char *kArchiveNames[PakArchive::kArchiveCount] = {"PART1.PAK", "PART2.PAK"};
        constexpr size_t kRecordSize = 24;
        constexpr size_t kNameSize = 12;
        constexpr uint64_t kSectorSize = 2048;

        uint32_t readU32(const uint8_t *bytes)
        {
            return static_cast<uint32_t>(bytes[0]) | (static_cast<uint32_t>(bytes[1]) << 8) |
                   (static_cast<uint32_t>(bytes[2]) << 16) | (static_cast<uint32_t>(bytes[3]) << 24);
        }

        std::string normalise(const char *name, size_t maxLength)
        {
            std::string key;
            for (size_t i = 0; i < maxLength && name[i] != '\0'; ++i)
            {
                key.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(name[i]))));
            }
            return key;
        }
    }

    bool PakArchive::mount(hal::FileSystem &fileSystem, int preferredArchive)
    {
        m_fileSystem = nullptr;
        m_entries.clear();

        std::unique_ptr<hal::File> toc = fileSystem.open(kTocName);
        if (toc == nullptr || toc->size() < kRecordSize || toc->size() > (16u << 20))
        {
            return false;
        }
        std::vector<uint8_t> bytes(static_cast<size_t>(toc->size()));
        if (toc->readAt(0, bytes.data(), bytes.size()) != bytes.size())
        {
            return false;
        }

        for (size_t at = 0; at + kRecordSize <= bytes.size(); at += kRecordSize)
        {
            const uint8_t *record = bytes.data() + at;
            if (record[0] == 0u)
            {
                break;
            }
            Entry entry;
            entry.archive = static_cast<int>(readU32(record + 12));
            entry.size = readU32(record + 16);
            entry.offset = static_cast<uint64_t>(readU32(record + 20)) * kSectorSize;
            if (entry.archive < 0 || entry.archive >= kArchiveCount)
            {
                return false;
            }
            // emplace keeps the first record of a repeated name.
            const auto inserted = m_entries.emplace(normalise(reinterpret_cast<const char *>(record), kNameSize), entry);
            if (!inserted.second && entry.archive == preferredArchive && inserted.first->second.archive != preferredArchive)
            {
                inserted.first->second = entry;
            }
        }

        m_fileSystem = &fileSystem;
        return !m_entries.empty();
    }

    hal::File *PakArchive::archiveFile(int archive)
    {
        if (archive < 0 || archive >= kArchiveCount || m_fileSystem == nullptr)
        {
            return nullptr;
        }
        if (m_archives[archive] == nullptr)
        {
            m_archives[archive] = m_fileSystem->open(kArchiveNames[archive]);
        }
        return m_archives[archive].get();
    }

    int PakArchive::open(const char *name)
    {
        if (m_fileSystem == nullptr || name == nullptr)
        {
            return -1;
        }
        int handle = -1;
        for (int i = 0; i < kMaxOpenFiles; ++i)
        {
            if (!m_open[i].used)
            {
                handle = i;
                break;
            }
        }
        if (handle < 0)
        {
            return -1;
        }

        OpenFile &file = m_open[handle];
        const std::string key = normalise(name, 64);
        const auto found = m_entries.find(key);
        if (found != m_entries.end())
        {
            if (archiveFile(found->second.archive) == nullptr)
            {
                return -1;
            }
            file.entry = found->second;
            file.loose.reset();
        }
        else
        {
            // Not in the table: a file that sits directly on the disc.
            file.loose = m_fileSystem->open(key.c_str());
            if (file.loose == nullptr || file.loose->size() > 0xFFFFFFFFull)
            {
                file.loose.reset();
                return -1;
            }
            file.entry = Entry{-1, static_cast<uint32_t>(file.loose->size()), 0};
        }
        file.position = 0;
        file.used = true;
        return handle;
    }

    void PakArchive::close(int handle)
    {
        if (isOpen(handle))
        {
            m_open[handle].used = false;
            m_open[handle].loose.reset();
        }
    }

    bool PakArchive::isOpen(int handle) const
    {
        return handle >= 0 && handle < kMaxOpenFiles && m_open[handle].used;
    }

    uint32_t PakArchive::size(int handle) const
    {
        return isOpen(handle) ? m_open[handle].entry.size : 0u;
    }

    uint32_t PakArchive::position(int handle) const
    {
        return isOpen(handle) ? m_open[handle].position : 0u;
    }

    int PakArchive::archiveOf(int handle) const
    {
        return isOpen(handle) ? m_open[handle].entry.archive : -1;
    }

    void PakArchive::seek(int handle, uint32_t position)
    {
        if (isOpen(handle))
        {
            OpenFile &file = m_open[handle];
            file.position = position < file.entry.size ? position : file.entry.size;
        }
    }

    uint32_t PakArchive::read(int handle, void *destination, uint32_t length)
    {
        if (!isOpen(handle) || destination == nullptr)
        {
            return 0u;
        }
        OpenFile &file = m_open[handle];
        const uint32_t left = file.entry.size - file.position;
        if (length > left)
        {
            length = left;
        }
        hal::File *source = file.loose != nullptr ? file.loose.get() : archiveFile(file.entry.archive);
        if (source == nullptr || length == 0u)
        {
            return 0u;
        }
        const size_t got = source->readAt(file.entry.offset + file.position, destination, length);
        file.position += static_cast<uint32_t>(got);
        return static_cast<uint32_t>(got);
    }
}
