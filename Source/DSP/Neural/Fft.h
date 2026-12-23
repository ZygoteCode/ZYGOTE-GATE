#pragma once

#include "DSP/Core/MathUtils.h"

#include <cstddef>
#include <emmintrin.h>
#include <vector>

namespace zygote::dsp
{
/** Real FFT of a power of two (64 to 16384), single precision, SSE2: a complex Stockham transform of half the size, radix 4 with one
    radix-2 pass where needed, no bit reversal. Real and imaginary parts live in separate arrays of size / 2 + 1 numbers. forward() is not
    scaled; inverse() divides by the size, so that inverse (forward (x)) = x. Nothing is allocated after prepare(). */
class RealFft
{
public:
    void prepare (int size)
    {
        n = size;
        h = size / 2;
        passes.clear();
        twiddles.clear();
        for (int m = h, s = 1; m > 1;)
        {
            Pass p { m, s, m % 4 == 0 ? 4 : 2, twiddles.size() };
            const int q = m / p.radix;
            twiddles.resize (twiddles.size() + (std::size_t) (6 * pad (q)), 0.0f);
            for (int k = 0; k < q; ++k)
                for (int j = 1; j < p.radix; ++j)
                {
                    const double a = -2.0 * kPi * j * k / m;
                    twiddles[p.at + (std::size_t) ((2 * j - 2) * pad (q) + k)] = (float) std::cos (a);
                    twiddles[p.at + (std::size_t) ((2 * j - 1) * pad (q) + k)] = (float) std::sin (a);
                }
            passes.push_back (p);
            m = q;
            s *= p.radix;
        }
        for (auto* v : { &ar, &ai, &br, &bi })
            v->assign ((std::size_t) (h + 8), 0.0f);
        wr.resize ((std::size_t) (h / 2 + 1));
        wi.resize ((std::size_t) (h / 2 + 1));
        for (int k = 0; k <= h / 2; ++k)
        {
            wr[(std::size_t) k] = (float) std::cos (2.0 * kPi * k / n);
            wi[(std::size_t) k] = (float) -std::sin (2.0 * kPi * k / n);
        }
    }

    [[nodiscard]] int size() const noexcept { return n; }

    void forward (const float* x, float* re, float* im) noexcept
    {
        for (int i = 0; i < h; i += 4)
        {
            const __m128 a = _mm_loadu_ps (x + 2 * i), b = _mm_loadu_ps (x + 2 * i + 4);
            _mm_storeu_ps (ar.data() + i, _mm_shuffle_ps (a, b, _MM_SHUFFLE (2, 0, 2, 0)));
            _mm_storeu_ps (ai.data() + i, _mm_shuffle_ps (a, b, _MM_SHUFFLE (3, 1, 3, 1)));
        }
        const auto z = transform();
        const float *zr = z.first, *zi = z.second;
        re[0] = zr[0] + zi[0];
        im[0] = 0.0f;
        re[h] = zr[0] - zi[0];
        im[h] = 0.0f;
        for (int k = 1; k <= h / 2; ++k)
        {
            const int j = h - k;
            const float er = 0.5f * (zr[k] + zr[j]), ei = 0.5f * (zi[k] - zi[j]);
            const float dr = 0.5f * (zi[k] + zi[j]), di = -0.5f * (zr[k] - zr[j]);
            const float tr = wr[(std::size_t) k] * dr - wi[(std::size_t) k] * di, ti = wr[(std::size_t) k] * di + wi[(std::size_t) k] * dr;
            re[k] = er + tr;
            im[k] = ei + ti;
            re[j] = er - tr;
            im[j] = ti - ei;
        }
    }

    void inverse (const float* re, const float* im, float* x) noexcept
    {
        // the inverse complex transform is the forward one with real and imaginary part exchanged
        const float g = 1.0f / (float) h;
        ai[0] = 0.5f * (re[0] + re[h]) * g;
        ar[0] = 0.5f * (re[0] - re[h]) * g;
        for (int k = 1; k <= h / 2; ++k)
        {
            const int j = h - k;
            const float er = 0.5f * (re[k] + re[j]), ei = 0.5f * (im[k] - im[j]);
            const float dr = 0.5f * (re[k] - re[j]), di = 0.5f * (im[k] + im[j]);
            const float tr = wr[(std::size_t) k] * dr + wi[(std::size_t) k] * di, ti = wr[(std::size_t) k] * di - wi[(std::size_t) k] * dr;
            ai[(std::size_t) k] = (er - ti) * g;
            ar[(std::size_t) k] = (ei + tr) * g;
            ai[(std::size_t) j] = (er + ti) * g;
            ar[(std::size_t) j] = (tr - ei) * g;
        }
        const auto z = transform();
        const float *zi = z.first, *zr = z.second;
        for (int i = 0; i < h; i += 4)
        {
            const __m128 a = _mm_loadu_ps (zr + i), b = _mm_loadu_ps (zi + i);
            _mm_storeu_ps (x + 2 * i, _mm_unpacklo_ps (a, b));
            _mm_storeu_ps (x + 2 * i + 4, _mm_unpackhi_ps (a, b));
        }
    }

private:
    struct Pass
    {
        int m, s, radix;
        std::size_t at;
    };
    static int pad (int q) noexcept { return (q + 3) & ~3; }

    /** Transforms (ar, ai); returns where the result lies. */
    std::pair<const float*, const float*> transform() noexcept
    {
        float *xr = ar.data(), *xi = ai.data(), *yr = br.data(), *yi = bi.data();
        for (const auto& p : passes)
        {
            const float* w = twiddles.data() + p.at;
            if (p.radix == 4)
                p.s == 1 ? first4 (p, w, xr, xi, yr, yi) : later4 (p, w, xr, xi, yr, yi);
            else
                last2 (p, xr, xi, yr, yi);
            std::swap (xr, yr);
            std::swap (xi, yi);
        }
        return { xr, xi };
    }

    /** Four butterflies at once; a, b, c, d -> outputs already multiplied by the twiddles. */
    static void butterfly (__m128* r, __m128* i, __m128 w1r, __m128 w1i, __m128 w2r, __m128 w2i, __m128 w3r, __m128 w3i) noexcept
    {
        const __m128 sr = _mm_add_ps (r[0], r[2]), si = _mm_add_ps (i[0], i[2]), dr = _mm_sub_ps (r[0], r[2]), di = _mm_sub_ps (i[0], i[2]);
        const __m128 tr = _mm_add_ps (r[1], r[3]), ti = _mm_add_ps (i[1], i[3]);
        const __m128 jr = _mm_sub_ps (i[1], i[3]), ji = _mm_sub_ps (r[3], r[1]); // -j (b - d)
        const auto times = [] (__m128 a, __m128 b, __m128 c, __m128 d, __m128& pr, __m128& pi) noexcept
        {
            pr = _mm_sub_ps (_mm_mul_ps (a, c), _mm_mul_ps (b, d));
            pi = _mm_add_ps (_mm_mul_ps (a, d), _mm_mul_ps (b, c));
        };
        r[0] = _mm_add_ps (sr, tr);
        i[0] = _mm_add_ps (si, ti);
        times (_mm_add_ps (dr, jr), _mm_add_ps (di, ji), w1r, w1i, r[1], i[1]);
        times (_mm_sub_ps (sr, tr), _mm_sub_ps (si, ti), w2r, w2i, r[2], i[2]);
        times (_mm_sub_ps (dr, jr), _mm_sub_ps (di, ji), w3r, w3i, r[3], i[3]);
    }

    static void first4 (const Pass& p, const float* w, const float* xr, const float* xi, float* yr, float* yi) noexcept
    {
        const int q = p.m / 4, t = pad (q);
        for (int k = 0; k < q; k += 4)
        {
            __m128 r[4], i[4];
            for (int j = 0; j < 4; ++j)
            {
                r[j] = _mm_loadu_ps (xr + j * q + k);
                i[j] = _mm_loadu_ps (xi + j * q + k);
            }
            butterfly (r, i, _mm_loadu_ps (w + k), _mm_loadu_ps (w + t + k), _mm_loadu_ps (w + 2 * t + k), _mm_loadu_ps (w + 3 * t + k),
                       _mm_loadu_ps (w + 4 * t + k), _mm_loadu_ps (w + 5 * t + k));
            _MM_TRANSPOSE4_PS (r[0], r[1], r[2], r[3]);
            _MM_TRANSPOSE4_PS (i[0], i[1], i[2], i[3]);
            for (int j = 0; j < 4; ++j)
            {
                _mm_storeu_ps (yr + 4 * k + 4 * j, r[j]);
                _mm_storeu_ps (yi + 4 * k + 4 * j, i[j]);
            }
        }
    }

    static void later4 (const Pass& p, const float* w, const float* xr, const float* xi, float* yr, float* yi) noexcept
    {
        const int q = p.m / 4, t = pad (q), s = p.s;
        for (int k = 0; k < q; ++k)
        {
            const __m128 w1r = _mm_set1_ps (w[k]), w1i = _mm_set1_ps (w[t + k]), w2r = _mm_set1_ps (w[2 * t + k]), w2i = _mm_set1_ps (w[3 * t + k]),
                         w3r = _mm_set1_ps (w[4 * t + k]), w3i = _mm_set1_ps (w[5 * t + k]);
            for (int u = 0; u < s; u += 4)
            {
                __m128 r[4], i[4];
                for (int j = 0; j < 4; ++j)
                {
                    r[j] = _mm_loadu_ps (xr + (k + j * q) * s + u);
                    i[j] = _mm_loadu_ps (xi + (k + j * q) * s + u);
                }
                butterfly (r, i, w1r, w1i, w2r, w2i, w3r, w3i);
                for (int j = 0; j < 4; ++j)
                {
                    _mm_storeu_ps (yr + (4 * k + j) * s + u, r[j]);
                    _mm_storeu_ps (yi + (4 * k + j) * s + u, i[j]);
                }
            }
        }
    }

    /** Radix 2, always the last pass (m = 2), without twiddles. */
    static void last2 (const Pass& p, const float* xr, const float* xi, float* yr, float* yi) noexcept
    {
        for (int u = 0; u < p.s; u += 4)
        {
            const __m128 a = _mm_loadu_ps (xr + u), b = _mm_loadu_ps (xr + p.s + u), c = _mm_loadu_ps (xi + u), d = _mm_loadu_ps (xi + p.s + u);
            _mm_storeu_ps (yr + u, _mm_add_ps (a, b));
            _mm_storeu_ps (yr + p.s + u, _mm_sub_ps (a, b));
            _mm_storeu_ps (yi + u, _mm_add_ps (c, d));
            _mm_storeu_ps (yi + p.s + u, _mm_sub_ps (c, d));
        }
    }

    int n = 0, h = 0;
    std::vector<Pass> passes;
    std::vector<float> twiddles, ar, ai, br, bi, wr, wi;
};

} // namespace zygote::dsp
