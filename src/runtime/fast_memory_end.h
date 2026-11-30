// SPDX-License-Identifier: GPL-3.0-only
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

