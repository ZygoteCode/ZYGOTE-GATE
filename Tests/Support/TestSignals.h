#pragma once

// Small deterministic signal generators shared by the C++ tests.
#include "DSP/Core/MathUtils.h"
#include "DSP/Filters/Svf.h"

#include <cmath>
#include <random>
#include <vector>

namespace zygote::test
{
using Signal = std::vector<float>;

inline double dbAmp (double db) { return std::pow (10.0, db / 20.0); }

/** Vowel-like harmonic tone: harmonics k = 1..N below 4 kHz with amplitude 1/k, optional
    vibrato (frequency modulation) and amplitude modulation. Peak-normalised to `peakDb`. */
inline Signal vowel (double fs, double seconds, double f0, double peakDb, double vibratoHz = 0.0,
                     double vibratoDepth = 0.0, double amDepth = 0.0)
{
    const int n = (int) std::lround (seconds * fs);
    Signal s ((std::size_t) n);
    double phase = 0.0, peak = 1e-12;
    std::vector<double> tmp ((std::size_t) n);
    for (int i = 0; i < n; ++i)
    {
        const double t = i / fs;
        const double f = f0 * (1.0 + vibratoDepth * std::sin (2.0 * zygote::dsp::kPi * vibratoHz * t));
        phase += 2.0 * zygote::dsp::kPi * f / fs;
        double v = 0.0;
        for (int k = 1; k * f0 < 4000.0; ++k)
            v += std::sin (k * phase) / k;
        v *= 1.0 + amDepth * std::sin (2.0 * zygote::dsp::kPi * vibratoHz * t);
        tmp[(std::size_t) i] = v;
        peak = std::max (peak, std::abs (v));
    }
    const double g = dbAmp (peakDb) / peak;
    for (int i = 0; i < n; ++i)
        s[(std::size_t) i] = (float) (tmp[(std::size_t) i] * g);
    return s;
}

/** Band-limited Gaussian noise (two cascaded SVF band-passes), RMS-normalised to `rmsDb`. */
inline Signal bandNoise (double fs, double seconds, double centreHz, double q, double rmsDb, unsigned seed)
{
    const int n = (int) std::lround (seconds * fs);
    std::mt19937 rng (seed);
    std::normal_distribution<double> d (0.0, 1.0);
    zygote::dsp::Svf a, b;
    a.setParameters (centreHz, q, fs);
    b.setParameters (centreHz, q, fs);
    std::vector<double> tmp ((std::size_t) n);
    double sumSq = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double v = b.process (a.process (d (rng)).bpNormalised).bpNormalised;
        tmp[(std::size_t) i] = v;
        sumSq += v * v;
    }
    const double g = dbAmp (rmsDb) / std::sqrt (std::max (sumSq / n, 1e-30));
    Signal s ((std::size_t) n);
    for (int i = 0; i < n; ++i)
        s[(std::size_t) i] = (float) (tmp[(std::size_t) i] * g);
    return s;
}

/** Plosive-like pop: damped low-frequency sine burst. */
inline Signal pop (double fs, double seconds, double freqHz, double peakDb, double decaySeconds)
{
    const int n = (int) std::lround (seconds * fs);
    Signal s ((std::size_t) n);
    for (int i = 0; i < n; ++i)
    {
        const double t = i / fs;
        s[(std::size_t) i] = (float) (dbAmp (peakDb) * std::sin (2.0 * zygote::dsp::kPi * freqHz * t) * std::exp (-t / decaySeconds));
    }
    return s;
}

inline Signal silence (double fs, double seconds) { return Signal ((std::size_t) std::lround (seconds * fs), 0.0f); }

inline Signal concat (std::initializer_list<Signal> parts)
{
    Signal out;
    for (const auto& p : parts)
        out.insert (out.end(), p.begin(), p.end());
    return out;
}

/** Adds b into a starting at sample offset (a grows if needed). */
inline void mixInto (Signal& a, const Signal& b, std::size_t offset)
{
    if (a.size() < offset + b.size())
        a.resize (offset + b.size(), 0.0f);
    for (std::size_t i = 0; i < b.size(); ++i)
        a[offset + i] += b[i];
}

} // namespace zygote::test
