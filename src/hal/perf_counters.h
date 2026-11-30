// SPDX-License-Identifier: GPL-3.0-only
#ifndef PYRRHIC_HAL_PERF_COUNTERS_H
#define PYRRHIC_HAL_PERF_COUNTERS_H

#include <cstdint>

namespace pyrrhic::hal
{
    struct PerfSample
    {
        uint32_t cycles;
        uint32_t count0;
        uint32_t count1;
    };

    uint32_t perfPairCount();
    const char *perfEventName(uint32_t pair, uint32_t which);
    void perfStart(uint32_t pair);
    void perfPause();
    void perfResume();
    PerfSample perfStop();
}

#endif
