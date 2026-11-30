// SPDX-License-Identifier: GPL-3.0-only
#ifndef PYRRHIC_RUNTIME_LEAN_VECTOR_H
#define PYRRHIC_RUNTIME_LEAN_VECTOR_H

#include "ps2_runtime_macros.h"

#ifdef PYRRHIC_SCALAR128

template <Ps2VecOp Op>
static inline __attribute__((always_inline)) float pyrVecLane(float a, float b)
{
    if (Op == Ps2VecOp::Add)
    {
        return a + b;
    }
    if (Op == Ps2VecOp::Sub)
    {
        return a - b;
    }
    return a * b;
}

template <Ps2VecOp Op>
__attribute__((noinline)) __m128 pyrVecOp(const __m128 &a, const __m128 &b)
{
    __m128 r;
    uint32_t topExponent = 0;
    for (int i = 0; i < 4; ++i)
    {
        uint32_t bits = std::bit_cast<uint32_t>(pyrVecLane<Op>(a.f[i], b.f[i]));
        const uint32_t exponent = bits & PS2_FLOAT_EXP_MASK;
        if (exponent == 0u)
        {
            bits &= PS2_FLOAT_SIGN_MASK;
        }
        topExponent |= static_cast<uint32_t>(exponent == PS2_FLOAT_EXP_MASK);
        r.u32[i] = bits;
    }
    if (__builtin_expect(topExponent != 0u, 0))
    {
        return ps2_vslow(a, b, Op);
    }
    return r;
}

#undef PS2_VADD
#undef PS2_VSUB
#undef PS2_VMUL
#define PS2_VADD(a, b) pyrVecOp<Ps2VecOp::Add>((__m128)(a), (__m128)(b))
#define PS2_VSUB(a, b) pyrVecOp<Ps2VecOp::Sub>((__m128)(a), (__m128)(b))
#define PS2_VMUL(a, b) pyrVecOp<Ps2VecOp::Mul>((__m128)(a), (__m128)(b))

#endif

#endif
