#pragma once

#include "DSP/Core/MathUtils.h"

#include <array>
#include <complex>

namespace zygote::dsp
{
/** Transposed direct-form-II biquad in double precision. */
struct Biquad
{
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
    double s1 = 0.0, s2 = 0.0;

    void reset() noexcept { s1 = s2 = 0.0; }

    double process (double x) noexcept
    {
        const double y = b0 * x + s1;
        s1 = b1 * x - a1 * y + s2;
        s2 = b2 * x - a2 * y;
        return y;
    }

    /** |H(e^jw)| at f cycles per sample. */
    [[nodiscard]] double magnitudeAt (double f) const noexcept
    {
        const std::complex<double> z1 = std::polar (1.0, -2.0 * kPi * f);
        const std::complex<double> z2 = z1 * z1;
        return std::abs ((b0 + b1 * z1 + b2 * z2) / (1.0 + a1 * z1 + a2 * z2));
    }
};

/** Chebyshev type II low-pass of even order N (N / 2 biquads), designed at run time from the
    textbook analog prototype (e.g. Parks & Burrus, "Digital Filter Design", ch. 7):
        epsilon = 1 / sqrt(10^(A/10) - 1),  mu = asinh(1 / epsilon) / N,  theta_k = pi (2k + 1) / (2N)
        Chebyshev-I pole  q_k = -sinh(mu) sin(theta_k) + j cosh(mu) cos(theta_k)
        type-II pole      p_k = 1 / q_k,     zero  z_k = j / cos(theta_k)       (stopband edge at 1)
    scaled to the prewarped stopband edge 2 tan(pi f_s) and mapped with the bilinear transform
    z = (2 + s) / (2 - s). Each section pairs the pole and zero of the same theta_k and is normalised
    to unity DC gain. The passband is monotonic (no ripple) and the stopband is equiripple at -A dB
    from the stopband edge f_s up to half the sample rate. Used as the true-peak band guard
    (docs/DSP_MATHEMATICS.md section 7.2). */
template <int MaxSections>
class Cheby2Lowpass
{
public:
    void design (int order, double attenuationDb, double stopEdgeCyclesPerSample) noexcept
    {
        sections = std::clamp (order / 2, 1, MaxSections);
        const int n = 2 * sections;
        const double eps = 1.0 / std::sqrt (std::pow (10.0, attenuationDb / 10.0) - 1.0);
        const double mu = std::asinh (1.0 / eps) / n;
        const double ws = 2.0 * std::tan (kPi * std::clamp (stopEdgeCyclesPerSample, 1.0e-4, 0.4999));
        auto bilinear = [] (std::complex<double> s) { return (2.0 + s) / (2.0 - s); };
        for (int k = 0; k < sections; ++k)
        {
            const double theta = kPi * (2.0 * k + 1.0) / (2.0 * n);
            const std::complex<double> q (-std::sinh (mu) * std::sin (theta), std::cosh (mu) * std::cos (theta));
            const std::complex<double> pole = bilinear (ws / q);
            const std::complex<double> zero = bilinear (std::complex<double> (0.0, ws / std::cos (theta)));
            auto& b = s[(std::size_t) k];
            b.b0 = 1.0;
            b.b1 = -2.0 * zero.real();
            b.b2 = std::norm (zero);
            b.a1 = -2.0 * pole.real();
            b.a2 = std::norm (pole);
            const double g = (1.0 + b.a1 + b.a2) / (b.b0 + b.b1 + b.b2);
            b.b0 *= g;
            b.b1 *= g;
            b.b2 *= g;
            b.reset();
        }
    }

    void reset() noexcept
    {
        for (auto& b : s)
            b.reset();
    }

    double process (double x) noexcept
    {
        for (int k = 0; k < sections; ++k)
            x = s[(std::size_t) k].process (x);
        return x;
    }

    [[nodiscard]] double magnitudeAt (double f) const noexcept
    {
        double m = 1.0;
        for (int k = 0; k < sections; ++k)
            m *= s[(std::size_t) k].magnitudeAt (f);
        return m;
    }

    [[nodiscard]] int numSections() const noexcept { return sections; }

    /** Group delay at DC in samples: per section (b1 + 2 b2) / (b0 + b1 + b2) - (a1 + 2 a2) / (1 + a1 + a2). */
    [[nodiscard]] double groupDelayAtDc() const noexcept
    {
        double d = 0.0;
        for (int k = 0; k < sections; ++k)
        {
            const auto& b = s[(std::size_t) k];
            d += (b.b1 + 2.0 * b.b2) / (b.b0 + b.b1 + b.b2) - (b.a1 + 2.0 * b.a2) / (1.0 + b.a1 + b.a2);
        }
        return d;
    }

private:
    std::array<Biquad, MaxSections> s {};
    int sections = 0;
};

} // namespace zygote::dsp
