// SPDX-License-Identifier: GPL-3.0-only
#include "runtime/fast_regs.h"

#include "runtime/mini_runtime.h"

using pyrrhic::mini::ram;
using pyrrhic::mini::runtime;

uint8_t pyrColdRead8(uint32_t addr) { return pyrSlowRead8(ram(), nullptr, runtime(), addr); }
uint16_t pyrColdRead16(uint32_t addr) { return pyrSlowRead16(ram(), nullptr, runtime(), addr); }
uint32_t pyrColdRead32(uint32_t addr) { return pyrSlowRead32(ram(), nullptr, runtime(), addr); }
uint64_t pyrColdRead64(uint32_t addr) { return pyrSlowRead64(ram(), nullptr, runtime(), addr); }
void pyrColdRead128(uint32_t addr, __m128i *value) { *value = pyrSlowRead128(ram(), nullptr, runtime(), addr); }
void pyrColdWrite8(uint32_t addr, uint8_t value) { pyrSlowWrite8(ram(), nullptr, runtime(), addr, value); }
void pyrColdWrite16(uint32_t addr, uint16_t value) { pyrSlowWrite16(ram(), nullptr, runtime(), addr, value); }
void pyrColdWrite32(uint32_t addr, uint32_t value) { pyrSlowWrite32(ram(), nullptr, runtime(), addr, value); }
void pyrColdWrite64(uint32_t addr, uint64_t value) { pyrSlowWrite64(ram(), nullptr, runtime(), addr, value); }
void pyrColdWrite128(uint32_t addr, const __m128i *value) { pyrSlowWrite128(ram(), nullptr, runtime(), addr, value); }
