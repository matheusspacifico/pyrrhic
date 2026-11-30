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
static inline __attribute__((always_inline)) uint32_t pyrVecLaneBits(float a, float b, uint32_t &topExponent)
{
    uint32_t bits = std::bit_cast<uint32_t>(pyrVecLane<Op>(a, b));
    const uint32_t exponent = bits & PS2_FLOAT_EXP_MASK;
    if (exponent == 0u)
    {
        bits &= PS2_FLOAT_SIGN_MASK;
    }
    topExponent |= static_cast<uint32_t>(exponent == PS2_FLOAT_EXP_MASK);
    return bits;
}

struct PyrVecBits
{
    uint32_t lane0;
    uint32_t lane1;
    uint32_t lane2;
    uint32_t lane3;
};

template <uint32_t Mask>
static inline __attribute__((always_inline)) void pyrVecStore(__m128 &dest, const PyrVecBits &r)
{
    if ((Mask & 1u) != 0u)
    {
        dest.u32[0] = r.lane0;
    }
    if ((Mask & 2u) != 0u)
    {
        dest.u32[1] = r.lane1;
    }
    if ((Mask & 4u) != 0u)
    {
        dest.u32[2] = r.lane2;
    }
    if ((Mask & 8u) != 0u)
    {
        dest.u32[3] = r.lane3;
    }
}

static inline __attribute__((always_inline)) PyrVecBits pyrVecBitsOf(const __m128 &v)
{
    return {v.u32[0], v.u32[1], v.u32[2], v.u32[3]};
}

static inline __attribute__((always_inline)) __m128 pyrVecFill(float value)
{
    __m128 r;
    r.f[0] = value;
    r.f[1] = value;
    r.f[2] = value;
    r.f[3] = value;
    return r;
}

template <Ps2VecOp Op>
__attribute__((noinline)) __m128 pyrVecOp(const __m128 &a, const __m128 &b)
{
    uint32_t top = 0;
    __m128 r;
    r.u32[0] = pyrVecLaneBits<Op>(a.f[0], b.f[0], top);
    r.u32[1] = pyrVecLaneBits<Op>(a.f[1], b.f[1], top);
    r.u32[2] = pyrVecLaneBits<Op>(a.f[2], b.f[2], top);
    r.u32[3] = pyrVecLaneBits<Op>(a.f[3], b.f[3], top);
    if (__builtin_expect(top != 0u, 0))
    {
        return ps2_vslow(a, b, Op);
    }
    return r;
}

template <Ps2VecOp Op, uint32_t Mask>
__attribute__((noinline)) void pyrVu0Op(__m128 &dest, const __m128 &a, const __m128 &b)
{
    uint32_t top = 0;
    PyrVecBits r;
    r.lane0 = pyrVecLaneBits<Op>(a.f[0], b.f[0], top);
    r.lane1 = pyrVecLaneBits<Op>(a.f[1], b.f[1], top);
    r.lane2 = pyrVecLaneBits<Op>(a.f[2], b.f[2], top);
    r.lane3 = pyrVecLaneBits<Op>(a.f[3], b.f[3], top);
    if (__builtin_expect(top != 0u, 0))
    {
        r = pyrVecBitsOf(ps2_vslow(a, b, Op));
    }
    pyrVecStore<Mask>(dest, r);
}

template <Ps2VecOp Op, uint32_t Mask, uint32_t Lane>
__attribute__((noinline)) void pyrVu0OpLane(__m128 &dest, const __m128 &a, const __m128 &x)
{
    const float b = x.f[Lane];
    uint32_t top = 0;
    PyrVecBits r;
    r.lane0 = pyrVecLaneBits<Op>(a.f[0], b, top);
    r.lane1 = pyrVecLaneBits<Op>(a.f[1], b, top);
    r.lane2 = pyrVecLaneBits<Op>(a.f[2], b, top);
    r.lane3 = pyrVecLaneBits<Op>(a.f[3], b, top);
    if (__builtin_expect(top != 0u, 0))
    {
        r = pyrVecBitsOf(ps2_vslow(a, pyrVecFill(b), Op));
    }
    pyrVecStore<Mask>(dest, r);
}

template <Ps2VecOp Op>
static inline __attribute__((always_inline)) PyrVecBits pyrVecAccumulate(const __m128 &acc, const __m128 &a, const __m128 &b)
{
    uint32_t top = 0;
    __m128 product;
    product.u32[0] = pyrVecLaneBits<Ps2VecOp::Mul>(a.f[0], b.f[0], top);
    product.u32[1] = pyrVecLaneBits<Ps2VecOp::Mul>(a.f[1], b.f[1], top);
    product.u32[2] = pyrVecLaneBits<Ps2VecOp::Mul>(a.f[2], b.f[2], top);
    product.u32[3] = pyrVecLaneBits<Ps2VecOp::Mul>(a.f[3], b.f[3], top);
    if (__builtin_expect(top != 0u, 0))
    {
        product = ps2_vslow(a, b, Ps2VecOp::Mul);
        top = 0;
    }
    PyrVecBits r;
    r.lane0 = pyrVecLaneBits<Op>(acc.f[0], product.f[0], top);
    r.lane1 = pyrVecLaneBits<Op>(acc.f[1], product.f[1], top);
    r.lane2 = pyrVecLaneBits<Op>(acc.f[2], product.f[2], top);
    r.lane3 = pyrVecLaneBits<Op>(acc.f[3], product.f[3], top);
    if (__builtin_expect(top != 0u, 0))
    {
        r = pyrVecBitsOf(ps2_vslow(acc, product, Op));
    }
    return r;
}

template <Ps2VecOp Op, uint32_t Mask>
__attribute__((noinline)) void pyrVu0Madd(__m128 &dest, const __m128 &acc, const __m128 &a, const __m128 &b)
{
    const PyrVecBits r = pyrVecAccumulate<Op>(acc, a, b);
    pyrVecStore<Mask>(dest, r);
}

template <Ps2VecOp Op, uint32_t Mask, uint32_t Lane>
__attribute__((noinline)) void pyrVu0MaddLane(__m128 &dest, const __m128 &acc, const __m128 &a, const __m128 &x)
{
    const __m128 b = pyrVecFill(x.f[Lane]);
    const PyrVecBits r = pyrVecAccumulate<Op>(acc, a, b);
    pyrVecStore<Mask>(dest, r);
}

#undef PS2_VADD
#undef PS2_VSUB
#undef PS2_VMUL
#define PS2_VADD(a, b) pyrVecOp<Ps2VecOp::Add>((__m128)(a), (__m128)(b))
#define PS2_VSUB(a, b) pyrVecOp<Ps2VecOp::Sub>((__m128)(a), (__m128)(b))
#define PS2_VMUL(a, b) pyrVecOp<Ps2VecOp::Mul>((__m128)(a), (__m128)(b))

#endif

#endif
