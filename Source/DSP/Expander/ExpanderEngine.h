#pragma once

#include "DSP/Core/OnePole.h"
#include "DSP/ZSCA/ZscaParameters.h"

namespace zygote::dsp
{
/** D. Expander Engine with Dynamic Floor Management (docs/DSP_MATHEMATICS.md section 6).

    Downward expansion: below the threshold T every dB of input level decrease gives
    R dB of output decrease, i.e. a gain change of -(R - 1)(T - x) dB, with a quadratic soft knee of
    width K centred on T (continuous value and slope at both knee edges) and a range limit:

        g(x) = 0                                   x >= T + K/2
        g(x) = -(R - 1) (T + K/2 - x)^2 / (2 K)    |x - T| < K/2
        g(x) = -(R - 1) (T - x)                    x <= T - K/2
        g    = max(g, -range)

    Characters: Custom (R, K as set), Gentle (1.5:1, K 12), Moderate (2.5:1, K 8),
    Aggressive (5:1, K 4) and Adaptive, which places the threshold at the tracked floor plus an
    offset and chooses R so that the floor itself is attenuated by the full range:
        T = F + offset,  R = clamp(1 + range / max(offset, 3), 1.2, 8),  K = 6.
    Smoothing in dB: "attack" = gain recovery (level rising), "release" = gain decrease. Adaptive
    release lengthens the release on coherent tails (tail confidence c from the signal memory):
        tau_R,eff = tau_R (1 + (k_max - 1) a c),   a = Adaptive Release amount.

    Upward mode (a separate curve, section 6.4): above T every dB of input increase gives R dB of
    output increase, mirrored knee, boost limited to min(range, 12 dB):
        g(x) = 0                                   x <= T - K/2
        g(x) = (R - 1) (x - T + K/2)^2 / (2 K)     |x - T| < K/2
        g(x) = (R - 1) (x - T)                     x >= T + K/2
    Characters: Custom (R clamped to 1..4), Gentle (1.2:1, K 12), Moderate (1.5:1, K 8),
    Aggressive (2:1, K 4), Adaptive (T = learned program level, 1.5:1, K 6). "Attack" is the boost
    increase when the level rises, "release" its return. */
class ExpanderEngine
{
public:
    struct Config
    {
        double thresholdDb = -45.0;
        double ratio = 2.0;
        double kneeDb = 6.0;
        double attackS = 0.003;
        double releaseS = 0.12;
        double rangeDb = 20.0;
        ExpanderCharacter character = ExpanderCharacter::Custom;
        double floorOffsetDb = 10.0;
        double adaptiveRelease = 0.5;
        double adaptiveReleaseMax = 3.0; // strategy
        bool upward = false;
    };

    static constexpr double kMaxUpwardBoostDb = 12.0;

    struct Curve
    {
        double thresholdDb, ratio, kneeDb;
    };

    static Curve curveFor (const Config& c, double floorDb, double programDb = -30.0) noexcept
    {
        if (c.upward)
        {
            switch (c.character)
            {
                case ExpanderCharacter::Gentle:     return { c.thresholdDb, 1.2, 12.0 };
                case ExpanderCharacter::Moderate:   return { c.thresholdDb, 1.5, 8.0 };
                case ExpanderCharacter::Aggressive: return { c.thresholdDb, 2.0, 4.0 };
                case ExpanderCharacter::Adaptive:   return { programDb, 1.5, 6.0 };
                case ExpanderCharacter::Custom:
                case ExpanderCharacter::Count:
                    break;
            }
            return { c.thresholdDb, std::clamp (c.ratio, 1.0, 4.0), std::max (0.0, c.kneeDb) };
        }
        switch (c.character)
        {
            case ExpanderCharacter::Gentle:     return { c.thresholdDb, 1.5, 12.0 };
            case ExpanderCharacter::Moderate:   return { c.thresholdDb, 2.5, 8.0 };
            case ExpanderCharacter::Aggressive: return { c.thresholdDb, 5.0, 4.0 };
            case ExpanderCharacter::Adaptive:
            {
                const double offset = std::max (c.floorOffsetDb, 3.0);
                return { floorDb + offset, std::clamp (1.0 + std::max (0.0, c.rangeDb) / offset, 1.2, 8.0), 6.0 };
            }
            case ExpanderCharacter::Custom:
            case ExpanderCharacter::Count:
                break;
        }
        return { c.thresholdDb, std::max (1.0, c.ratio), std::max (0.0, c.kneeDb) };
    }

    static double upwardGainDb (double x, const Curve& k, double rangeDb) noexcept
    {
        const double s = std::max (k.ratio, 1.0) - 1.0;
        const double half = 0.5 * k.kneeDb;
        double g = 0.0;
        if (k.kneeDb > 0.0 && x > k.thresholdDb - half && x < k.thresholdDb + half)
        {
            const double d = x - k.thresholdDb + half;
            g = s * d * d / (2.0 * k.kneeDb);
        }
        else if (x >= k.thresholdDb + half)
        {
            g = s * (x - k.thresholdDb);
        }
        return std::min (g, std::clamp (rangeDb, 0.0, kMaxUpwardBoostDb));
    }

    static double staticGainDb (double x, const Curve& k, double rangeDb) noexcept
    {
        const double s = std::max (k.ratio, 1.0) - 1.0;
        const double half = 0.5 * k.kneeDb;
        double g = 0.0;
        if (k.kneeDb > 0.0 && x > k.thresholdDb - half && x < k.thresholdDb + half)
        {
            const double d = k.thresholdDb + half - x;
            g = -s * d * d / (2.0 * k.kneeDb);
        }
        else if (x <= k.thresholdDb - half)
        {
            g = -s * (k.thresholdDb - x);
        }
        return std::max (g, -std::max (0.0, rangeDb));
    }

    void prepare (double sampleRate) noexcept
    {
        fs = sampleRate;
        reset();
    }

    void reset() noexcept
    {
        gainDb = 0.0;
        cachedAttack = cachedRelease = -1.0;
        cachedTail = -1.0;
    }

    /** Per-sample update. levelDb: detector level for the chosen mode; tail in [0, 1]. */
    double process (double levelDb, double floorDb, double tail, const Config& c, double programDb = -30.0) noexcept
    {
        const Curve k = curveFor (c, floorDb, programDb);
        const double target = c.upward ? upwardGainDb (levelDb, k, c.rangeDb) : staticGainDb (levelDb, k, c.rangeDb);
        updateCoefficients (c, tail);
        gainDb = target + (target > gainDb ? aAttack : aRelease) * (gainDb - target);
        return gainDb;
    }

    [[nodiscard]] double getGainDb() const noexcept { return gainDb; }

private:
    void updateCoefficients (const Config& c, double tail) noexcept
    {
        // Recomputed only when an input moves noticeably (exp() is not free per sample).
        if (c.attackS != cachedAttack)
        {
            cachedAttack = c.attackS;
            aAttack = onePoleCoefficient (std::max (c.attackS, 1.0e-5), fs);
        }
        if (c.releaseS != cachedRelease || std::abs (tail - cachedTail) > 0.01)
        {
            cachedRelease = c.releaseS;
            cachedTail = tail;
            const double factor = 1.0 + (std::max (1.0, c.adaptiveReleaseMax) - 1.0) * clamp01 (c.adaptiveRelease) * clamp01 (tail);
            aRelease = onePoleCoefficient (std::max (c.releaseS, 1.0e-4) * factor, fs);
        }
    }

    double fs = 48000.0;
    double gainDb = 0.0, aAttack = 0.0, aRelease = 0.0;
    double cachedAttack = -1.0, cachedRelease = -1.0, cachedTail = -1.0;
};

} // namespace zygote::dsp
