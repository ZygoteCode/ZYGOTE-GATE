#pragma once

#include "DSP/Filters/Polyphase.h"

#include <array>
#include <vector>

namespace zygote::dsp
{
/** Cascades of 2x halfband stages for 2x / 4x / 8x interpolation and decimation
    (docs/DSP_MATHEMATICS.md section 7.7), in single precision with SSE2 dot products.

    A halfband low-pass of length N = 4J + 1 (Kaiser-windowed sinc, cut-off a quarter of its own
    rate, DC gain 1) has every coefficient at an even distance from the centre equal to zero, except
    the centre (1/2). So 2x interpolation needs one 2J-tap dot product per input sample (the other
    output is the input itself, delayed by J), and 2x decimation one 2J-tap dot product plus the
    centre tap per output. Stage s of a cascade runs at 2^s times the base rate; images of content
    at f (base units) appear at 2^s - f, so with the passband edge p (base units) its transition is
        from p to 2^s - p   ->   half-width (2^s - 2p) / 2^(s+1) of its output rate,
    i.e. only the first stage is steep (s = 0: (1 - 2p) / 2) and later stages are short. J_s is
    rounded up to a multiple of 2^s so that every stage has an integer latency in base samples
    (J_s / 2^s); the cascade latency is their sum.
    Examples (base samples): true peak 4x at 80 dB, p = 0.465: J = 36, 6 -> latency 39, 96 MACs
    per base sample (direct polyphase design: 219); 8x: J = 36, 6, 4 -> latency 40, 128 MACs
    (direct: 511). */
struct HalfbandDesign
{
    /** Smallest J (multiple of `multiple`) for the attenuation and transition half-width. */
    static int halfLengthFor (double attenuationDb, double transitionHalfWidth, int multiple) noexcept
    {
        const double dw = 2.0 * kPi * transitionHalfWidth * 2.0; // full transition width in rad/sample
        const double n = (attenuationDb - 7.95) / (2.285 * dw) + 1.0;
        int j = std::max (1, (int) std::ceil ((n - 1.0) / 4.0));
        j = ((j + multiple - 1) / multiple) * multiple;
        return j;
    }

    /** Low-pass, length 4J + 1, DC gain 1, exact zeros at even distances from the centre. */
    static std::vector<double> design (int j, double attenuationDb)
    {
        const int n = 4 * j + 1;
        const double centre = 2.0 * j;
        const double beta = FirDesign::kaiserBeta (attenuationDb);
        const double i0b = FirDesign::besselI0 (beta);
        std::vector<double> h ((std::size_t) n);
        double sum = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double t = i - centre;
            const double x = 0.5 * t; // fc = 1/4: 2 fc t
            const double sinc = (t == 0.0) ? 1.0 : std::sin (kPi * x) / (kPi * x);
            const double r = t / centre;
            h[(std::size_t) i] = 0.5 * sinc * FirDesign::besselI0 (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / i0b;
            sum += h[(std::size_t) i];
        }
        for (int i = 0; i < n; ++i)
        {
            const int d = std::abs (i - (int) centre);
            h[(std::size_t) i] = (d != 0 && d % 2 == 0) ? 0.0 : h[(std::size_t) i] / sum; // exact zeros
        }
        // renormalise the odd taps so the DC gain stays exactly 1 with the centre at exactly 1/2
        double odd = 0.0;
        for (int i = 0; i < n; ++i)
            if (std::abs (i - (int) centre) % 2 == 1)
                odd += h[(std::size_t) i];
        for (int i = 0; i < n; ++i)
        {
            if (i == (int) centre)
                h[(std::size_t) i] = 0.5;
            else if (std::abs (i - (int) centre) % 2 == 1)
                h[(std::size_t) i] *= 0.5 / odd;
        }
        return h;
    }
};

/** One 2x halfband interpolation stage: push one sample, get two (time order). */
class HalfbandUp2
{
public:
    void prepare (int halfLength, double attenuationDb)
    {
        j = std::max (1, halfLength);
        const auto h = HalfbandDesign::design (j, attenuationDb);
        taps = 2 * j;
        padded = (taps + 7) & ~7;
        odd.assign ((std::size_t) padded, 0.0f);
        // y[2m+1] = sum_q 2 h[2q+1] x[m - q], q = 0 .. 2J-1
        for (int q = 0; q < taps; ++q)
            odd[(std::size_t) q] = (float) (2.0 * h[(std::size_t) (2 * q + 1)]);
        history.assign ((std::size_t) (taps + padded), 0.0f);
        reset();
    }

    void reset() noexcept
    {
        std::fill (history.begin(), history.end(), 0.0f);
        pos = 0;
    }

    /** out[0] = input J samples ago (exact), out[1] = the half-sample point after it. */
    void process (double x, double* out) noexcept
    {
        pos = (pos == 0) ? taps - 1 : pos - 1;
        history[(std::size_t) pos] = (float) x;
        history[(std::size_t) (pos + taps)] = (float) x;
        out[0] = (double) history[(std::size_t) (pos + j)];
        out[1] = (double) PolyphaseInterpolatorF::dot (odd.data(), history.data() + pos, padded);
    }

    [[nodiscard]] int latency() const noexcept { return j; } // in input samples

private:
    int j = 1, taps = 2, padded = 8, pos = 0;
    std::vector<float> odd = std::vector<float> (8, 0.0f);
    std::vector<float> history = std::vector<float> (10, 0.0f);
};

/** One 2x halfband decimation stage: two samples in (time order), one out. */
class HalfbandDown2
{
public:
    void prepare (int halfLength, double attenuationDb)
    {
        j = std::max (1, halfLength);
        const auto h = HalfbandDesign::design (j, attenuationDb);
        taps = 2 * j;
        padded = (taps + 7) & ~7;
        odd.assign ((std::size_t) padded, 0.0f);
        // y[m] = h_c u[2m - 2J] + sum_q h[2q+1] u[2m - 2q - 1]; u[2m - 2q - 1] is the odd element
        // of pair m - q - 1 (the odd history holds pairs m-1, m-2, ...).
        for (int q = 0; q < taps; ++q)
            odd[(std::size_t) q] = (float) h[(std::size_t) (2 * q + 1)];
        oddHistory.assign ((std::size_t) (taps + padded), 0.0f);
        evenHistory.prepare (j + 1);
        reset();
    }

    void reset() noexcept
    {
        std::fill (oddHistory.begin(), oddHistory.end(), 0.0f);
        evenHistory.reset();
        pos = 0;
    }

    double process (double even, double oddSample) noexcept
    {
        evenHistory.push (even);
        const double centre = 0.5 * evenHistory.read (j);
        const double acc = (double) PolyphaseInterpolatorF::dot (odd.data(), oddHistory.data() + pos, padded);
        // now store this pair's odd element (used from the next output on)
        pos = (pos == 0) ? taps - 1 : pos - 1;
        oddHistory[(std::size_t) pos] = (float) oddSample;
        oddHistory[(std::size_t) (pos + taps)] = (float) oddSample;
        return centre + acc;
    }

    [[nodiscard]] int latency() const noexcept { return j; } // in output samples

private:
    int j = 1, taps = 2, padded = 8, pos = 0;
    std::vector<float> odd = std::vector<float> (8, 0.0f);
    std::vector<float> oddHistory = std::vector<float> (10, 0.0f);
    DelayLine evenHistory;
};

/** 2^stages x interpolation by a cascade of halfband stages. */
class HalfbandCascadeUp
{
public:
    static constexpr int kMaxStages = 3;

    void prepare (int factor, double attenuationDb, double passEdge)
    {
        numStages = factor >= 8 ? 3 : (factor >= 4 ? 2 : (factor >= 2 ? 1 : 0));
        m = 1 << numStages;
        lat = 0;
        for (int s = 0; s < numStages; ++s)
        {
            const double scale = (double) (1 << s);
            const double halfWidth = (scale - 2.0 * passEdge) / (4.0 * scale);
            const int j = HalfbandDesign::halfLengthFor (attenuationDb, halfWidth, 1 << s);
            stages[(std::size_t) s].prepare (j, attenuationDb);
            lat += j >> s;
        }
        reset();
    }

    void reset() noexcept
    {
        for (auto& s : stages)
            s.reset();
    }

    /** Pushes one base-rate sample and writes factor() samples (time order) for base time
        n - latency() + r / factor(); out[0] is the input latency() samples ago, exactly. */
    void process (double x, double* out) noexcept
    {
        if (numStages == 0)
        {
            out[0] = x;
            return;
        }
        double a[8], b[8];
        a[0] = x;
        int count = 1;
        for (int s = 0; s < numStages; ++s)
        {
            for (int i = 0; i < count; ++i)
                stages[(std::size_t) s].process (a[i], b + 2 * i);
            count *= 2;
            for (int i = 0; i < count; ++i)
                a[i] = b[i];
        }
        for (int i = 0; i < count; ++i)
            out[i] = a[i];
    }

    [[nodiscard]] int factor() const noexcept { return m; }
    [[nodiscard]] int latency() const noexcept { return lat; }

private:
    std::array<HalfbandUp2, kMaxStages> stages;
    int numStages = 0, m = 1, lat = 0;
};

/** 2^stages x decimation by a cascade of halfband stages (the mirror of HalfbandCascadeUp). */
class HalfbandCascadeDown
{
public:
    static constexpr int kMaxStages = 3;

    void prepare (int factor, double attenuationDb, double passEdge)
    {
        numStages = factor >= 8 ? 3 : (factor >= 4 ? 2 : (factor >= 2 ? 1 : 0));
        m = 1 << numStages;
        lat = 0;
        // stage s (counted from the base rate) runs from rate 2^(s+1) down to 2^s
        for (int s = 0; s < numStages; ++s)
        {
            const double scale = (double) (1 << s);
            const double halfWidth = (scale - 2.0 * passEdge) / (4.0 * scale);
            const int j = HalfbandDesign::halfLengthFor (attenuationDb, halfWidth, 1 << s);
            stages[(std::size_t) s].prepare (j, attenuationDb);
            lat += j >> s;
        }
        reset();
    }

    void reset() noexcept
    {
        for (auto& s : stages)
            s.reset();
    }

    /** factor() high-rate samples of one base interval (time order) in, one base sample out. */
    double process (const double* in) noexcept
    {
        if (numStages == 0)
            return in[0];
        double a[8];
        int count = m;
        for (int i = 0; i < count; ++i)
            a[i] = in[i];
        for (int s = numStages - 1; s >= 0; --s)
        {
            for (int i = 0; i < count / 2; ++i)
                a[i] = stages[(std::size_t) s].process (a[2 * i], a[2 * i + 1]);
            count /= 2;
        }
        return a[0];
    }

    [[nodiscard]] int factor() const noexcept { return m; }
    [[nodiscard]] int latency() const noexcept { return lat; }

private:
    std::array<HalfbandDown2, kMaxStages> stages;
    int numStages = 0, m = 1, lat = 0;
};

/** True-peak estimator on a halfband cascade (same refinement as TruePeakEstimator: parabola vertex
    at every local extremum of the high-rate sequence). Used where the estimate is needed on every
    sample (limiter detection, output meter). pushOnly() runs the cascade (every stage history stays
    exact) and skips only the peak search: unlike the direct polyphase design, a cascade cannot be
    kept warm by storing the input alone. */
class TruePeakEstimatorHB
{
public:
    void prepare (int factor, double attenuationDb = 80.0, double passEdge = 0.465)
    {
        cascade.prepare (std::max (2, factor), attenuationDb, passEdge);
        reset();
    }

    void reset() noexcept
    {
        cascade.reset();
        prev2 = prev1 = 0.0;
    }

    void pushOnly (double x) noexcept
    {
        double hs[8];
        cascade.process (x, hs); // history of every stage stays exact
        prev2 = hs[cascade.factor() - 2];
        prev1 = hs[cascade.factor() - 1];
    }

    /** Like push(), but the result is only needed where it reaches `level`: if no refined value can
        (every parabola vertex is <= 1.25 x the largest of the three samples it passes through), the
        parabolic refinement is skipped and the largest magnitude is returned instead, which is then
        also below `level`. Every comparison against a level >= `level` therefore gives the same
        answer as with push(), at a fraction of the cost (no division) for quiet passages. */
    double pushAbove (double x, double level) noexcept
    {
        double hs[8];
        cascade.process (x, hs);
        const int m = cascade.factor();
        double mx = std::max (std::abs (prev2), std::abs (prev1));
        for (int r = 0; r < m; ++r)
            mx = std::max (mx, std::abs (hs[r]));
        if (1.25 * mx < level)
        {
            prev2 = hs[m - 2];
            prev1 = hs[m - 1];
            return mx;
        }
        return refine (hs);
    }

    double push (double x) noexcept
    {
        double hs[8];
        cascade.process (x, hs);
        return refine (hs);
    }

    [[nodiscard]] int latency() const noexcept { return cascade.latency(); }
    [[nodiscard]] int factor() const noexcept { return cascade.factor(); }

private:
    double refine (const double* hs) noexcept
    {
        double peak = 0.0;
        const int m = cascade.factor();
        for (int r = 0; r < m; ++r)
        {
            const double s = hs[r];
            peak = std::max (peak, std::abs (s));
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

    HalfbandCascadeUp cascade;
    double prev2 = 0.0, prev1 = 0.0;
};

} // namespace zygote::dsp
