// SPDX-License-Identifier: GPL-3.0-only
//
// Smaller guest memory access for the recompiler output. Force-include this header
// (-include runtime/lean_memory.h) when compiling generated code.
//
// PS2Recomp's READ*/WRITE* macros expand, at every access, to the special-address test,
// the call into the runtime for hardware registers, the masked RAM access and a byte loop
// for accesses that wrap at the end of RAM. Here only one compare and the plain RAM access
// stay inline; every other case goes to an out-of-line routine (lean_memory.cpp) that does
// exactly what the original macro did. Behaviour is unchanged.
#ifndef PYRRHIC_RUNTIME_LEAN_MEMORY_H
#define PYRRHIC_RUNTIME_LEAN_MEMORY_H

#include "ps2_runtime_macros.h"

uint8_t pyrSlowRead8(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr);
uint16_t pyrSlowRead16(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr);
uint32_t pyrSlowRead32(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr);
uint64_t pyrSlowRead64(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr);
__m128i pyrSlowRead128(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr);
void pyrSlowWrite8(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr, uint8_t value);
void pyrSlowWrite16(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr, uint16_t value);
void pyrSlowWrite32(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr, uint32_t value);
void pyrSlowWrite64(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr, uint64_t value);
void pyrSlowWrite128(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr, const __m128i *value);

// True for an access of `bytes` bytes that lies wholly inside guest RAM at its plain
// (kuseg) address. No such address is "special", and masking leaves it unchanged.
static inline bool pyrPlainRam(uint32_t addr, uint32_t bytes)
{
    return __builtin_expect(addr <= PS2_RAM_SIZE - bytes, 1);
}

#define PYR_LEAN_READ(name, type, slow)                                                       \
    static inline type name(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr) \
    {                                                                                         \
        if (pyrPlainRam(addr, sizeof(type)))                                                  \
        {                                                                                     \
            type value;                                                                       \
            std::memcpy(&value, rdram + addr, sizeof(value));                                 \
            return value;                                                                     \
        }                                                                                     \
        return slow(rdram, ctx, runtime, addr);                                               \
    }

#define PYR_LEAN_WRITE(name, type, slow)                                                      \
    static inline void name(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr, type value) \
    {                                                                                         \
        if (pyrPlainRam(addr, sizeof(type)))                                                  \
            std::memcpy(rdram + addr, &value, sizeof(value));                                 \
        else                                                                                  \
            slow(rdram, ctx, runtime, addr, value);                                           \
    }

PYR_LEAN_READ(pyrRead8, uint8_t, pyrSlowRead8)
PYR_LEAN_READ(pyrRead16, uint16_t, pyrSlowRead16)
PYR_LEAN_READ(pyrRead32, uint32_t, pyrSlowRead32)
PYR_LEAN_READ(pyrRead64, uint64_t, pyrSlowRead64)
PYR_LEAN_READ(pyrRead128, __m128i, pyrSlowRead128)
PYR_LEAN_WRITE(pyrWrite8, uint8_t, pyrSlowWrite8)
PYR_LEAN_WRITE(pyrWrite16, uint16_t, pyrSlowWrite16)
PYR_LEAN_WRITE(pyrWrite32, uint32_t, pyrSlowWrite32)
PYR_LEAN_WRITE(pyrWrite64, uint64_t, pyrSlowWrite64)

static inline void pyrWrite128(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr, __m128i value)
{
    if (pyrPlainRam(addr, sizeof(value)))
        std::memcpy(rdram + addr, &value, sizeof(value));
    else
        pyrSlowWrite128(rdram, ctx, runtime, addr, &value);
}

#undef PYR_LEAN_READ
#undef PYR_LEAN_WRITE

#undef READ8
#undef READ16
#undef READ32
#undef READ64
#undef READ128
#undef WRITE8
#undef WRITE16
#undef WRITE32
#undef WRITE64
#undef WRITE128

#define READ8(addr) pyrRead8(rdram, ctx, runtime, (uint32_t)(addr))
#define READ16(addr) pyrRead16(rdram, ctx, runtime, (uint32_t)(addr))
#define READ32(addr) pyrRead32(rdram, ctx, runtime, (uint32_t)(addr))
#define READ64(addr) pyrRead64(rdram, ctx, runtime, (uint32_t)(addr))
#define READ128(addr) pyrRead128(rdram, ctx, runtime, (uint32_t)(addr))
#define WRITE8(addr, val) pyrWrite8(rdram, ctx, runtime, (uint32_t)(addr), (uint8_t)(val))
#define WRITE16(addr, val) pyrWrite16(rdram, ctx, runtime, (uint32_t)(addr), (uint16_t)(val))
#define WRITE32(addr, val) pyrWrite32(rdram, ctx, runtime, (uint32_t)(addr), (uint32_t)(val))
#define WRITE64(addr, val) pyrWrite64(rdram, ctx, runtime, (uint32_t)(addr), (uint64_t)(val))
#define WRITE128(addr, val) pyrWrite128(rdram, ctx, runtime, (uint32_t)(addr), (val))

#endif // PYRRHIC_RUNTIME_LEAN_MEMORY_H
