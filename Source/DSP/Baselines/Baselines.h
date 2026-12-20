#pragma once

#include "DSP/Core/DelayLine.h"
#include "DSP/Core/OnePole.h"

#include <array>

namespace zygote::dsp
{
/** Conventional reference processors (milestone M3). They implement the textbook digital designs
    that ZYGOTE GATE is compared against in the measurement protocol (docs/MEASUREMENT_PROTOCOL.md):
    deliberately simple, linked stereo, no adaptive behaviour. Equations in DSP_MATHEMATICS.md
    section 3. All of them write the applied gain change (dB, <= 0) to gainDbOut if not null. */

//==================================================================================================
/** Classic hysteresis gate: peak (or RMS) detector, open/close thresholds, hold, one-pole gain
    ramps in the linear domain (attack towards unity, release towards the range floor). */
class BaselineGate
{
public:
    struct Settings
    {
        double thresholdDb = -50.0;
        double hysteresisDb = 6.0;
        double rangeDb = 60.0;
        double attackMs = 0.5;   // one-pole time constant
        double holdMs = 50.0;
        double releaseMs = 100.0; // one-pole time constant
        bool rms = false;
        double detectorReleaseMs = 10.0; // peak detector release / RMS window
    };

    void setSettings (const Settings& s) noexcept { settings = s; }
    void prepare (double sampleRate) noexcept
    {
        fs = sampleRate;
        reset();
    }
    void reset() noexcept
    {
        env = 0.0;
        gain = dbToAmplitude (-settings.rangeDb);
        open = false;
        holdLeft = 0;
    }

    void process (float* const* ch, int numCh, int numSamples, float* gainDbOut = nullptr) noexcept
    {
        const double aDet = onePoleCoefficient (settings.detectorReleaseMs * 1.0e-3, fs);
        const double aAtt = onePoleCoefficient (settings.attackMs * 1.0e-3, fs);
        const double aRel = onePoleCoefficient (settings.releaseMs * 1.0e-3, fs);
        const double floorGain = dbToAmplitude (-std::max (0.0, settings.rangeDb));
        const long holdSamples = (long) (settings.holdMs * 1.0e-3 * fs);
        for (int n = 0; n < numSamples; ++n)
        {
            double x = 0.0;
            for (int c = 0; c < numCh; ++c)
                x = std::max (x, settings.rms ? 2.0 * (double) ch[c][n] * ch[c][n] : std::abs ((double) ch[c][n]));
            if (settings.rms)
                env = x + aDet * (env - x);
            else
                env = std::max (x, aDet * env);
            const double level = settings.rms ? powerToDb (env) : amplitudeToDb (env);

            // Hysteresis: opens above the threshold, stays open (hold re-armed) while above the close
            // threshold, closes once the level has stayed below it for the hold time.
            if (level > settings.thresholdDb || (open && level >= settings.thresholdDb - settings.hysteresisDb))
            {
                open = true;
                holdLeft = holdSamples;
            }
            else if (holdLeft > 0)
            {
                --holdLeft;
            }
            else
            {
                open = false;
            }
            const double target = open ? 1.0 : floorGain;
            gain = target + (target > gain ? aAtt : aRel) * (gain - target);
            for (int c = 0; c < numCh; ++c)
                ch[c][n] = (float) (ch[c][n] * gain);
            if (gainDbOut != nullptr)
                gainDbOut[n] = (float) amplitudeToDb (gain);
        }
    }

private:
    Settings settings;
    double fs = 48000.0, env = 0.0, gain = 0.0;
    bool open = false;
    long holdLeft = 0;
};

//==================================================================================================
/** Classic downward expander: RMS detector (AES17 scale), static curve with ratio, quadratic soft
    knee and range limit, smooth-branching gain smoothing in dB (attack = gain recovery). */
class BaselineExpander
{
public:
    struct Settings
    {
        double thresholdDb = -45.0;
        double ratio = 2.0;
        double kneeDb = 0.0;
        double rangeDb = 40.0;
        double attackMs = 2.0;
        double releaseMs = 100.0;
        double rmsMs = 10.0;
    };

    /** Static curve: gain change (dB, <= 0) for detector level x (dB). */
    static double staticGainDb (double x, double t, double ratio, double knee, double range) noexcept
    {
        const double s = std::max (ratio, 1.0) - 1.0; // extra dB of attenuation per dB below threshold
        double g = 0.0;
        if (knee > 0.0 && x > t - 0.5 * knee && x < t + 0.5 * knee)
        {
            const double d = t + 0.5 * knee - x;
            g = -s * d * d / (2.0 * knee);
        }
        else if (x <= t - 0.5 * knee)
        {
            g = -s * (t - x);
        }
        return std::max (g, -std::max (0.0, range));
    }

    void setSettings (const Settings& s) noexcept { settings = s; }
    void prepare (double sampleRate) noexcept
    {
        fs = sampleRate;
        reset();
    }
    void reset() noexcept
    {
        ms = 0.0;
        gainDb = 0.0;
    }

    void process (float* const* ch, int numCh, int numSamples, float* gainDbOut = nullptr) noexcept
    {
        const double aRms = onePoleCoefficient (settings.rmsMs * 1.0e-3, fs);
        const double aAtt = onePoleCoefficient (settings.attackMs * 1.0e-3, fs);
        const double aRel = onePoleCoefficient (settings.releaseMs * 1.0e-3, fs);
        for (int n = 0; n < numSamples; ++n)
        {
            double p = 0.0;
            for (int c = 0; c < numCh; ++c)
                p = std::max (p, 2.0 * (double) ch[c][n] * ch[c][n]);
            ms = p + aRms * (ms - p);
            const double target = staticGainDb (powerToDb (ms), settings.thresholdDb, settings.ratio, settings.kneeDb, settings.rangeDb);
            gainDb = target + (target > gainDb ? aAtt : aRel) * (gainDb - target);
            const double g = dbToAmplitude (gainDb);
            for (int c = 0; c < numCh; ++c)
                ch[c][n] = (float) (ch[c][n] * g);
            if (gainDbOut != nullptr)
                gainDbOut[n] = (float) gainDb;
        }
    }

private:
    Settings settings;
    double fs = 48000.0, ms = 0.0, gainDb = 0.0;
};

//==================================================================================================
/** Conventional sample-peak limiters.
      Simple    - feedforward, no lookahead: GR = max(0, peak - ceiling) smoothed by one-pole attack
                  and release in dB (overshoots on fast transients by design);
      Lookahead - audio delayed by the lookahead, GR held over the lookahead (running maximum) and
                  smoothed by a one-pole attack of lookahead/3 and a one-pole release (the common
                  hold + exponential-attack design; it reaches ~95 % of the demand in time). */
class BaselineLimiter
{
public:
    enum class Type
    {
        Simple,
        Lookahead
    };

    struct Settings
    {
        Type type = Type::Lookahead;
        double ceilingDb = -1.0;
        double attackMs = 0.1;   // Simple only
        double releaseMs = 50.0;
        double lookaheadMs = 1.5; // Lookahead only
    };

    static constexpr int kMaxChannels = 2;

    void setSettings (const Settings& s) noexcept { settings = s; }
    void prepare (double sampleRate, int maxLookaheadSamples = 4096)
    {
        fs = sampleRate;
        for (auto& d : delay)
            d.prepare (maxLookaheadSamples);
        hold.prepare (maxLookaheadSamples);
        reset();
    }
    void reset() noexcept
    {
        for (auto& d : delay)
            d.reset();
        hold.reset();
        grDb = 0.0;
    }

    [[nodiscard]] int latencySamples() const noexcept
    {
        return settings.type == Type::Lookahead ? std::min (delay[0].capacity(), (int) std::lround (settings.lookaheadMs * 1.0e-3 * fs)) : 0;
    }

    void process (float* const* ch, int numCh, int numSamples, float* gainDbOut = nullptr) noexcept
    {
        const int C = std::min (numCh, kMaxChannels);
        const int la = latencySamples();
        hold.setWindow (la);
        const double aAtt = settings.type == Type::Simple ? onePoleCoefficient (settings.attackMs * 1.0e-3, fs)
                                                          : onePoleCoefficient (std::max (1, la) / (3.0 * fs), fs);
        const double aRel = onePoleCoefficient (settings.releaseMs * 1.0e-3, fs);
        for (int n = 0; n < numSamples; ++n)
        {
            double peak = 0.0;
            for (int c = 0; c < C; ++c)
                peak = std::max (peak, std::abs ((double) ch[c][n]));
            double demand = std::max (0.0, amplitudeToDb (peak) - settings.ceilingDb);
            if (settings.type == Type::Lookahead)
                demand = hold.process (demand);
            grDb = demand + (demand > grDb ? aAtt : aRel) * (grDb - demand);
            const double g = dbToAmplitude (-grDb);
            for (int c = 0; c < C; ++c)
            {
                double x = ch[c][n];
                if (settings.type == Type::Lookahead)
                {
                    delay[(std::size_t) c].push (x);
                    x = delay[(std::size_t) c].read (la);
                }
                ch[c][n] = (float) (x * g);
            }
            if (gainDbOut != nullptr)
                gainDbOut[n] = (float) -grDb;
        }
    }

private:
    Settings settings;
    double fs = 48000.0, grDb = 0.0;
    std::array<DelayLine, kMaxChannels> delay;
    SlidingMax hold;
};

} // namespace zygote::dsp
