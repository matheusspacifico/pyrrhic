// SPDX-License-Identifier: GPL-3.0-only
//
// Scalar stand-ins for the SSE types and intrinsics that PS2Recomp's runtime headers and
// the recompiler output use for the 128-bit EE registers and the VU0 float registers.
// For hosts without a usable SIMD unit: the 3DS's ARM11 has VFPv2 only (DECISIONS.md #13).
// Also builds on PC, where it is validated against the real SSE build.
//
// Only what PS2Recomp uses is implemented. Semantics follow the x86 instructions exactly
// (lane order, saturation, out-of-range conversions), not what is convenient for ARM.
// Everything is a plain value type with always-inline functions: no heap, no exceptions.
#ifndef PYRRHIC_SIMD_SCALAR128_H
#define PYRRHIC_SIMD_SCALAR128_H

#include <cstdint>
#include <cstring>

#define PYRRHIC_SCALAR128 1
#define PYR_SIMD_INLINE inline __attribute__((always_inline))

struct __m128;
struct __m128d;

struct alignas(16) __m128i
{
    union
    {
        uint64_t u64[2];
        int64_t i64[2];
        uint32_t u32[4];
        int32_t i32[4];
        uint16_t u16[8];
        int16_t i16[8];
        uint8_t u8[16];
        int8_t i8[16];
    };
};

struct alignas(16) __m128
{
    union
    {
        float f[4];
        uint32_t u32[4];
    };
};

// Only ever a bit container here (the runtime uses it to merge 64-bit halves).
struct alignas(16) __m128d
{
    uint64_t u64[2];
};

#define _MM_SHUFFLE(z, y, x, w) (((z) << 6) | ((y) << 4) | ((x) << 2) | (w))

// ---------------------------------------------------------------------------------------
// Construction, casts, load/store
// ---------------------------------------------------------------------------------------

PYR_SIMD_INLINE __m128i _mm_setzero_si128()
{
    __m128i r;
    r.u64[0] = 0;
    r.u64[1] = 0;
    return r;
}

PYR_SIMD_INLINE __m128i _mm_set_epi64x(long long e1, long long e0)
{
    __m128i r;
    r.i64[0] = e0;
    r.i64[1] = e1;
    return r;
}

PYR_SIMD_INLINE __m128i _mm_set1_epi64x(long long v)
{
    return _mm_set_epi64x(v, v);
}

PYR_SIMD_INLINE __m128i _mm_set_epi32(int e3, int e2, int e1, int e0)
{
    __m128i r;
    r.i32[0] = e0;
    r.i32[1] = e1;
    r.i32[2] = e2;
    r.i32[3] = e3;
    return r;
}

PYR_SIMD_INLINE __m128i _mm_set1_epi32(int v)
{
    return _mm_set_epi32(v, v, v, v);
}

PYR_SIMD_INLINE __m128i _mm_set_epi16(short e7, short e6, short e5, short e4,
                                      short e3, short e2, short e1, short e0)
{
    __m128i r;
    r.i16[0] = e0;
    r.i16[1] = e1;
    r.i16[2] = e2;
    r.i16[3] = e3;
    r.i16[4] = e4;
    r.i16[5] = e5;
    r.i16[6] = e6;
    r.i16[7] = e7;
    return r;
}

PYR_SIMD_INLINE __m128i _mm_setr_epi8(char e0, char e1, char e2, char e3, char e4, char e5,
                                      char e6, char e7, char e8, char e9, char e10, char e11,
                                      char e12, char e13, char e14, char e15)
{
    const char e[16] = {e0, e1, e2, e3, e4, e5, e6, e7, e8, e9, e10, e11, e12, e13, e14, e15};
    __m128i r;
    std::memcpy(&r, e, 16);
    return r;
}

PYR_SIMD_INLINE __m128i _mm_cvtsi64_si128(int64_t v)
{
    __m128i r;
    r.i64[0] = v;
    r.u64[1] = 0;
    return r;
}

PYR_SIMD_INLINE int64_t _mm_cvtsi128_si64(__m128i v) { return v.i64[0]; }
PYR_SIMD_INLINE int _mm_cvtsi128_si32(__m128i v) { return v.i32[0]; }
PYR_SIMD_INLINE int _mm_extract_epi32(__m128i v, int i) { return v.i32[i & 3]; }
PYR_SIMD_INLINE int64_t _mm_extract_epi64(__m128i v, int i) { return v.i64[i & 1]; }
PYR_SIMD_INLINE int _mm_extract_epi16(__m128i v, int i) { return v.u16[i & 7]; }

PYR_SIMD_INLINE __m128i _mm_insert_epi8(__m128i v, int value, int i)
{
    v.u8[i & 15] = static_cast<uint8_t>(value);
    return v;
}

PYR_SIMD_INLINE __m128 _mm_set_ps(float e3, float e2, float e1, float e0)
{
    __m128 r;
    r.f[0] = e0;
    r.f[1] = e1;
    r.f[2] = e2;
    r.f[3] = e3;
    return r;
}

PYR_SIMD_INLINE __m128 _mm_set1_ps(float v) { return _mm_set_ps(v, v, v, v); }
PYR_SIMD_INLINE float _mm_cvtss_f32(__m128 v) { return v.f[0]; }

PYR_SIMD_INLINE __m128 _mm_castsi128_ps(__m128i v)
{
    __m128 r;
    std::memcpy(&r, &v, 16);
    return r;
}

PYR_SIMD_INLINE __m128i _mm_castps_si128(__m128 v)
{
    __m128i r;
    std::memcpy(&r, &v, 16);
    return r;
}

PYR_SIMD_INLINE __m128d _mm_castsi128_pd(__m128i v)
{
    __m128d r;
    r.u64[0] = v.u64[0];
    r.u64[1] = v.u64[1];
    return r;
}

PYR_SIMD_INLINE __m128i _mm_castpd_si128(__m128d v)
{
    __m128i r;
    r.u64[0] = v.u64[0];
    r.u64[1] = v.u64[1];
    return r;
}

// Low half from b, high half from a.
PYR_SIMD_INLINE __m128d _mm_move_sd(__m128d a, __m128d b)
{
    a.u64[0] = b.u64[0];
    return a;
}

PYR_SIMD_INLINE __m128i _mm_loadu_si128(const __m128i *p)
{
    __m128i r;
    std::memcpy(&r, p, 16);
    return r;
}

PYR_SIMD_INLINE __m128i _mm_load_si128(const __m128i *p) { return _mm_loadu_si128(p); }
PYR_SIMD_INLINE void _mm_storeu_si128(__m128i *p, __m128i v) { std::memcpy(p, &v, 16); }
PYR_SIMD_INLINE void _mm_store_si128(__m128i *p, __m128i v) { std::memcpy(p, &v, 16); }

PYR_SIMD_INLINE __m128 _mm_loadu_ps(const float *p)
{
    __m128 r;
    std::memcpy(&r, p, 16);
    return r;
}

PYR_SIMD_INLINE __m128 _mm_load_ps(const float *p) { return _mm_loadu_ps(p); }
PYR_SIMD_INLINE void _mm_storeu_ps(float *p, __m128 v) { std::memcpy(p, &v, 16); }
PYR_SIMD_INLINE void _mm_store_ps(float *p, __m128 v) { std::memcpy(p, &v, 16); }

// ---------------------------------------------------------------------------------------
// Bitwise
// ---------------------------------------------------------------------------------------

PYR_SIMD_INLINE __m128i _mm_and_si128(__m128i a, __m128i b)
{
    a.u64[0] &= b.u64[0];
    a.u64[1] &= b.u64[1];
    return a;
}

PYR_SIMD_INLINE __m128i _mm_or_si128(__m128i a, __m128i b)
{
    a.u64[0] |= b.u64[0];
    a.u64[1] |= b.u64[1];
    return a;
}

PYR_SIMD_INLINE __m128i _mm_xor_si128(__m128i a, __m128i b)
{
    a.u64[0] ^= b.u64[0];
    a.u64[1] ^= b.u64[1];
    return a;
}

// (~a) & b
PYR_SIMD_INLINE __m128i _mm_andnot_si128(__m128i a, __m128i b)
{
    a.u64[0] = ~a.u64[0] & b.u64[0];
    a.u64[1] = ~a.u64[1] & b.u64[1];
    return a;
}

PYR_SIMD_INLINE __m128 _mm_and_ps(__m128 a, __m128 b)
{
    for (int i = 0; i < 4; ++i)
        a.u32[i] &= b.u32[i];
    return a;
}

// ---------------------------------------------------------------------------------------
// Integer lanes
// ---------------------------------------------------------------------------------------

#define PYR_SIMD_LANE_OP(name, field, count, expr)                \
    PYR_SIMD_INLINE __m128i name(__m128i a, __m128i b)            \
    {                                                             \
        __m128i r;                                                \
        for (int i = 0; i < (count); ++i)                         \
        {                                                         \
            const auto x = a.field[i];                            \
            const auto y = b.field[i];                            \
            r.field[i] = static_cast<decltype(x)>(expr);          \
        }                                                         \
        return r;                                                 \
    }

PYR_SIMD_LANE_OP(_mm_add_epi8, u8, 16, x + y)
PYR_SIMD_LANE_OP(_mm_add_epi16, u16, 8, x + y)
PYR_SIMD_LANE_OP(_mm_add_epi32, u32, 4, x + y)
PYR_SIMD_LANE_OP(_mm_sub_epi8, u8, 16, x - y)
PYR_SIMD_LANE_OP(_mm_sub_epi16, u16, 8, x - y)
PYR_SIMD_LANE_OP(_mm_sub_epi32, u32, 4, x - y)
PYR_SIMD_LANE_OP(_mm_mullo_epi32, u32, 4, x * y)
PYR_SIMD_LANE_OP(_mm_min_epi16, i16, 8, x < y ? x : y)
PYR_SIMD_LANE_OP(_mm_max_epi16, i16, 8, x > y ? x : y)
PYR_SIMD_LANE_OP(_mm_min_epi32, i32, 4, x < y ? x : y)
PYR_SIMD_LANE_OP(_mm_max_epi32, i32, 4, x > y ? x : y)
PYR_SIMD_LANE_OP(_mm_cmpeq_epi8, i8, 16, x == y ? -1 : 0)
PYR_SIMD_LANE_OP(_mm_cmpeq_epi16, i16, 8, x == y ? -1 : 0)
PYR_SIMD_LANE_OP(_mm_cmpeq_epi32, i32, 4, x == y ? -1 : 0)
PYR_SIMD_LANE_OP(_mm_cmpgt_epi8, i8, 16, x > y ? -1 : 0)
PYR_SIMD_LANE_OP(_mm_cmpgt_epi16, i16, 8, x > y ? -1 : 0)
PYR_SIMD_LANE_OP(_mm_cmpgt_epi32, i32, 4, x > y ? -1 : 0)

#undef PYR_SIMD_LANE_OP

// abs of the most negative value stays the most negative value, as on x86.
PYR_SIMD_INLINE __m128i _mm_abs_epi8(__m128i a)
{
    for (int i = 0; i < 16; ++i)
        a.u8[i] = a.i8[i] < 0 ? static_cast<uint8_t>(0u - a.u8[i]) : a.u8[i];
    return a;
}

PYR_SIMD_INLINE __m128i _mm_abs_epi16(__m128i a)
{
    for (int i = 0; i < 8; ++i)
        a.u16[i] = a.i16[i] < 0 ? static_cast<uint16_t>(0u - a.u16[i]) : a.u16[i];
    return a;
}

PYR_SIMD_INLINE __m128i _mm_abs_epi32(__m128i a)
{
    for (int i = 0; i < 4; ++i)
        a.u32[i] = a.i32[i] < 0 ? 0u - a.u32[i] : a.u32[i];
    return a;
}

// Signed 16-bit products of adjacent lanes, summed in pairs into 32-bit lanes.
PYR_SIMD_INLINE __m128i _mm_madd_epi16(__m128i a, __m128i b)
{
    __m128i r;
    for (int i = 0; i < 4; ++i)
    {
        const uint32_t lo = static_cast<uint32_t>(static_cast<int32_t>(a.i16[i * 2]) * b.i16[i * 2]);
        const uint32_t hi = static_cast<uint32_t>(static_cast<int32_t>(a.i16[i * 2 + 1]) * b.i16[i * 2 + 1]);
        r.u32[i] = lo + hi;
    }
    return r;
}

// Shifts by an immediate. A logical count of the lane width or more gives 0; an arithmetic
// one fills with the sign.
PYR_SIMD_INLINE __m128i _mm_slli_epi16(__m128i a, int n)
{
    for (int i = 0; i < 8; ++i)
        a.u16[i] = static_cast<unsigned>(n) > 15u ? 0 : static_cast<uint16_t>(a.u16[i] << n);
    return a;
}

PYR_SIMD_INLINE __m128i _mm_srli_epi16(__m128i a, int n)
{
    for (int i = 0; i < 8; ++i)
        a.u16[i] = static_cast<unsigned>(n) > 15u ? 0 : static_cast<uint16_t>(a.u16[i] >> n);
    return a;
}

PYR_SIMD_INLINE __m128i _mm_srai_epi16(__m128i a, int n)
{
    const int s = static_cast<unsigned>(n) > 15u ? 15 : n;
    for (int i = 0; i < 8; ++i)
        a.i16[i] = static_cast<int16_t>(a.i16[i] >> s);
    return a;
}

PYR_SIMD_INLINE __m128i _mm_slli_epi32(__m128i a, int n)
{
    for (int i = 0; i < 4; ++i)
        a.u32[i] = static_cast<unsigned>(n) > 31u ? 0u : a.u32[i] << n;
    return a;
}

PYR_SIMD_INLINE __m128i _mm_srai_epi32(__m128i a, int n)
{
    const int s = static_cast<unsigned>(n) > 31u ? 31 : n;
    for (int i = 0; i < 4; ++i)
        a.i32[i] = a.i32[i] >> s;
    return a;
}

PYR_SIMD_INLINE __m128i _mm_slli_epi64(__m128i a, int n)
{
    for (int i = 0; i < 2; ++i)
        a.u64[i] = static_cast<unsigned>(n) > 63u ? 0ull : a.u64[i] << n;
    return a;
}

PYR_SIMD_INLINE __m128i _mm_srli_epi64(__m128i a, int n)
{
    for (int i = 0; i < 2; ++i)
        a.u64[i] = static_cast<unsigned>(n) > 63u ? 0ull : a.u64[i] >> n;
    return a;
}

// Whole-register shift right by n bytes.
PYR_SIMD_INLINE __m128i _mm_srli_si128(__m128i a, int n)
{
    __m128i r = _mm_setzero_si128();
    for (int i = 0; i + n < 16; ++i)
        r.u8[i] = a.u8[i + n];
    return r;
}

PYR_SIMD_INLINE __m128i _mm_bsrli_si128(__m128i a, int n) { return _mm_srli_si128(a, n); }

// ---------------------------------------------------------------------------------------
// Lane rearrangement
// ---------------------------------------------------------------------------------------

PYR_SIMD_INLINE __m128i _mm_shuffle_epi32(__m128i a, int imm)
{
    __m128i r;
    r.u32[0] = a.u32[imm & 3];
    r.u32[1] = a.u32[(imm >> 2) & 3];
    r.u32[2] = a.u32[(imm >> 4) & 3];
    r.u32[3] = a.u32[(imm >> 6) & 3];
    return r;
}

PYR_SIMD_INLINE __m128i _mm_shufflelo_epi16(__m128i a, int imm)
{
    __m128i r = a;
    for (int i = 0; i < 4; ++i)
        r.u16[i] = a.u16[(imm >> (i * 2)) & 3];
    return r;
}

PYR_SIMD_INLINE __m128i _mm_shufflehi_epi16(__m128i a, int imm)
{
    __m128i r = a;
    for (int i = 0; i < 4; ++i)
        r.u16[4 + i] = a.u16[4 + ((imm >> (i * 2)) & 3)];
    return r;
}

// A selector byte with its top bit set gives 0, otherwise its low four bits pick a byte.
PYR_SIMD_INLINE __m128i _mm_shuffle_epi8(__m128i a, __m128i sel)
{
    __m128i r;
    for (int i = 0; i < 16; ++i)
        r.u8[i] = (sel.u8[i] & 0x80u) ? 0 : a.u8[sel.u8[i] & 15u];
    return r;
}

#define PYR_SIMD_UNPACK(name, field, half, first)      \
    PYR_SIMD_INLINE __m128i name(__m128i a, __m128i b) \
    {                                                  \
        __m128i r;                                     \
        for (int i = 0; i < (half); ++i)               \
        {                                              \
            r.field[i * 2] = a.field[(first) + i];     \
            r.field[i * 2 + 1] = b.field[(first) + i]; \
        }                                              \
        return r;                                      \
    }

PYR_SIMD_UNPACK(_mm_unpacklo_epi8, u8, 8, 0)
PYR_SIMD_UNPACK(_mm_unpackhi_epi8, u8, 8, 8)
PYR_SIMD_UNPACK(_mm_unpacklo_epi16, u16, 4, 0)
PYR_SIMD_UNPACK(_mm_unpackhi_epi16, u16, 4, 4)
PYR_SIMD_UNPACK(_mm_unpacklo_epi32, u32, 2, 0)
PYR_SIMD_UNPACK(_mm_unpackhi_epi32, u32, 2, 2)
PYR_SIMD_UNPACK(_mm_unpacklo_epi64, u64, 1, 0)
PYR_SIMD_UNPACK(_mm_unpackhi_epi64, u64, 1, 1)

#undef PYR_SIMD_UNPACK

// Per byte: b where the mask byte's top bit is set, else a.
PYR_SIMD_INLINE __m128i _mm_blendv_epi8(__m128i a, __m128i b, __m128i mask)
{
    for (int i = 0; i < 16; ++i)
        a.u8[i] = (mask.u8[i] & 0x80u) ? b.u8[i] : a.u8[i];
    return a;
}

PYR_SIMD_INLINE int _mm_movemask_epi8(__m128i a)
{
    int r = 0;
    for (int i = 0; i < 16; ++i)
        r |= (a.u8[i] >> 7) << i;
    return r;
}

// ---------------------------------------------------------------------------------------
// Float lanes
// ---------------------------------------------------------------------------------------

PYR_SIMD_INLINE __m128 _mm_add_ps(__m128 a, __m128 b)
{
    for (int i = 0; i < 4; ++i)
        a.f[i] = a.f[i] + b.f[i];
    return a;
}

PYR_SIMD_INLINE __m128 _mm_sub_ps(__m128 a, __m128 b)
{
    for (int i = 0; i < 4; ++i)
        a.f[i] = a.f[i] - b.f[i];
    return a;
}

PYR_SIMD_INLINE __m128 _mm_mul_ps(__m128 a, __m128 b)
{
    for (int i = 0; i < 4; ++i)
        a.f[i] = a.f[i] * b.f[i];
    return a;
}

PYR_SIMD_INLINE __m128 _mm_div_ps(__m128 a, __m128 b)
{
    for (int i = 0; i < 4; ++i)
        a.f[i] = a.f[i] / b.f[i];
    return a;
}

// As on x86: the second operand is returned when the comparison is false, including when
// either operand is a NaN.
PYR_SIMD_INLINE __m128 _mm_max_ps(__m128 a, __m128 b)
{
    for (int i = 0; i < 4; ++i)
        a.u32[i] = a.f[i] > b.f[i] ? a.u32[i] : b.u32[i];
    return a;
}

PYR_SIMD_INLINE __m128 _mm_min_ps(__m128 a, __m128 b)
{
    for (int i = 0; i < 4; ++i)
        a.u32[i] = a.f[i] < b.f[i] ? a.u32[i] : b.u32[i];
    return a;
}

// Truncating conversion; anything that does not fit (and NaN) gives 0x80000000, as on x86.
PYR_SIMD_INLINE __m128i _mm_cvttps_epi32(__m128 a)
{
    __m128i r;
    for (int i = 0; i < 4; ++i)
    {
        const float f = a.f[i];
        r.i32[i] = (f >= -2147483648.0f && f < 2147483648.0f) ? static_cast<int32_t>(f) : INT32_MIN;
    }
    return r;
}

// Lanes 0-1 from a, lanes 2-3 from b.
PYR_SIMD_INLINE __m128 _mm_shuffle_ps(__m128 a, __m128 b, int imm)
{
    __m128 r;
    r.u32[0] = a.u32[imm & 3];
    r.u32[1] = a.u32[(imm >> 2) & 3];
    r.u32[2] = b.u32[(imm >> 4) & 3];
    r.u32[3] = b.u32[(imm >> 6) & 3];
    return r;
}

// Per lane: b where the mask lane's sign bit is set, else a.
PYR_SIMD_INLINE __m128 _mm_blendv_ps(__m128 a, __m128 b, __m128 mask)
{
    for (int i = 0; i < 4; ++i)
        a.u32[i] = (mask.u32[i] & 0x80000000u) ? b.u32[i] : a.u32[i];
    return a;
}

#endif // PYRRHIC_SIMD_SCALAR128_H
