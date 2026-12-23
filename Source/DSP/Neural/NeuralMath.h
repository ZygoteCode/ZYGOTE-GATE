#pragma once

#include "DSP/Core/Simd.h"

#include <cstring>
#include <emmintrin.h>
#include <initializer_list>

/*  Arithmetic of the network: products of a row with a matrix, and exp, log, sigmoid for four numbers at once. Everything runs in SSE2; the
    products also in AVX, with the same operations in the same order per number, so the results do not depend on the processor. */
namespace zygote::dsp::neural
{
/** out[j] += sum_i a[i] rows[i * stride + j] for j < 32. Zeros in a (closed units) cost nothing. */
inline void combine32 (const float* a, const float* rows, int stride, int count, float* out) noexcept
{
    if (simd::avxActive())
    {
        simd::combine32Avx (a, rows, stride, count, out);
        return;
    }
    __m128 s[8];
    for (int k = 0; k < 8; ++k)
        s[k] = _mm_loadu_ps (out + 4 * k);
    for (int i = 0; i < count; ++i, rows += stride)
    {
        if (a[i] == 0.0f)
            continue;
        const __m128 x = _mm_set1_ps (a[i]);
        for (int k = 0; k < 8; ++k)
            s[k] = _mm_add_ps (s[k], _mm_mul_ps (x, _mm_loadu_ps (rows + 4 * k)));
    }
    for (int k = 0; k < 8; ++k)
        _mm_storeu_ps (out + 4 * k, s[k]);
}

/** The same for j < 8. */
inline void combine8 (const float* a, const float* rows, int stride, int count, float* out) noexcept
{
    __m128 s = _mm_loadu_ps (out), t = _mm_loadu_ps (out + 4);
    for (int i = 0; i < count; ++i, rows += stride)
    {
        if (a[i] == 0.0f)
            continue;
        const __m128 x = _mm_set1_ps (a[i]);
        s = _mm_add_ps (s, _mm_mul_ps (x, _mm_loadu_ps (rows)));
        t = _mm_add_ps (t, _mm_mul_ps (x, _mm_loadu_ps (rows + 4)));
    }
    _mm_storeu_ps (out, s);
    _mm_storeu_ps (out + 4, t);
}

/** e^x (relative error about 1e-7; x limited to +-87). */
inline __m128 exp4 (__m128 x) noexcept
{
    x = _mm_min_ps (_mm_max_ps (x, _mm_set1_ps (-87.0f)), _mm_set1_ps (87.0f));
    const __m128i n = _mm_cvtps_epi32 (_mm_mul_ps (x, _mm_set1_ps (1.44269504088896341f)));
    const __m128 k = _mm_cvtepi32_ps (n);
    x = _mm_sub_ps (_mm_sub_ps (x, _mm_mul_ps (k, _mm_set1_ps (0.693359375f))), _mm_mul_ps (k, _mm_set1_ps (-2.12194440e-4f)));
    __m128 p = _mm_set1_ps (1.9875691500e-4f);
    for (float c : { 1.3981999507e-3f, 8.3334519073e-3f, 4.1665795894e-2f, 1.6666665459e-1f, 5.0000001201e-1f, 1.0f, 1.0f })
        p = _mm_add_ps (_mm_mul_ps (p, x), _mm_set1_ps (c));
    return _mm_mul_ps (p, _mm_castsi128_ps (_mm_slli_epi32 (_mm_add_epi32 (n, _mm_set1_epi32 (127)), 23)));
}

/** ln x for positive normal numbers. */
inline __m128 log4 (__m128 x) noexcept
{
    const __m128i i = _mm_castps_si128 (x);
    __m128i e = _mm_sub_epi32 (_mm_srli_epi32 (i, 23), _mm_set1_epi32 (126));
    __m128 m = _mm_castsi128_ps (_mm_or_si128 (_mm_and_si128 (i, _mm_set1_epi32 (0x007fffff)), _mm_set1_epi32 (0x3f000000))); // [0.5, 1)
    const __m128 low = _mm_cmplt_ps (m, _mm_set1_ps (0.707106781186547524f));
    m = _mm_add_ps (_mm_sub_ps (m, _mm_set1_ps (1.0f)), _mm_and_ps (m, low));
    const __m128 k = _mm_sub_ps (_mm_cvtepi32_ps (e), _mm_and_ps (_mm_set1_ps (1.0f), low));
    const __m128 z = _mm_mul_ps (m, m);
    __m128 p = _mm_set1_ps (7.0376836292e-2f);
    for (float c : { -1.1514610310e-1f, 1.1676998740e-1f, -1.2420140846e-1f, 1.4249322787e-1f, -1.6668057665e-1f, 2.0000714765e-1f, -2.4999993993e-1f, 3.3333331174e-1f })
        p = _mm_add_ps (_mm_mul_ps (p, m), _mm_set1_ps (c));
    p = _mm_mul_ps (_mm_mul_ps (p, m), z);
    p = _mm_add_ps (p, _mm_mul_ps (k, _mm_set1_ps (-2.12194440e-4f)));
    p = _mm_sub_ps (p, _mm_mul_ps (z, _mm_set1_ps (0.5f)));
    return _mm_add_ps (_mm_add_ps (m, p), _mm_mul_ps (k, _mm_set1_ps (0.693359375f)));
}

inline __m128 logistic4 (__m128 x) noexcept
{
    const __m128 one = _mm_set1_ps (1.0f);
    return _mm_div_ps (one, _mm_add_ps (one, exp4 (_mm_sub_ps (_mm_setzero_ps(), x))));
}

/** ln of the logistic function: 0 for an open gate, x for a closed one. */
inline __m128 logLogistic4 (__m128 x) noexcept
{
    return _mm_sub_ps (_mm_setzero_ps(), log4 (_mm_add_ps (_mm_set1_ps (1.0f), exp4 (_mm_sub_ps (_mm_setzero_ps(), x)))));
}

/** sin and cos (absolute error below 1e-6 for |x| < 1000). */
inline void sinCos4 (__m128 x, __m128& s, __m128& c) noexcept
{
    const __m128 sign = _mm_set1_ps (-0.0f), a = _mm_andnot_ps (sign, x);
    __m128i j = _mm_cvttps_epi32 (_mm_mul_ps (a, _mm_set1_ps (1.27323954473516f))); // quarters of pi, rounded up to even
    j = _mm_and_si128 (_mm_add_epi32 (j, _mm_set1_epi32 (1)), _mm_set1_epi32 (~1));
    const __m128 k = _mm_cvtepi32_ps (j);
    const __m128 r = _mm_sub_ps (_mm_sub_ps (_mm_sub_ps (a, _mm_mul_ps (k, _mm_set1_ps (0.78515625f))), _mm_mul_ps (k, _mm_set1_ps (2.4187564849853515625e-4f))),
                                 _mm_mul_ps (k, _mm_set1_ps (3.77489497744594108e-8f)));
    const __m128 z = _mm_mul_ps (r, r);
    __m128 p = _mm_add_ps (_mm_mul_ps (_mm_set1_ps (2.443315711809948e-5f), z), _mm_set1_ps (-1.388731625493765e-3f));
    p = _mm_add_ps (_mm_mul_ps (p, z), _mm_set1_ps (4.166664568298827e-2f));
    p = _mm_add_ps (_mm_sub_ps (_mm_mul_ps (_mm_mul_ps (p, z), z), _mm_mul_ps (z, _mm_set1_ps (0.5f))), _mm_set1_ps (1.0f)); // cos
    __m128 q = _mm_add_ps (_mm_mul_ps (_mm_set1_ps (-1.9515295891e-4f), z), _mm_set1_ps (8.3321608736e-3f));
    q = _mm_add_ps (_mm_mul_ps (q, z), _mm_set1_ps (-1.6666654611e-1f));
    q = _mm_add_ps (_mm_mul_ps (_mm_mul_ps (q, z), r), r);                                                                     // sin
    const __m128 swap = _mm_castsi128_ps (_mm_cmpeq_epi32 (_mm_and_si128 (j, _mm_set1_epi32 (2)), _mm_set1_epi32 (2)));
    const __m128 flipS = _mm_castsi128_ps (_mm_slli_epi32 (_mm_and_si128 (j, _mm_set1_epi32 (4)), 29));
    const __m128 flipC = _mm_castsi128_ps (_mm_slli_epi32 (_mm_and_si128 (_mm_add_epi32 (j, _mm_set1_epi32 (2)), _mm_set1_epi32 (4)), 29));
    s = _mm_xor_ps (_mm_or_ps (_mm_and_ps (swap, p), _mm_andnot_ps (swap, q)), _mm_xor_ps (flipS, _mm_and_ps (sign, x)));
    c = _mm_xor_ps (_mm_or_ps (_mm_and_ps (swap, q), _mm_andnot_ps (swap, p)), flipC);
}

/** Decibels of a power, with the floor of the network's front end (-150 dB). */
inline __m128 db4 (__m128 power) noexcept
{
    return _mm_mul_ps (_mm_set1_ps (4.34294481903251828f), log4 (_mm_add_ps (power, _mm_set1_ps (1.0e-15f))));
}

/** Level difference -> input of the network: 0.1 per dB near zero, never beyond 3. */
inline __m128 soft4 (__m128 d) noexcept
{
    const __m128 a = _mm_andnot_ps (_mm_set1_ps (-0.0f), d);
    return _mm_div_ps (d, _mm_add_ps (_mm_set1_ps (10.0f), _mm_div_ps (a, _mm_set1_ps (3.0f))));
}

inline float first (__m128 x) noexcept { return _mm_cvtss_f32 (x); }
inline float exp1 (float x) noexcept { return first (exp4 (_mm_set1_ps (x))); }
inline float logistic1 (float x) noexcept { return first (logistic4 (_mm_set1_ps (x))); }
inline float logLogistic1 (float x) noexcept { return first (logLogistic4 (_mm_set1_ps (x))); }
inline float db1 (float power) noexcept { return first (db4 (_mm_set1_ps (power))); }
inline float soft1 (float d) noexcept { return first (soft4 (_mm_set1_ps (d))); }

} // namespace zygote::dsp::neural
