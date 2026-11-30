// SPDX-License-Identifier: GPL-3.0-only
//
// Out-of-line half of lean_memory.h: everything that is not a plain in-range RAM access.
// Each routine is the body of the PS2Recomp macro it replaces (hardware registers and other
// special addresses through the runtime; mirrors and wrapping accesses through the masked
// byte-wise helpers).
#include "ps2_runtime_macros.h"

#include "runtime/lean_memory.h"

#define PYR_SLOW_READ(name, type, load, fast)                                             \
    type name(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr)      \
    {                                                                                     \
        return PS2Runtime::isSpecialAddress(addr) ? runtime->load(rdram, ctx, addr)       \
                                                  : fast(rdram, addr);                    \
    }

#define PYR_SLOW_WRITE(name, type, store, fast)                                           \
    void name(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr, type value) \
    {                                                                                     \
        if (PS2Runtime::isSpecialAddress(addr))                                           \
            runtime->store(rdram, ctx, addr, value);                                      \
        else                                                                              \
            fast(rdram, addr, value);                                                     \
    }

PYR_SLOW_READ(pyrSlowRead8, uint8_t, Load8, Ps2FastRead8)
PYR_SLOW_READ(pyrSlowRead16, uint16_t, Load16, Ps2FastRead16)
PYR_SLOW_READ(pyrSlowRead32, uint32_t, Load32, Ps2FastRead32)
PYR_SLOW_READ(pyrSlowRead64, uint64_t, Load64, Ps2FastRead64)
PYR_SLOW_READ(pyrSlowRead128, __m128i, Load128, Ps2FastRead128)
PYR_SLOW_WRITE(pyrSlowWrite8, uint8_t, Store8, Ps2FastWrite8)
PYR_SLOW_WRITE(pyrSlowWrite16, uint16_t, Store16, Ps2FastWrite16)
PYR_SLOW_WRITE(pyrSlowWrite32, uint32_t, Store32, Ps2FastWrite32)
PYR_SLOW_WRITE(pyrSlowWrite64, uint64_t, Store64, Ps2FastWrite64)

void pyrSlowWrite128(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr, const __m128i *value)
{
    if (PS2Runtime::isSpecialAddress(addr))
        runtime->Store128(rdram, ctx, addr, *value);
    else
        Ps2FastWrite128(rdram, addr, *value);
}
