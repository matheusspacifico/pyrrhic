// SPDX-License-Identifier: GPL-3.0-only
#include "hal/clock.h"

#include <chrono>

namespace pyrrhic::hal
{
    uint64_t clockTicks()
    {
        return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
    }

    uint64_t clockTicksPerSecond()
    {
        return 1000000000ull;
    }
}
