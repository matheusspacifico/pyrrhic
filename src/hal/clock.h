// SPDX-License-Identifier: GPL-3.0-only
//
// Monotonic high-resolution clock. Implemented per platform (src/platform/<name>/).
#ifndef PYRRHIC_HAL_CLOCK_H
#define PYRRHIC_HAL_CLOCK_H

#include <cstdint>

namespace pyrrhic::hal
{
    uint64_t clockTicks();
    uint64_t clockTicksPerSecond();
}

#endif // PYRRHIC_HAL_CLOCK_H
