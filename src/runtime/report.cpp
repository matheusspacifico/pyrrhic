// SPDX-License-Identifier: GPL-3.0-only
#include "runtime/report.h"

#include <cstdarg>

namespace pyrrhic
{
    namespace
    {
        std::FILE *g_reportFile = nullptr;
    }

    void setReportFile(std::FILE *file)
    {
        g_reportFile = file;
    }

    void reportf(const char *format, ...)
    {
        va_list args;
        va_start(args, format);
        std::vprintf(format, args);
        va_end(args);
        std::fflush(stdout);
        if (g_reportFile != nullptr)
        {
            va_start(args, format);
            std::vfprintf(g_reportFile, format, args);
            va_end(args);
            std::fflush(g_reportFile);
        }
    }
}
