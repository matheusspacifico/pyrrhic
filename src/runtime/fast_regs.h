// SPDX-License-Identifier: GPL-3.0-only
#ifndef PYRRHIC_RUNTIME_FAST_REGS_H
#define PYRRHIC_RUNTIME_FAST_REGS_H

#include "runtime/lean_memory.h"

using PyrGuestFunction = void (*)(uint8_t *, R5900Context *, PS2Runtime *);

bool pyrDirectCallLeaves(R5900Context *ctx, PyrGuestFunction function, uint32_t target, uint32_t fallthrough);

static inline __attribute__((always_inline)) uint64_t pyrLoadGpr(const R5900Context *ctx, int reg)
{
    uint64_t value;
    std::memcpy(&value, &ctx->r[reg], sizeof(value));
    return value;
}

static inline __attribute__((always_inline)) void pyrStoreGpr(R5900Context *ctx, int reg, uint64_t value)
{
    std::memcpy(&ctx->r[reg], &value, sizeof(value));
}

static inline __attribute__((always_inline)) __m128i pyrVec(const R5900Context *ctx, int reg, uint64_t low)
{
    __m128i value = ctx->r[reg];
    std::memcpy(&value, &low, sizeof(low));
    return value;
}

#define PYR_COLD __attribute__((cold, noinline))
PYR_COLD uint8_t pyrColdRead8(uint32_t addr);
PYR_COLD uint16_t pyrColdRead16(uint32_t addr);
PYR_COLD uint32_t pyrColdRead32(uint32_t addr);
PYR_COLD uint64_t pyrColdRead64(uint32_t addr);
PYR_COLD void pyrColdRead128(uint32_t addr, __m128i *value);
PYR_COLD void pyrColdWrite8(uint32_t addr, uint8_t value);
PYR_COLD void pyrColdWrite16(uint32_t addr, uint16_t value);
PYR_COLD void pyrColdWrite32(uint32_t addr, uint32_t value);
PYR_COLD void pyrColdWrite64(uint32_t addr, uint64_t value);
PYR_COLD void pyrColdWrite128(uint32_t addr, const __m128i *value);

#define PYR_HOT_INLINE static inline __attribute__((always_inline))

#define PYR_HOT_READ(name, type, cold)                    \
    PYR_HOT_INLINE type name(const uint8_t *rdram, uint32_t addr) \
    {                                                     \
        if (pyrPlainRam(addr, sizeof(type)))              \
        {                                                 \
            type value;                                   \
            std::memcpy(&value, rdram + addr, sizeof(value)); \
            return value;                                 \
        }                                                 \
        return cold(addr);                                \
    }

#define PYR_HOT_WRITE(name, type, cold)                   \
    PYR_HOT_INLINE void name(uint8_t *rdram, uint32_t addr, type value) \
    {                                                     \
        if (pyrPlainRam(addr, sizeof(type)))              \
            std::memcpy(rdram + addr, &value, sizeof(value)); \
        else                                              \
            cold(addr, value);                            \
    }

PYR_HOT_READ(pyrHotRead8, uint8_t, pyrColdRead8)
PYR_HOT_READ(pyrHotRead16, uint16_t, pyrColdRead16)
PYR_HOT_READ(pyrHotRead32, uint32_t, pyrColdRead32)
PYR_HOT_READ(pyrHotRead64, uint64_t, pyrColdRead64)
PYR_HOT_WRITE(pyrHotWrite8, uint8_t, pyrColdWrite8)
PYR_HOT_WRITE(pyrHotWrite16, uint16_t, pyrColdWrite16)
PYR_HOT_WRITE(pyrHotWrite32, uint32_t, pyrColdWrite32)
PYR_HOT_WRITE(pyrHotWrite64, uint64_t, pyrColdWrite64)

#undef PYR_HOT_READ
#undef PYR_HOT_WRITE

PYR_HOT_INLINE __m128i pyrHotRead128(const uint8_t *rdram, uint32_t addr)
{
    __m128i value;
    if (pyrPlainRam(addr, sizeof(value)))
        std::memcpy(&value, rdram + addr, sizeof(value));
    else
        pyrColdRead128(addr, &value);
    return value;
}

PYR_HOT_INLINE void pyrHotWrite128(uint8_t *rdram, uint32_t addr, __m128i value)
{
    if (pyrPlainRam(addr, sizeof(value)))
        std::memcpy(rdram + addr, &value, sizeof(value));
    else
        pyrColdWrite128(addr, &value);
}

PYR_HOT_INLINE void pyrWrite128Gpr(uint8_t *rdram, const R5900Context *ctx, uint32_t addr, int reg, uint64_t low, bool checked)
{
    if (!checked || pyrPlainRam(addr, 16u))
    {
        uint8_t *host = rdram + (checked ? addr : (addr & PS2_RAM_MASK));
        std::memcpy(host, &low, 8);
        std::memcpy(host + 8, reinterpret_cast<const uint8_t *>(&ctx->r[reg]) + 8, 8);
    }
    else
    {
        const __m128i value = pyrVec(ctx, reg, low);
        pyrColdWrite128(addr, &value);
    }
}

PYR_HOT_INLINE uint64_t pyrRead128Gpr(const uint8_t *rdram, R5900Context *ctx, uint32_t addr, int reg, bool checked)
{
    uint64_t low;
    if (!checked || pyrPlainRam(addr, 16u))
    {
        const uint8_t *host = rdram + (checked ? addr : (addr & PS2_RAM_MASK));
        std::memcpy(&low, host, 8);
        std::memcpy(reinterpret_cast<uint8_t *>(&ctx->r[reg]) + 8, host + 8, 8);
    }
    else
    {
        pyrColdRead128(addr, &ctx->r[reg]);
        std::memcpy(&low, &ctx->r[reg], 8);
    }
    return low;
}

#define PYR_STACK_ACCESS(bits, type)                                                      \
    PYR_HOT_INLINE type pyrStackRead##bits(const uint8_t *rdram, uint32_t addr)           \
    {                                                                                     \
        type value;                                                                       \
        std::memcpy(&value, rdram + (addr & PS2_RAM_MASK), sizeof(value));                \
        return value;                                                                     \
    }                                                                                     \
    PYR_HOT_INLINE void pyrStackWrite##bits(uint8_t *rdram, uint32_t addr, type value)    \
    {                                                                                     \
        std::memcpy(rdram + (addr & PS2_RAM_MASK), &value, sizeof(value));                \
    }

PYR_STACK_ACCESS(8, uint8_t)
PYR_STACK_ACCESS(16, uint16_t)
PYR_STACK_ACCESS(32, uint32_t)
PYR_STACK_ACCESS(64, uint64_t)
PYR_STACK_ACCESS(128, __m128i)

#undef PYR_STACK_ACCESS

#define PYR_STACK_READ8(addr) pyrStackRead8(rdram, (uint32_t)(addr))
#define PYR_STACK_READ16(addr) pyrStackRead16(rdram, (uint32_t)(addr))
#define PYR_STACK_READ32(addr) pyrStackRead32(rdram, (uint32_t)(addr))
#define PYR_STACK_READ64(addr) pyrStackRead64(rdram, (uint32_t)(addr))
#define PYR_STACK_READ128(addr) pyrStackRead128(rdram, (uint32_t)(addr))
#define PYR_STACK_WRITE8(addr, val) pyrStackWrite8(rdram, (uint32_t)(addr), (uint8_t)(val))
#define PYR_STACK_WRITE16(addr, val) pyrStackWrite16(rdram, (uint32_t)(addr), (uint16_t)(val))
#define PYR_STACK_WRITE32(addr, val) pyrStackWrite32(rdram, (uint32_t)(addr), (uint32_t)(val))
#define PYR_STACK_WRITE64(addr, val) pyrStackWrite64(rdram, (uint32_t)(addr), (uint64_t)(val))
#define PYR_STACK_WRITE128(addr, val) pyrStackWrite128(rdram, (uint32_t)(addr), (val))

#define PYR_WRITE128_GPR(addr, reg, local) pyrWrite128Gpr(rdram, ctx, (uint32_t)(addr), (reg), (local), true)
#define PYR_READ128_GPR(reg, local, addr) ((local) = pyrRead128Gpr(rdram, ctx, (uint32_t)(addr), (reg), true))
#define PYR_STACK_WRITE128_GPR(addr, reg, local) pyrWrite128Gpr(rdram, ctx, (uint32_t)(addr), (reg), (local), false)
#define PYR_STACK_READ128_GPR(reg, local, addr) ((local) = pyrRead128Gpr(rdram, ctx, (uint32_t)(addr), (reg), false))

#define PYR_G_LOAD(reg) pyrLoadGpr(ctx, (reg))
#define PYR_G_STORE(reg, value) pyrStoreGpr(ctx, (reg), (value))
#define PYR_VEC(reg, local) pyrVec(ctx, (reg), (local))
#define PYR_DISCARD(...) ((void)0)
#define PYR_SET_U32(local, value) ((local) = (uint64_t)(int64_t)(int32_t)(value))
#define PYR_SET_S32(local, value) ((local) = (uint64_t)(int64_t)(int32_t)(value))
#define PYR_SET_ZE32(local, value) ((local) = (uint64_t)(uint32_t)(value))
#define PYR_SET_U64(local, value) ((local) = (uint64_t)(value))
#define PYR_SET_VEC(reg, local, value)   \
    do                                   \
    {                                    \
        ctx->r[(reg)] = (value);         \
        (local) = pyrLoadGpr(ctx, (reg)); \
    } while (0)

#define PYR_CALL_DIRECT(function, target, fallthrough)                                \
    do                                                                                \
    {                                                                                 \
        if (__builtin_expect(pyrDirectCallLeaves(ctx, function, target, fallthrough), 0)) \
            return;                                                                   \
    } while (0)

#endif
