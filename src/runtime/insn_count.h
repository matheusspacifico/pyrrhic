// SPDX-License-Identifier: GPL-3.0-only
#ifndef PYRRHIC_RUNTIME_INSN_COUNT_H
#define PYRRHIC_RUNTIME_INSN_COUNT_H

#include <cstdint>

namespace pyrrhic
{
    constexpr uint32_t kInsnCountBase = 0x00100000u;
    constexpr uint32_t kInsnCountSlots = 1u << 19;
    extern uint64_t g_insnCounts[kInsnCountSlots];

    void countedFrameBoundary();
}

#define PYR_COUNT(address) \
    (++pyrrhic::g_insnCounts[(((address) - pyrrhic::kInsnCountBase) >> 2) & (pyrrhic::kInsnCountSlots - 1u)])

#endif
