// SPDX-License-Identifier: GPL-3.0-only
#ifndef PYRRHIC_RUNTIME_REPORT_H
#define PYRRHIC_RUNTIME_REPORT_H

#include <cstdio>

namespace pyrrhic
{
    void setReportFile(std::FILE *file);
    void reportf(const char *format, ...) __attribute__((format(printf, 1, 2)));
}

#endif
