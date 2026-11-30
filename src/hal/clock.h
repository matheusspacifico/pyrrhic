// SPDX-License-Identifier: GPL-3.0-only
#ifndef PYRRHIC_HAL_CLOCK_H
#define PYRRHIC_HAL_CLOCK_H

#include <cstdint>

namespace pyrrhic::hal
{
    uint64_t clockTicks();
    uint64_t clockTicksPerSecond();
}

#endif
