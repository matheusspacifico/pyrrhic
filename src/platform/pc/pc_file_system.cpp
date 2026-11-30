// SPDX-License-Identifier: GPL-3.0-only
//
// PC implementation of the disc file system: plain files in a host directory.
#include "hal/file_system.h"

#include <cstdio>
#include <string>

#include <sys/types.h>

namespace
{
    class PcFile final : public pyrrhic::hal::File
    {
    public:
        PcFile(std::FILE *file, uint64_t size) : m_file(file), m_size(size)
        {
        }

        ~PcFile() override
        {
            std::fclose(m_file);
        }

        uint64_t size() const override
        {
            return m_size;
        }

        size_t readAt(uint64_t offset, void *destination, size_t length) override
        {
            if (offset >= m_size || fseeko(m_file, static_cast<off_t>(offset), SEEK_SET) != 0)
            {
                return 0u;
            }
            return std::fread(destination, 1u, length, m_file);
        }

    private:
        std::FILE *m_file;
        uint64_t m_size;
    };

    class PcFileSystem final : public pyrrhic::hal::FileSystem
    {
    public:
        explicit PcFileSystem(const char *root) : m_root(root)
        {
            if (!m_root.empty() && m_root.back() != '/')
            {
                m_root.push_back('/');
            }
        }

        std::unique_ptr<pyrrhic::hal::File> open(const char *name) override
        {
            const std::string path = m_root + name;
            std::FILE *file = std::fopen(path.c_str(), "rb");
            if (file == nullptr)
            {
                return nullptr;
            }
            if (fseeko(file, 0, SEEK_END) != 0)
            {
                std::fclose(file);
                return nullptr;
            }
            const off_t end = ftello(file);
            if (end < 0)
            {
                std::fclose(file);
                return nullptr;
            }
            return std::make_unique<PcFile>(file, static_cast<uint64_t>(end));
        }

    private:
        std::string m_root;
    };
}

namespace pyrrhic::hal
{
    std::unique_ptr<FileSystem> createDiscFileSystem(const char *rootDirectory)
    {
        return std::make_unique<PcFileSystem>(rootDirectory);
    }
}
