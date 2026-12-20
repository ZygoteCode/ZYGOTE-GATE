#pragma once

#include "DSP/Core/MathUtils.h"

namespace zygote::dsp
{
/** One-pole coefficient for time constant tau (seconds): a = exp(-1 / (tau * fs)).
    The step response of y[n] = a y[n-1] + (1 - a) u[n] reaches 1 - 1/e (63.2 %) after tau seconds;
    its 10-90 % rise time is tau * ln 9 (about 2.197 tau). tau <= 0 means "instantaneous" (a = 0). */
[[nodiscard]] inline double onePoleCoefficient (double tauSeconds, double sampleRate) noexcept
{
    if (! (tauSeconds > 0.0) || ! (sampleRate > 0.0))
        return 0.0;
    return std::exp (-1.0 / (tauSeconds * sampleRate));
}

/** First-order lowpass smoother, y[n] = u[n] + a (y[n-1] - u[n]).
    Stable for 0 <= a < 1, unity DC gain, output always between previous output and input. */
class OnePole
{
public:
    void setTimeConstant (double tauSeconds, double sampleRate) noexcept { a = onePoleCoefficient (tauSeconds, sampleRate); }
    void setCoefficient (double coefficient) noexcept { a = coefficient; }
    void reset (double value = 0.0) noexcept { y = value; }

    double process (double u) noexcept
    {
        y = u + a * (y - u);
        return y;
    }

    [[nodiscard]] double value() const noexcept { return y; }
    [[nodiscard]] double coefficient() const noexcept { return a; }

private:
    double a = 0.0;
    double y = 0.0;
};

/** Branching attack/release smoother: uses the attack coefficient while the input is above the
    state and the release coefficient otherwise. With GR in dB (>= 0 = attenuation) "attack" is
    the direction of increasing gain reduction. Each step is a convex combination of the previous
    state and the input, so the output is bounded by the input range (BIBO stable). */
class AttackRelease
{
public:
    void setTimes (double attackSeconds, double releaseSeconds, double sampleRate) noexcept
    {
        aAttack  = onePoleCoefficient (attackSeconds, sampleRate);
        aRelease = onePoleCoefficient (releaseSeconds, sampleRate);
    }

    void setCoefficients (double attackCoefficient, double releaseCoefficient) noexcept
    {
        aAttack  = attackCoefficient;
        aRelease = releaseCoefficient;
    }

    void reset (double value = 0.0) noexcept { y = value; }

    double process (double u) noexcept
    {
        const double a = (u > y) ? aAttack : aRelease;
        y = u + a * (y - u);
        return y;
    }

    /** Variant with a per-sample release coefficient (program-dependent release). */
    double process (double u, double releaseCoefficient) noexcept
    {
        const double a = (u > y) ? aAttack : releaseCoefficient;
        y = u + a * (y - u);
        return y;
    }

    [[nodiscard]] double value() const noexcept { return y; }
    [[nodiscard]] double attackCoefficient() const noexcept { return aAttack; }
    [[nodiscard]] double releaseCoefficient() const noexcept { return aRelease; }

private:
    double aAttack = 0.0, aRelease = 0.0;
    double y = 0.0;
};

/** "Smooth decoupled" detector of Giannoulis, Massberg & Reiss (JAES 2012):

        y1[n] = max(u[n], aR y1[n-1] + (1 - aR) u[n])     release stage, instantaneous attack
        y [n] = aA y[n-1] + (1 - aA) y1[n]                 attack smoothing

    Recommended by the paper as the variant with the fewest artifacts (continuous gain slope).
    The attack stage is impressed on the release, so the measured release is about tauA + tauR.
    Both stages are convex combinations, hence bounded by the input range. */
class SmoothDecoupled
{
public:
    void setTimes (double attackSeconds, double releaseSeconds, double sampleRate) noexcept
    {
        aAttack  = onePoleCoefficient (attackSeconds, sampleRate);
        aRelease = onePoleCoefficient (releaseSeconds, sampleRate);
    }

    void reset (double value = 0.0) noexcept { y1 = y = value; }

    double process (double u) noexcept { return process (u, aAttack, aRelease); }

    double process (double u, double attackCoefficient, double releaseCoefficient) noexcept
    {
        y1 = std::max (u, u + releaseCoefficient * (y1 - u));
        y  = y1 + attackCoefficient * (y - y1);
        return y;
    }

    [[nodiscard]] double value() const noexcept { return y; }

private:
    double aAttack = 0.0, aRelease = 0.0;
    double y1 = 0.0, y = 0.0;
};

} // namespace zygote::dsp
