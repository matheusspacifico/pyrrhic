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
#define READ8(addr) pyrHotRead8(rdram, (uint32_t)(addr))
#define READ16(addr) pyrHotRead16(rdram, (uint32_t)(addr))
#define READ32(addr) pyrHotRead32(rdram, (uint32_t)(addr))
#define READ64(addr) pyrHotRead64(rdram, (uint32_t)(addr))
#define READ128(addr) pyrHotRead128(rdram, (uint32_t)(addr))
#define WRITE8(addr, val) pyrHotWrite8(rdram, (uint32_t)(addr), (uint8_t)(val))
#define WRITE16(addr, val) pyrHotWrite16(rdram, (uint32_t)(addr), (uint16_t)(val))
#define WRITE32(addr, val) pyrHotWrite32(rdram, (uint32_t)(addr), (uint32_t)(val))
#define WRITE64(addr, val) pyrHotWrite64(rdram, (uint32_t)(addr), (uint64_t)(val))
#define WRITE128(addr, val) pyrHotWrite128(rdram, (uint32_t)(addr), (val))
