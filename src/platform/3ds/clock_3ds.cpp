// SPDX-License-Identifier: GPL-3.0-only
#include "hal/clock.h"

#include <3ds.h>

namespace pyrrhic::hal
{
    uint64_t clockTicks()
    {
        return svcGetSystemTick();
    }

    uint64_t clockTicksPerSecond()
    {
        // The system tick counts at the Old 3DS CPU clock on every model.
        return SYSCLOCK_ARM11;
    }
}
