// SPDX-License-Identifier: GPL-3.0-only
//
// printf for benchmark reports: writes to stdout and, when a log file has been set, to
// that file as well (on the 3DS the screen scrolls and stdout may be a network link).
#ifndef PYRRHIC_RUNTIME_REPORT_H
#define PYRRHIC_RUNTIME_REPORT_H

#include <cstdio>

namespace pyrrhic
{
    void setReportFile(std::FILE *file);
    void reportf(const char *format, ...) __attribute__((format(printf, 1, 2)));
}

#endif // PYRRHIC_RUNTIME_REPORT_H
