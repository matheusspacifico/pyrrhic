// SPDX-License-Identifier: GPL-3.0-only
//
// Instruction counting for measurement builds. scripts/instrument-recomp.sh puts
// PYR_COUNT(address) in front of every recompiled guest instruction; this header (force-
// included) turns it into one counter increment per guest code address. Not for normal
// builds: it costs a load/add/store per instruction.
#ifndef PYRRHIC_RUNTIME_INSN_COUNT_H
#define PYRRHIC_RUNTIME_INSN_COUNT_H

#include <cstdint>

namespace pyrrhic
{
    // One counter per 4-byte guest instruction slot from kInsnCountBase upwards; addresses
    // outside the window share slots (the index is masked), which never happens for code
    // of this ELF.
    constexpr uint32_t kInsnCountBase = 0x00100000u;
    constexpr uint32_t kInsnCountSlots = 1u << 19; // 2 MB of guest code
    extern uint64_t g_insnCounts[kInsnCountSlots];

    // Called once per guest frame by the game override. Environment (read on first call):
    //   PYRRHIC_COUNT_FROM   first frame of the window (default 120)
    //   PYRRHIC_COUNT_FRAMES number of frames in the window (default 60)
    // At the end of the window the per-address counts for exactly those frames are written
    // to insn-counts.bin in the working directory (game-derived: stays in build/) and a
    // one-line total is printed.
    void countedFrameBoundary();
}

#define PYR_COUNT(address) \
    (++pyrrhic::g_insnCounts[(((address) - pyrrhic::kInsnCountBase) >> 2) & (pyrrhic::kInsnCountSlots - 1u)])

#endif // PYRRHIC_RUNTIME_INSN_COUNT_H
