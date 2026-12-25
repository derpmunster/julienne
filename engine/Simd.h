/*
  ==============================================================================
    Julienne - Simd.h

    Four floats at a time, on every machine Julienne runs on: SSE2 is part of
    every 64-bit PC, NEON of every Apple Silicon Mac. Only the few loops that
    run for every sample use this; compilers are left to the rest.
  ==============================================================================
*/
#pragma once

#include <cstdint>

#if defined(__SSE2__) || defined(_M_X64)
 #define JULIENNE_SSE 1
 #include <emmintrin.h>
#elif defined(__ARM_NEON) || defined(_M_ARM64)
 #define JULIENNE_NEON 1
 #include <arm_neon.h>
#endif

namespace julienne
{

struct Float4
{
   #if JULIENNE_SSE
    __m128 v;
    static Float4 load (const float* p) noexcept     { return { _mm_loadu_ps (p) }; }
    static Float4 all (float x) noexcept             { return { _mm_set1_ps (x) }; }
    void store (float* p) const noexcept             { _mm_storeu_ps (p, v); }
    Float4 operator+ (Float4 o) const noexcept       { return { _mm_add_ps (v, o.v) }; }
    Float4 operator- (Float4 o) const noexcept       { return { _mm_sub_ps (v, o.v) }; }
    Float4 operator* (Float4 o) const noexcept       { return { _mm_mul_ps (v, o.v) }; }

    float sum() const noexcept
    {
        const __m128 pairs = _mm_add_ps (v, _mm_movehl_ps (v, v));
        return _mm_cvtss_f32 (_mm_add_ss (pairs, _mm_shuffle_ps (pairs, pairs, 1)));
    }

    /** Splits left, right, left, right... into two vectors. */
    static void loadPairs (const int16_t* p, Float4& left, Float4& right) noexcept
    {
        const __m128i x = _mm_loadu_si128 ((const __m128i*) p);
        left.v  = _mm_cvtepi32_ps (_mm_srai_epi32 (_mm_slli_epi32 (x, 16), 16));
        right.v = _mm_cvtepi32_ps (_mm_srai_epi32 (x, 16));
    }
    static void loadPairs (const float* p, Float4& left, Float4& right) noexcept
    {
        const __m128 a = _mm_loadu_ps (p), b = _mm_loadu_ps (p + 4);
        left.v  = _mm_shuffle_ps (a, b, 0x88);
        right.v = _mm_shuffle_ps (a, b, 0xdd);
    }
    static Float4 load (const int16_t* p) noexcept
    {
        const __m128i x = _mm_loadl_epi64 ((const __m128i*) p);
        return { _mm_cvtepi32_ps (_mm_srai_epi32 (_mm_unpacklo_epi16 (x, x), 16)) };
    }

    static void transpose (Float4& a, Float4& b, Float4& c, Float4& d) noexcept { _MM_TRANSPOSE4_PS (a.v, b.v, c.v, d.v); }

   #elif JULIENNE_NEON
    float32x4_t v;
    static Float4 load (const float* p) noexcept     { return { vld1q_f32 (p) }; }
    static Float4 all (float x) noexcept             { return { vdupq_n_f32 (x) }; }
    void store (float* p) const noexcept             { vst1q_f32 (p, v); }
    Float4 operator+ (Float4 o) const noexcept       { return { vaddq_f32 (v, o.v) }; }
    Float4 operator- (Float4 o) const noexcept       { return { vsubq_f32 (v, o.v) }; }
    Float4 operator* (Float4 o) const noexcept       { return { vmulq_f32 (v, o.v) }; }
    float sum() const noexcept                       { return vaddvq_f32 (v); }

    static void loadPairs (const int16_t* p, Float4& left, Float4& right) noexcept
    {
        const int16x4x2_t x = vld2_s16 (p);
        left.v  = vcvtq_f32_s32 (vmovl_s16 (x.val[0]));
        right.v = vcvtq_f32_s32 (vmovl_s16 (x.val[1]));
    }
    static void loadPairs (const float* p, Float4& left, Float4& right) noexcept
    {
        const float32x4x2_t x = vld2q_f32 (p);
        left.v  = x.val[0];
        right.v = x.val[1];
    }
    static Float4 load (const int16_t* p) noexcept   { return { vcvtq_f32_s32 (vmovl_s16 (vld1_s16 (p))) }; }

    static void transpose (Float4& a, Float4& b, Float4& c, Float4& d) noexcept
    {
        const float32x4x2_t x = vtrnq_f32 (a.v, b.v), y = vtrnq_f32 (c.v, d.v);
        a.v = vcombine_f32 (vget_low_f32 (x.val[0]), vget_low_f32 (y.val[0]));
        b.v = vcombine_f32 (vget_low_f32 (x.val[1]), vget_low_f32 (y.val[1]));
        c.v = vcombine_f32 (vget_high_f32 (x.val[0]), vget_high_f32 (y.val[0]));
        d.v = vcombine_f32 (vget_high_f32 (x.val[1]), vget_high_f32 (y.val[1]));
    }

   #else
    float v[4];
    template <typename Sample>
    static Float4 load (const Sample* p) noexcept    { return { { (float) p[0], (float) p[1], (float) p[2], (float) p[3] } }; }
    static Float4 all (float x) noexcept             { return { { x, x, x, x } }; }
    void store (float* p) const noexcept             { for (int i = 0; i < 4; ++i) p[i] = v[i]; }
    Float4 operator+ (Float4 o) const noexcept       { for (int i = 0; i < 4; ++i) o.v[i] = v[i] + o.v[i]; return o; }
    Float4 operator- (Float4 o) const noexcept       { for (int i = 0; i < 4; ++i) o.v[i] = v[i] - o.v[i]; return o; }
    Float4 operator* (Float4 o) const noexcept       { for (int i = 0; i < 4; ++i) o.v[i] = v[i] * o.v[i]; return o; }
    float sum() const noexcept                       { return v[0] + v[1] + v[2] + v[3]; }

    template <typename Sample>
    static void loadPairs (const Sample* p, Float4& left, Float4& right) noexcept
    {
        for (int i = 0; i < 4; ++i)
        {
            left.v[i]  = (float) p[2 * i];
            right.v[i] = (float) p[2 * i + 1];
        }
    }
    static void transpose (Float4& a, Float4& b, Float4& c, Float4& d) noexcept
    {
        Float4* rows[4] { &a, &b, &c, &d };
        for (int i = 0; i < 4; ++i)
            for (int k = i + 1; k < 4; ++k)
            {
                const float x = rows[i]->v[k];
                rows[i]->v[k] = rows[k]->v[i];
                rows[k]->v[i] = x;
            }
    }
   #endif
};

} // namespace julienne
