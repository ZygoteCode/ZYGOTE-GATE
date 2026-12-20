#pragma once

#include <algorithm>
#include <cmath>
#include <numbers>

/*  Numeric conventions (see docs/DSP_MATHEMATICS.md, section 0)
    - All detector and smoother state is double precision; audio buffers stay float.
    - Power levels:     L = 10 log10(max(e, 1e-12))   -> floor -120 dB
    - Amplitude levels: L = 20 log10(max(|a|, 1e-6))  -> floor -120 dB
    - Gain reduction (GR) is expressed in dB and is >= 0 for attenuation.                         */

namespace zygote::dsp
{
inline constexpr double kPi           = std::numbers::pi;
inline constexpr double kMinPower     = 1.0e-12;
inline constexpr double kMinAmplitude = 1.0e-6;
inline constexpr double kFloorDb      = -120.0;
inline constexpr double kDbToNeper    = 0.11512925464970228420; // ln(10) / 20

[[nodiscard]] inline double powerToDb (double power) noexcept
{
    return 10.0 * std::log10 (std::max (power, kMinPower));
}

[[nodiscard]] inline double amplitudeToDb (double amplitude) noexcept
{
    return 20.0 * std::log10 (std::max (std::abs (amplitude), kMinAmplitude));
}

[[nodiscard]] inline double dbToAmplitude (double db) noexcept
{
    return std::exp (db * kDbToNeper);
}

[[nodiscard]] inline double dbToPower (double db) noexcept
{
    return std::exp (db * 2.0 * kDbToNeper);
}

template <typename T>
[[nodiscard]] constexpr T clamp01 (T x) noexcept
{
    return std::clamp (x, T (0), T (1));
}

/** Smoothstep confidence map used by every AVDA detector:
    S(x; lo, hi) = 0 for x <= lo, 1 for x >= hi, t^2 (3 - 2t) with t = (x - lo) / (hi - lo) between.
    Monotone, bounded in [0, 1] and C1-continuous, so confidences never jump. */
[[nodiscard]] inline double smoothstep (double x, double lo, double hi) noexcept
{
    if (! (hi > lo))
        return x >= hi ? 1.0 : 0.0;

    const double t = clamp01 ((x - lo) / (hi - lo));
    return t * t * (3.0 - 2.0 * t);
}

/** Replaces NaN / infinity by zero. Used on detector inputs so that a single corrupt host sample
    cannot poison recursive state. */
[[nodiscard]] inline double sanitise (double x) noexcept
{
    return std::isfinite (x) ? x : 0.0;
}

} // namespace zygote::dsp
