#pragma once

#include "DSP/Core/MathUtils.h"

namespace zygote::dsp
{
/** Trapezoidal (topology-preserving transform) state-variable filter, after the linear
    trapezoidal SVF derivation published by A. Simper (Cytomic, 2013) and V. Zavalishin,
    "The Art of VA Filter Design".

        g = tan(pi f / fs),  k = 1 / Q
        a1 = 1 / (1 + g (g + k)),  a2 = g a1,  a3 = g a2
        v3 = v0 - ic2;  v1 = a1 ic1 + a2 v3;  v2 = ic2 + a2 ic1 + a3 v3
        ic1 <- 2 v1 - ic1;  ic2 <- 2 v2 - ic2
        lp = v2,  bp = v1,  hp = v0 - k v1 - v2

    Exact complementary identity: lp + k * bp + hp == input (up to rounding). AVDA relies on it to
    build dynamic band cuts y = x - c * band(x) that are bit-identical to x when c == 0.
    Stable for every g > 0, k > 0 and well behaved under coefficient modulation. */
class Svf
{
public:
    struct Outputs
    {
        double lp, bp, hp;
        /** Band-pass normalised to unity gain at the centre frequency: k * bp. */
        double bpNormalised;
    };

    void setParameters (double cutoffHz, double q, double sampleRate) noexcept
    {
        const double f = std::clamp (cutoffHz, 1.0, 0.49 * sampleRate);
        g  = std::tan (kPi * f / sampleRate);
        k  = 1.0 / std::max (q, 1.0e-3);
        a1 = 1.0 / (1.0 + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }

    void reset() noexcept { ic1 = ic2 = 0.0; }

    Outputs process (double v0) noexcept
    {
        const double v3 = v0 - ic2;
        const double v1 = a1 * ic1 + a2 * v3;
        const double v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0 * v1 - ic1;
        ic2 = 2.0 * v2 - ic2;
        return { v2, v1, v0 - k * v1 - v2, k * v1 };
    }

    [[nodiscard]] double getK() const noexcept { return k; }

private:
    double g = 0.0, k = 1.0, a1 = 0.0, a2 = 0.0, a3 = 0.0;
    double ic1 = 0.0, ic2 = 0.0;
};

/** Low shelf built on the same trapezoidal SVF (A. Simper's shelving form):
        A = 10^(dB/40),  g = tan(pi f / fs) / sqrt(A),  k = 1/Q
        y = x + k (A - 1) bp + (A^2 - 1) lp
    Gain A^2 (= dB) at DC, unity at high frequencies; with Q = 1/sqrt(2) the transition has no
    overshoot. With 0 dB the coefficients m1 = m2 = 0 and the output equals the input exactly.
    Coefficients may change at control rate (TPT structure, modulation safe). */
class LowShelf
{
public:
    void setParameters (double cutoffHz, double q, double gainDb, double sampleRate) noexcept
    {
        const double A = std::pow (10.0, gainDb / 40.0);
        const double f = std::clamp (cutoffHz, 1.0, 0.49 * sampleRate);
        g  = std::tan (kPi * f / sampleRate) / std::sqrt (A);
        k  = 1.0 / std::max (q, 1.0e-3);
        a1 = 1.0 / (1.0 + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
        m1 = k * (A - 1.0);
        m2 = A * A - 1.0;
    }

    void reset() noexcept { ic1 = ic2 = 0.0; }

    double process (double v0) noexcept
    {
        const double v3 = v0 - ic2;
        const double v1 = a1 * ic1 + a2 * v3;
        const double v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0 * v1 - ic1;
        ic2 = 2.0 * v2 - ic2;
        return v0 + m1 * v1 + m2 * v2;
    }

private:
    double g = 0.0, k = 1.0, a1 = 0.0, a2 = 0.0, a3 = 0.0, m1 = 0.0, m2 = 0.0;
    double ic1 = 0.0, ic2 = 0.0;
};

/** Peaking ("bell") EQ on the TPT SVF (A. Simper, "Linear trapezoidal integrated state variable
    filter", 2013):
        A = 10^(dB/40),  g = tan(pi f / fs),  k = 1 / (Q A)
        y = x + k (A^2 - 1) bp
    Gain A^2 (= dB) at f, unity at DC and Nyquist; with 0 dB the output equals the input exactly.
    Used as the sidechain key EQ. Coefficients may change at control rate. */
class Bell
{
public:
    void setParameters (double centreHz, double q, double gainDb, double sampleRate) noexcept
    {
        const double A = std::pow (10.0, gainDb / 40.0);
        const double f = std::clamp (centreHz, 1.0, 0.49 * sampleRate);
        g  = std::tan (kPi * f / sampleRate);
        k  = 1.0 / std::max (q * A, 1.0e-3);
        a1 = 1.0 / (1.0 + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
        m1 = k * (A * A - 1.0);
    }

    void reset() noexcept { ic1 = ic2 = 0.0; }

    double process (double v0) noexcept
    {
        const double v3 = v0 - ic2;
        const double v1 = a1 * ic1 + a2 * v3;
        const double v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0 * v1 - ic1;
        ic2 = 2.0 * v2 - ic2;
        return v0 + m1 * v1;
    }

private:
    double g = 0.0, k = 1.0, a1 = 0.0, a2 = 0.0, a3 = 0.0, m1 = 0.0;
    double ic1 = 0.0, ic2 = 0.0;
};

} // namespace zygote::dsp
