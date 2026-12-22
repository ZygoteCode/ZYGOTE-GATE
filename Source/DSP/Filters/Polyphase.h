#pragma once

#include "DSP/Core/MathUtils.h"
#include "DSP/Core/Simd.h"

#include <array>
#include <vector>

#if defined(_M_X64) || defined(__x86_64__) || defined(__SSE2__)
    #include <emmintrin.h>
    #define ZYGOTE_HAS_SSE2 1
#endif

namespace zygote::dsp
{
/** Linear-phase low-pass FIR design for integer-factor resampling (windowed sinc, Kaiser window;
    J. F. Kaiser's empirical formulas, e.g. Oppenheim & Schafer, "Discrete-Time Signal Processing",
    section 7.6). Designed at run time: no coefficient table is copied from any source.

    The length is N = 2 M K + 1, so the group delay (N - 1) / 2 = M K high-rate samples is an integer
    number K of base-rate samples and every latency can be reported exactly. The cutoff sits halfway
    between the band edges; with the edges symmetric around half the base rate (e.g. 0.45 / 0.55)
    the sinc zeros fall on multiples of M (a Nyquist filter): phase 0 reproduces the base samples. */
struct FirDesign
{
    /** Modified Bessel function of the first kind, order 0 (power series). */
    static double besselI0 (double x) noexcept
    {
        double sum = 1.0, term = 1.0;
        const double q = 0.25 * x * x;
        for (int k = 1; k < 200; ++k)
        {
            term *= q / ((double) k * (double) k);
            sum += term;
            if (term < 1.0e-17 * sum)
                break;
        }
        return sum;
    }

    /** Kaiser beta for a stopband attenuation in dB (Kaiser's formula). */
    static double kaiserBeta (double attenuationDb) noexcept
    {
        if (attenuationDb > 50.0)
            return 0.1102 * (attenuationDb - 8.7);
        if (attenuationDb >= 21.0)
            return 0.5842 * std::pow (attenuationDb - 21.0, 0.4) + 0.07886 * (attenuationDb - 21.0);
        return 0.0;
    }

    /** Half-length K (base-rate samples) for the attenuation and transition band; the edges are in
        units of the BASE sample rate (e.g. 0.45 and 0.55). */
    static int halfLengthFor (int factor, double attenuationDb, double passEdge, double stopEdge) noexcept
    {
        const double dw = 2.0 * kPi * (stopEdge - passEdge) / factor; // transition width, rad/high-rate sample
        const double order = (attenuationDb - 7.95) / (2.285 * dw);    // Kaiser order estimate
        return std::max (2, (int) std::ceil (order / (2.0 * factor)));
    }

    /** Prototype at the high rate with DC gain `dcGain`. */
    static std::vector<double> lowpass (int factor, int halfLength, double attenuationDb, double passEdge, double stopEdge,
                                        double dcGain)
    {
        const int n = 2 * factor * halfLength + 1;
        const double centre = 0.5 * (n - 1);
        const double fc = 0.5 * (passEdge + stopEdge) / factor; // cycles per high-rate sample
        const double beta = kaiserBeta (attenuationDb);
        const double i0b = besselI0 (beta);
        std::vector<double> h ((std::size_t) n);
        double sum = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double t = i - centre;
            const double x = 2.0 * fc * t;
            const double sinc = (t == 0.0) ? 1.0 : std::sin (kPi * x) / (kPi * x);
            const double r = t / centre;
            h[(std::size_t) i] = 2.0 * fc * sinc * besselI0 (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / i0b;
            sum += h[(std::size_t) i];
        }
        for (auto& c : h)
            c *= dcGain / sum;
        return h;
    }
};

/** Polyphase interpolator by an integer factor M (zero-stuffing + linear-phase low-pass, computed
    without the zeros). After push (x[n]), output (r) for r = 0..M-1 is the interpolated signal at
    base time n - K + r / M, in time order: the latency is exactly K base samples and output (0) is
    the delayed base sample (Nyquist filter). */
class PolyphaseInterpolator
{
public:
    void prepare (int factor, double attenuationDb = 80.0, double passEdge = 0.45, double stopEdge = 0.55)
    {
        m = std::max (1, factor);
        k = (m == 1) ? 0 : FirDesign::halfLengthFor (m, attenuationDb, passEdge, stopEdge);
        taps = 2 * k + 1;
        phases.assign ((std::size_t) m, std::vector<double> ((std::size_t) taps, 0.0));
        if (m == 1)
        {
            phases[0][0] = 1.0;
        }
        else
        {
            const auto h = FirDesign::lowpass (m, k, attenuationDb, passEdge, stopEdge, (double) m);
            // y[nM + r] = sum_q h[q M + r] x[n - q]
            for (int r = 0; r < m; ++r)
                for (int q = 0; q < taps; ++q)
                {
                    const int idx = q * m + r;
                    phases[(std::size_t) r][(std::size_t) q] = idx < (int) h.size() ? h[(std::size_t) idx] : 0.0;
                }
        }
        history.assign ((std::size_t) (2 * taps), 0.0);
        reset();
    }

    void reset() noexcept
    {
        std::fill (history.begin(), history.end(), 0.0);
        pos = 0;
    }

    void push (double x) noexcept
    {
        pos = (pos == 0) ? taps - 1 : pos - 1;
        history[(std::size_t) pos] = x;
        history[(std::size_t) (pos + taps)] = x; // mirrored copy: a contiguous window is always available
    }

    [[nodiscard]] double output (int r) const noexcept
    {
        return dot (phases[(std::size_t) r].data(), history.data() + pos, taps);
    }

    /** The base sample K pushes ago (equal to output (0) for the Nyquist designs used here, exact). */
    [[nodiscard]] double delayed() const noexcept { return history[(std::size_t) (pos + k)]; }

    /** Dot product with four independent partial sums: deterministic order (no fast-math needed)
        and lets the compiler use SIMD lanes. */
    static double dot (const double* a, const double* b, int n) noexcept
    {
        double s0 = 0.0, s1 = 0.0, s2 = 0.0, s3 = 0.0;
        int i = 0;
        for (; i + 3 < n; i += 4)
        {
            s0 += a[i] * b[i];
            s1 += a[i + 1] * b[i + 1];
            s2 += a[i + 2] * b[i + 2];
            s3 += a[i + 3] * b[i + 3];
        }
        for (; i < n; ++i)
            s0 += a[i] * b[i];
        return (s0 + s1) + (s2 + s3);
    }

    [[nodiscard]] int factor() const noexcept { return m; }
    [[nodiscard]] int latency() const noexcept { return k; }

private:
    int m = 1, k = 0, taps = 1, pos = 0;
    std::vector<std::vector<double>> phases { { 1.0 } };
    std::vector<double> history { 0.0, 0.0 };
};

/** Polyphase decimator by M: high-rate samples in, one base-rate sample out per M inputs, through
    the same linear-phase design with DC gain 1. Latency K base samples. */
class PolyphaseDecimator
{
public:
    void prepare (int factor, double attenuationDb = 80.0, double passEdge = 0.45, double stopEdge = 0.55)
    {
        m = std::max (1, factor);
        k = (m == 1) ? 0 : FirDesign::halfLengthFor (m, attenuationDb, passEdge, stopEdge);
        h = (m == 1) ? std::vector<double> { 1.0 } : FirDesign::lowpass (m, k, attenuationDb, passEdge, stopEdge, 1.0);
        n = (int) h.size();
        history.assign ((std::size_t) (2 * n), 0.0);
        reset();
    }

    void reset() noexcept
    {
        std::fill (history.begin(), history.end(), 0.0);
        pos = 0;
    }

    /** Feeds the M high-rate samples of one base interval (time order, element 0 on the base-rate
        grid) and returns one output. The output is computed right after element 0 enters, so its
        filter centre lies on the base-rate grid and the latency is exactly K base samples. */
    double process (const double* highRate) noexcept
    {
        pushOne (highRate[0]);
        const double acc = PolyphaseInterpolator::dot (h.data(), history.data() + pos, n);
        for (int i = 1; i < m; ++i)
            pushOne (highRate[i]);
        return acc;
    }

    [[nodiscard]] int latency() const noexcept { return k; }

private:
    void pushOne (double v) noexcept
    {
        pos = (pos == 0) ? n - 1 : pos - 1;
        history[(std::size_t) pos] = v;
        history[(std::size_t) (pos + n)] = v;
    }

    int m = 1, k = 0, n = 1, pos = 0;
    std::vector<double> h { 1.0 };
    std::vector<double> history { 0.0, 0.0 };
};

/** Single-precision polyphase interpolator for the true-peak estimators (estimation needs about
    1e-4 relative accuracy; float gives 6e-8): coefficients and history in float, taps padded to a
    multiple of 8, SSE2 dot products (x86-64 baseline), AVX from kAvxMinTaps taps where the CPU has it
    (Core/Simd.h: same lanes and order, bit-identical), fixed summation order (deterministic,
    block-size invariant). Same design and latency as PolyphaseInterpolator. */
class PolyphaseInterpolatorF
{
public:
    /** Below this length the inline SSE2 kernel is faster than the call to the AVX kernel (measured). */
    static constexpr int kAvxMinTaps = 32;

    void prepare (int factor, double attenuationDb = 80.0, double passEdge = 0.45, double stopEdge = 0.55)
    {
        m = std::max (1, factor);
        k = (m == 1) ? 0 : FirDesign::halfLengthFor (m, attenuationDb, passEdge, stopEdge);
        taps = 2 * k + 1;
        padded = (taps + 7) & ~7;
        phases.assign ((std::size_t) (m * padded), 0.0f);
        if (m == 1)
        {
            phases[0] = 1.0f;
        }
        else
        {
            const auto h = FirDesign::lowpass (m, k, attenuationDb, passEdge, stopEdge, (double) m);
            for (int r = 0; r < m; ++r)
                for (int q = 0; q < taps; ++q)
                {
                    const int idx = q * m + r;
                    phases[(std::size_t) (r * padded + q)] = idx < (int) h.size() ? (float) h[(std::size_t) idx] : 0.0f;
                }
        }
        history.assign ((std::size_t) (taps + padded), 0.0f);
        reset();
    }

    void reset() noexcept
    {
        std::fill (history.begin(), history.end(), 0.0f);
        pos = 0;
    }

    void push (double x) noexcept
    {
        pos = (pos == 0) ? taps - 1 : pos - 1;
        history[(std::size_t) pos] = (float) x;
        history[(std::size_t) (pos + taps)] = (float) x; // mirrored copy: a contiguous window
    }

    [[nodiscard]] double output (int r) const noexcept
    {
        return (double) dot (phases.data() + (std::size_t) (r * padded), history.data() + pos, padded);
    }

    /** Phases first .. first + count - 1 (count <= 8) in one pass over the history (AVX: the
        history is loaded once for all phases; every value equals output (r)). */
    void outputs (int first, int count, float* out) const noexcept
    {
        const float* x = history.data() + pos;
#if ZYGOTE_HAS_SSE2
        if (padded >= kAvxMinTaps && simd::avxActive())
        {
            simd::dotRowsAvx (phases.data() + (std::size_t) (first * padded), padded, count, x, padded, out);
            return;
        }
#endif
        for (int r = 0; r < count; ++r)
            out[r] = dot (phases.data() + (std::size_t) ((first + r) * padded), x, padded);
    }

    [[nodiscard]] double delayed() const noexcept { return (double) history[(std::size_t) (pos + k)]; }
    [[nodiscard]] int factor() const noexcept { return m; }
    [[nodiscard]] int latency() const noexcept { return k; }

    /** n must be a multiple of 8. */
    static float dot (const float* a, const float* b, int n) noexcept
    {
#if ZYGOTE_HAS_SSE2
        if (n >= kAvxMinTaps && simd::avxActive())
            return simd::dotAvx (a, b, n);
        __m128 s0 = _mm_setzero_ps(), s1 = _mm_setzero_ps();
        for (int i = 0; i < n; i += 8)
        {
            s0 = _mm_add_ps (s0, _mm_mul_ps (_mm_loadu_ps (a + i), _mm_loadu_ps (b + i)));
            s1 = _mm_add_ps (s1, _mm_mul_ps (_mm_loadu_ps (a + i + 4), _mm_loadu_ps (b + i + 4)));
        }
        __m128 s = _mm_add_ps (s0, s1);
        __m128 hi = _mm_movehl_ps (s, s);
        s = _mm_add_ps (s, hi);
        hi = _mm_shuffle_ps (s, s, 1);
        s = _mm_add_ss (s, hi);
        return _mm_cvtss_f32 (s);
#else
        float s[8] {};
        for (int i = 0; i < n; i += 8)
            for (int j = 0; j < 8; ++j)
                s[j] += a[i + j] * b[i + j];
        return ((s[0] + s[4]) + (s[1] + s[5])) + ((s[2] + s[6]) + (s[3] + s[7]));
#endif
    }

private:
    int m = 1, k = 0, taps = 1, padded = 8, pos = 0;
    std::vector<float> phases = std::vector<float> (8, 0.0f);
    std::vector<float> history = std::vector<float> (9, 0.0f);
};

/** Inter-sample ("true") peak estimator: M-times polyphase interpolation followed by parabolic
    refinement of every local extremum of the high-rate sequence (vertex of the parabola through the
    extremum and its two neighbours). The refinement removes most of the under-read that plain M-times
    sampling has for content near the Nyquist frequency (docs/DSP_MATHEMATICS.md section 7.2).
    push() returns the largest magnitude found in the base interval ending K samples in the past. */
class TruePeakEstimator
{
public:
    void prepare (int factor, double attenuationDb = 80.0, double passEdge = 0.45, double stopEdge = 0.55)
    {
        interp.prepare (std::max (2, factor), attenuationDb, passEdge, stopEdge);
        reset();
    }

    /** Keeps the history current without computing the estimate (used while the estimate is not
        needed, so that switching it on later starts from a warm filter). */
    void pushOnly (double x) noexcept
    {
        interp.push (x);
        prev2 = prev1 = x;
    }

    void reset() noexcept
    {
        interp.reset();
        prev2 = prev1 = 0.0;
    }

    double push (double x) noexcept
    {
        interp.push (x);
        double peak = 0.0;
        const int m = interp.factor();
        float phase[8] {};
        interp.outputs (1, m - 1, phase);
        for (int r = 0; r < m; ++r)
        {
            const double s = (r == 0) ? interp.delayed() : (double) phase[r - 1]; // phase 0 = the sample itself
            peak = std::max (peak, std::abs (s));
            // prev1 is a local extremum of the signed sequence: refine with the parabola vertex.
            if ((prev1 >= prev2 && prev1 >= s) || (prev1 <= prev2 && prev1 <= s))
            {
                const double den = prev2 - 2.0 * prev1 + s;
                if (den != 0.0)
                {
                    const double off = 0.5 * (prev2 - s) / den;
                    if (std::abs (off) <= 0.5)
                        peak = std::max (peak, std::abs (prev1 - 0.25 * (prev2 - s) * off));
                }
            }
            prev2 = prev1;
            prev1 = s;
        }
        return peak;
    }

    [[nodiscard]] int latency() const noexcept { return interp.latency(); }
    [[nodiscard]] int factor() const noexcept { return interp.factor(); }

private:
    PolyphaseInterpolatorF interp;
    double prev2 = 0.0, prev1 = 0.0;
};

} // namespace zygote::dsp
