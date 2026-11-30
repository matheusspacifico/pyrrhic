// SPDX-License-Identifier: GPL-3.0-only
#include "hal/perf_counters.h"

namespace pyrrhic::hal
{
    uint32_t perfPairCount() { return 0u; }
    const char *perfEventName(uint32_t, uint32_t) { return ""; }
    void perfStart(uint32_t) {}
    void perfPause() {}
    void perfResume() {}
    PerfSample perfStop() { return {}; }
}
