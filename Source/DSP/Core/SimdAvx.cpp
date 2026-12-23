// AVX kernels (compiled with /arch:AVX; see Simd.h). This file must include only the intrinsics
// header: any inline function compiled here could otherwise be merged into code that runs on CPUs
// without AVX.
#include <immintrin.h>

namespace zygote::dsp::simd
{
namespace
{
    /** The reduction of the SSE2 kernel: (l + h) folded as (0 + 2) + (1 + 3). */
    inline float reduce (__m256 acc) noexcept
    {
        __m128 s = _mm_add_ps (_mm256_castps256_ps128 (acc), _mm256_extractf128_ps (acc, 1));
        __m128 hi = _mm_movehl_ps (s, s);
        s = _mm_add_ps (s, hi);
        hi = _mm_shuffle_ps (s, s, 1);
        s = _mm_add_ss (s, hi);
        return _mm_cvtss_f32 (s);
    }
} // namespace

float dotAvx (const float* a, const float* b, int n) noexcept
{
    __m256 acc = _mm256_setzero_ps();
    for (int i = 0; i < n; i += 8)
        acc = _mm256_add_ps (acc, _mm256_mul_ps (_mm256_loadu_ps (a + i), _mm256_loadu_ps (b + i)));
    const float r = reduce (acc);
    _mm256_zeroupper();
    return r;
}

void dotRowsAvx (const float* a, int stride, int count, const float* b, int n, float* out) noexcept
{
    __m256 acc[8];
    const int rows = count < 8 ? count : 8;
    for (int r = 0; r < rows; ++r)
        acc[r] = _mm256_setzero_ps();
    for (int i = 0; i < n; i += 8)
    {
        const __m256 x = _mm256_loadu_ps (b + i);
        for (int r = 0; r < rows; ++r)
            acc[r] = _mm256_add_ps (acc[r], _mm256_mul_ps (_mm256_loadu_ps (a + r * stride + i), x));
    }
    for (int r = 0; r < rows; ++r)
        out[r] = reduce (acc[r]);
    _mm256_zeroupper();
}

void combine32Avx (const float* a, const float* rows, int stride, int count, float* out) noexcept
{
    __m256 s0 = _mm256_loadu_ps (out), s1 = _mm256_loadu_ps (out + 8), s2 = _mm256_loadu_ps (out + 16), s3 = _mm256_loadu_ps (out + 24);
    for (int i = 0; i < count; ++i, rows += stride)
    {
        if (a[i] == 0.0f)
            continue;
        const __m256 x = _mm256_set1_ps (a[i]);
        s0 = _mm256_add_ps (s0, _mm256_mul_ps (x, _mm256_loadu_ps (rows)));
        s1 = _mm256_add_ps (s1, _mm256_mul_ps (x, _mm256_loadu_ps (rows + 8)));
        s2 = _mm256_add_ps (s2, _mm256_mul_ps (x, _mm256_loadu_ps (rows + 16)));
        s3 = _mm256_add_ps (s3, _mm256_mul_ps (x, _mm256_loadu_ps (rows + 24)));
    }
    _mm256_storeu_ps (out, s0);
    _mm256_storeu_ps (out + 8, s1);
    _mm256_storeu_ps (out + 16, s2);
    _mm256_storeu_ps (out + 24, s3);
    _mm256_zeroupper();
}

} // namespace zygote::dsp::simd
