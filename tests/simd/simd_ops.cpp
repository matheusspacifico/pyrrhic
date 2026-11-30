// SPDX-License-Identifier: GPL-3.0-only
//
// Prints one checksum per intrinsic over a fixed pseudo-random input sequence. Built twice
// by scripts/test-simd.sh: once against the host's real SSE4.1 intrinsics and once (with
// -DPYRRHIC_TEST_SCALAR) against src/simd/scalar128.h; the two outputs must be identical.
#include <cstdint>
#include <cstdio>
#include <cstring>

#ifdef PYRRHIC_TEST_SCALAR
#include "scalar128.h"
#else
#include <immintrin.h>
#endif

namespace
{
    uint64_t rngState = 0x9E3779B97F4A7C15ull;

    uint64_t nextRandom()
    {
        rngState ^= rngState << 13;
        rngState ^= rngState >> 7;
        rngState ^= rngState << 17;
        return rngState;
    }

    // Values that sit on the edges of the lane types and of the float format.
    const uint32_t kEdges[] = {
        0u, 1u, 0x7Fu, 0x80u, 0xFFu, 0x7FFFu, 0x8000u, 0xFFFFu, 0x7FFFFFFFu, 0x80000000u,
        0xFFFFFFFFu, 0x3F800000u, 0xBF800000u, 0x7F800000u, 0xFF800000u, 0x7FC00000u,
        0x00800000u, 0x007FFFFFu, 0x4F000000u, 0xCF000000u, 0x4EFFFFFFu, 0xCF000001u,
        0x80000001u, 0x00010001u, 0x80808080u, 0x7F7F7F7Fu};

    __m128i randomVector(int round)
    {
        uint32_t w[4];
        for (int i = 0; i < 4; ++i)
        {
            const uint64_t r = nextRandom();
            // Every third round takes its lanes from the edge table.
            w[i] = (round % 3 == 0) ? kEdges[r % (sizeof(kEdges) / sizeof(kEdges[0]))]
                                    : static_cast<uint32_t>(r >> 16);
        }
        return _mm_loadu_si128(reinterpret_cast<const __m128i *>(w));
    }

    struct Checksum
    {
        uint64_t value = 0xCBF29CE484222325ull;

        void addBytes(const void *data, size_t size)
        {
            const uint8_t *bytes = static_cast<const uint8_t *>(data);
            for (size_t i = 0; i < size; ++i)
                value = (value ^ bytes[i]) * 0x100000001B3ull;
        }

        void add(__m128i v)
        {
            uint8_t raw[16];
            _mm_storeu_si128(reinterpret_cast<__m128i *>(raw), v);
            addBytes(raw, sizeof(raw));
        }

        // Float results: every NaN counts as the same value, because which operand's NaN
        // survives an addition depends on operand order, which the compiler may swap.
        void addFloats(__m128 v)
        {
            uint32_t w[4];
            _mm_storeu_si128(reinterpret_cast<__m128i *>(w), _mm_castps_si128(v));
            for (uint32_t &lane : w)
            {
                if ((lane & 0x7F800000u) == 0x7F800000u && (lane & 0x007FFFFFu) != 0u)
                    lane = 0x7FC00000u;
            }
            addBytes(w, sizeof(w));
        }

        void add(__m128 v) { add(_mm_castps_si128(v)); }
        void add(long long v) { addBytes(&v, sizeof(v)); }
    };

    constexpr int kRounds = 20000;
}

#define TEST_II(name, expr)                          \
    {                                                \
        Checksum sum;                                \
        for (int round = 0; round < kRounds; ++round) \
        {                                            \
            const __m128i a = randomVector(round);   \
            const __m128i b = randomVector(round);   \
            const __m128i c = randomVector(round);   \
            const __m128 fa = _mm_castsi128_ps(a);   \
            const __m128 fb = _mm_castsi128_ps(b);   \
            const __m128 fc = _mm_castsi128_ps(c);   \
            (void)a; (void)b; (void)c;               \
            (void)fa; (void)fb; (void)fc;            \
            sum.expr;                                \
        }                                            \
        std::printf("%-28s %016llx\n", name, static_cast<unsigned long long>(sum.value)); \
    }

int main()
{
    TEST_II("and_si128", add(_mm_and_si128(a, b)))
    TEST_II("or_si128", add(_mm_or_si128(a, b)))
    TEST_II("xor_si128", add(_mm_xor_si128(a, b)))
    TEST_II("andnot_si128", add(_mm_andnot_si128(a, b)))
    TEST_II("add_epi8", add(_mm_add_epi8(a, b)))
    TEST_II("add_epi16", add(_mm_add_epi16(a, b)))
    TEST_II("add_epi32", add(_mm_add_epi32(a, b)))
    TEST_II("sub_epi8", add(_mm_sub_epi8(a, b)))
    TEST_II("sub_epi16", add(_mm_sub_epi16(a, b)))
    TEST_II("sub_epi32", add(_mm_sub_epi32(a, b)))
    TEST_II("mullo_epi32", add(_mm_mullo_epi32(a, b)))
    TEST_II("madd_epi16", add(_mm_madd_epi16(a, b)))
    TEST_II("min_epi16", add(_mm_min_epi16(a, b)))
    TEST_II("max_epi16", add(_mm_max_epi16(a, b)))
    TEST_II("min_epi32", add(_mm_min_epi32(a, b)))
    TEST_II("max_epi32", add(_mm_max_epi32(a, b)))
    TEST_II("cmpeq_epi8", add(_mm_cmpeq_epi8(a, b)))
    TEST_II("cmpeq_epi16", add(_mm_cmpeq_epi16(a, b)))
    TEST_II("cmpeq_epi32", add(_mm_cmpeq_epi32(a, b)))
    TEST_II("cmpeq_epi32_same", add(_mm_cmpeq_epi32(a, _mm_blendv_epi8(a, b, c))))
    TEST_II("cmpgt_epi8", add(_mm_cmpgt_epi8(a, b)))
    TEST_II("cmpgt_epi16", add(_mm_cmpgt_epi16(a, b)))
    TEST_II("cmpgt_epi32", add(_mm_cmpgt_epi32(a, b)))
    TEST_II("abs_epi8", add(_mm_abs_epi8(a)))
    TEST_II("abs_epi16", add(_mm_abs_epi16(a)))
    TEST_II("abs_epi32", add(_mm_abs_epi32(a)))
    TEST_II("unpacklo_epi8", add(_mm_unpacklo_epi8(a, b)))
    TEST_II("unpackhi_epi8", add(_mm_unpackhi_epi8(a, b)))
    TEST_II("unpacklo_epi16", add(_mm_unpacklo_epi16(a, b)))
    TEST_II("unpackhi_epi16", add(_mm_unpackhi_epi16(a, b)))
    TEST_II("unpacklo_epi32", add(_mm_unpacklo_epi32(a, b)))
    TEST_II("unpackhi_epi32", add(_mm_unpackhi_epi32(a, b)))
    TEST_II("unpacklo_epi64", add(_mm_unpacklo_epi64(a, b)))
    TEST_II("unpackhi_epi64", add(_mm_unpackhi_epi64(a, b)))
    TEST_II("shuffle_epi8", add(_mm_shuffle_epi8(a, b)))
    TEST_II("blendv_epi8", add(_mm_blendv_epi8(a, b, c)))
    TEST_II("movemask_epi8", add(static_cast<long long>(_mm_movemask_epi8(a))))
    TEST_II("move_sd", add(_mm_castpd_si128(_mm_move_sd(_mm_castsi128_pd(a), _mm_castsi128_pd(b)))))
    TEST_II("cvtsi64_si128", add(_mm_cvtsi64_si128(_mm_cvtsi128_si64(a))))
    TEST_II("cvtsi128_si32", add(static_cast<long long>(_mm_cvtsi128_si32(a))))
    TEST_II("extract_epi64_1", add(static_cast<long long>(_mm_extract_epi64(a, 1))))
    TEST_II("extract_epi32", add(static_cast<long long>(_mm_extract_epi32(a, 0)) + _mm_extract_epi32(a, 1) * 3ll +
                                 _mm_extract_epi32(a, 2) * 5ll + _mm_extract_epi32(a, 3) * 7ll))
    TEST_II("extract_epi16", add(static_cast<long long>(_mm_extract_epi16(a, 0)) + _mm_extract_epi16(a, 3) * 3ll +
                                 _mm_extract_epi16(a, 7) * 5ll))
    TEST_II("insert_epi8", add(_mm_insert_epi8(a, _mm_cvtsi128_si32(b), 15)))
    TEST_II("set_epi32", add(_mm_set_epi32(_mm_extract_epi32(a, 0), _mm_extract_epi32(a, 1),
                                           _mm_extract_epi32(b, 2), _mm_extract_epi32(b, 3))))
    TEST_II("set1_epi32", add(_mm_set1_epi32(_mm_cvtsi128_si32(a))))
    TEST_II("set_epi64x", add(_mm_set_epi64x(_mm_cvtsi128_si64(a), _mm_cvtsi128_si64(b))))
    TEST_II("set1_epi64x", add(_mm_set1_epi64x(_mm_cvtsi128_si64(a))))
    TEST_II("set_epi16", add(_mm_set_epi16(static_cast<short>(_mm_extract_epi16(a, 0)), 2, 3, 4, 5, 6, 7,
                                           static_cast<short>(_mm_extract_epi16(a, 1)))))
    TEST_II("setr_epi8", add(_mm_setr_epi8(static_cast<char>(_mm_cvtsi128_si32(a)), 1, 2, 3, 4, 5, 6, 7, 8, 9,
                                           10, 11, 12, 13, 14, static_cast<char>(_mm_cvtsi128_si32(b)))))

    // Shift counts and shuffle selectors are immediates on x86, so they are spelled out.
#define TEST_IMM(name, intrinsic, imm) TEST_II(name " " #imm, add(intrinsic(a, imm)))
#define TEST_SHIFTS(name, intrinsic, top) \
    TEST_IMM(name, intrinsic, 0)          \
    TEST_IMM(name, intrinsic, 1)          \
    TEST_IMM(name, intrinsic, 7)          \
    TEST_IMM(name, intrinsic, top)
    TEST_SHIFTS("slli_epi16", _mm_slli_epi16, 15)
    TEST_IMM("slli_epi16", _mm_slli_epi16, 16)
    TEST_SHIFTS("srli_epi16", _mm_srli_epi16, 15)
    TEST_IMM("srli_epi16", _mm_srli_epi16, 16)
    TEST_SHIFTS("srai_epi16", _mm_srai_epi16, 15)
    TEST_IMM("srai_epi16", _mm_srai_epi16, 16)
    TEST_SHIFTS("slli_epi32", _mm_slli_epi32, 31)
    TEST_IMM("slli_epi32", _mm_slli_epi32, 32)
    TEST_SHIFTS("srai_epi32", _mm_srai_epi32, 31)
    TEST_IMM("srai_epi32", _mm_srai_epi32, 32)
    TEST_SHIFTS("slli_epi64", _mm_slli_epi64, 63)
    TEST_IMM("slli_epi64", _mm_slli_epi64, 64)
    TEST_SHIFTS("srli_epi64", _mm_srli_epi64, 63)
    TEST_IMM("srli_epi64", _mm_srli_epi64, 64)
    TEST_IMM("srli_si128", _mm_srli_si128, 0)
    TEST_IMM("srli_si128", _mm_srli_si128, 4)
    TEST_IMM("srli_si128", _mm_srli_si128, 8)
    TEST_IMM("srli_si128", _mm_srli_si128, 15)
    TEST_IMM("bsrli_si128", _mm_bsrli_si128, 8)
    TEST_IMM("shuffle_epi32", _mm_shuffle_epi32, _MM_SHUFFLE(3, 2, 1, 0))
    TEST_IMM("shuffle_epi32", _mm_shuffle_epi32, _MM_SHUFFLE(2, 3, 0, 1))
    TEST_IMM("shuffle_epi32", _mm_shuffle_epi32, _MM_SHUFFLE(0, 3, 2, 1))
    TEST_IMM("shuffle_epi32", _mm_shuffle_epi32, _MM_SHUFFLE(1, 0, 3, 2))
    TEST_IMM("shuffle_epi32", _mm_shuffle_epi32, _MM_SHUFFLE(0, 0, 0, 0))
    TEST_IMM("shufflelo_epi16", _mm_shufflelo_epi16, _MM_SHUFFLE(2, 3, 0, 1))
    TEST_IMM("shufflehi_epi16", _mm_shufflehi_epi16, _MM_SHUFFLE(2, 3, 0, 1))
    TEST_IMM("shufflelo_epi16", _mm_shufflelo_epi16, _MM_SHUFFLE(0, 1, 3, 3))
    TEST_IMM("shufflehi_epi16", _mm_shufflehi_epi16, _MM_SHUFFLE(0, 1, 3, 3))

#define TEST_SHUFFLE_PS(imm) TEST_II("shuffle_ps " #imm, add(_mm_shuffle_ps(fa, fb, imm)))
    TEST_SHUFFLE_PS(_MM_SHUFFLE(0, 0, 0, 0))
    TEST_SHUFFLE_PS(_MM_SHUFFLE(1, 1, 1, 1))
    TEST_SHUFFLE_PS(_MM_SHUFFLE(2, 2, 2, 2))
    TEST_SHUFFLE_PS(_MM_SHUFFLE(3, 3, 3, 3))
    TEST_SHUFFLE_PS(_MM_SHUFFLE(2, 0, 2, 0))
    TEST_SHUFFLE_PS(_MM_SHUFFLE(3, 2, 1, 0))
    TEST_SHUFFLE_PS(_MM_SHUFFLE(0, 1, 2, 3))

    TEST_II("add_ps", addFloats(_mm_add_ps(fa, fb)))
    TEST_II("sub_ps", addFloats(_mm_sub_ps(fa, fb)))
    TEST_II("mul_ps", addFloats(_mm_mul_ps(fa, fb)))
    TEST_II("div_ps", addFloats(_mm_div_ps(fa, fb)))
    TEST_II("max_ps", add(_mm_max_ps(fa, fb)))
    TEST_II("min_ps", add(_mm_min_ps(fa, fb)))
    TEST_II("and_ps", add(_mm_and_ps(fa, fb)))
    TEST_II("blendv_ps", add(_mm_blendv_ps(fa, fb, fc)))
    TEST_II("cvttps_epi32", add(_mm_cvttps_epi32(fa)))
    TEST_II("set_ps", add(_mm_set_ps(_mm_cvtss_f32(fa), 1.0f, -0.0f, _mm_cvtss_f32(fb))))
    TEST_II("set1_ps", add(_mm_set1_ps(_mm_cvtss_f32(fa))))
    TEST_II("load_store_ps", add(([&]() { float lanes[4]; _mm_storeu_ps(lanes, fa); return _mm_loadu_ps(lanes); })()))
    return 0;
}
