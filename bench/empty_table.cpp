// SPDX-License-Identifier: GPL-3.0-only
//
// Stand-in for the recompiler's function table when the benchmark is built without game
// code (synthetic workloads only).
#include "ps2_runtime.h"

extern const uint32_t g_ps2RecompiledFunctionTableBase = 0x00100000u;
extern const uint32_t g_ps2RecompiledFunctionTableEnd = 0x00100040u;
extern const uint32_t g_ps2RecompiledFunctionTableSlotCount = 16u;
PS2Runtime::RecompiledFunction g_ps2RecompiledFunctionTable[16u] = {};
