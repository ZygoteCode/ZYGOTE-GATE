#pragma once

#include "DSP/Core/MathUtils.h"
#include "DSP/Filters/Cheby2.h"

#include <array>
#include <cstdint>

namespace zygote::dsp
{
/** Loudness measurement after ITU-R BS.1770-5 / EBU R128 (docs/DSP_MATHEMATICS.md section 11).

    K-weighting: a high-shelf (about +4 dB above ~1.7 kHz) followed by the RLB high-pass (~38 Hz),
    derived at any sample rate from their analog parameters by the bilinear transform with
    pre-warping (at 48 kHz this reproduces the coefficients tabulated in BS.1770 to within 1e-4):
        shelf  f0 = 1681.974450955533 Hz, G = 3.999843853973347 dB, Q = 0.7071752369554196
        RLB    f0 = 38.13547087602444 Hz, Q = 0.5003270373238773
    Channel weights G_i: 1 for L, R, C; 1.41 (+1.5 dB) for surround channels; 0 for the LFE.
    Energy is accumulated in 100 ms sub-blocks (the 75 % overlap hop of the 400 ms gating block):
      momentary   L_M = -0.691 + 10 log10(mean of the last 4 sub-blocks)        (400 ms)
      short-term  L_S = -0.691 + 10 log10(mean of the last 30 sub-blocks)       (3 s)
      integrated  gated: 400 ms blocks above -70 LUFS, then above (their mean - 10 LU); kept in a
                  histogram of 0.05 LU bins (-70 to +10 LUFS), so the gated mean is exact for the
                  bin and costs O(bins) once per 100 ms, with no allocation and no history limit.
    A second, windowed gated loudness (last 10 s of blocks, same two gates) serves the
    loudness-matched bypass: it follows the program, not pauses or noise. */
class LoudnessMeter
{
public:
    static constexpr int kMaxChannels = 8;
    static constexpr int kSubBlocksShort = 30;  // 3 s
    static constexpr int kWindowBlocks = 100;   // 10 s, windowed gated loudness
    static constexpr double kAbsoluteGate = -70.0;
    static constexpr double kRelativeGate = -10.0;
    static constexpr double kHistMin = -70.0, kHistMax = 10.0, kHistStep = 0.05;
    static constexpr int kHistBins = (int) ((kHistMax - kHistMin) / kHistStep) + 1;

    void prepare (double sampleRate, int numChannels) noexcept
    {
        fs = sampleRate > 0.0 ? sampleRate : 48000.0;
        channels = std::clamp (numChannels, 1, kMaxChannels);
        subBlockLength = std::max (1, (int) std::lround (0.1 * fs));
        for (int c = 0; c < kMaxChannels; ++c)
        {
            designShelf (stage1[(std::size_t) c]);
            designHighPass (stage2[(std::size_t) c]);
        }
        setChannelWeightsForCount (channels);
        reset();
    }

    /** Weights by the JUCE channel order of the common layouts (LFE at index 3 of 5.1 / 7.1). */
    void setChannelWeightsForCount (int count) noexcept
    {
        weights.fill (1.0);
        switch (count)
        {
            case 4: weights[2] = weights[3] = 1.41; break;                 // L R Ls Rs
            case 5: weights[3] = weights[4] = 1.41; break;                 // L R C Ls Rs
            case 6: weights[3] = 0.0; weights[4] = weights[5] = 1.41; break; // L R C LFE Ls Rs
            case 7: weights[3] = weights[4] = weights[5] = weights[6] = 1.41; break; // L R C Ls Rs Lrs Rrs
            case 8: weights[3] = 0.0; for (int i = 4; i < 8; ++i) weights[(std::size_t) i] = 1.41; break;
            default: break;
        }
    }

    void reset() noexcept
    {
        for (auto& b : stage1)
            b.reset();
        for (auto& b : stage2)
            b.reset();
        resetIntegrated();
        sub.fill (0.0);
        window.fill (-200.0);
        subPos = windowPos = 0;
        subCount = 0;
        windowCount = 0;
        acc = 0.0;
        accSamples = 0;
        momentary = shortTerm = windowed = -200.0;
    }

    void resetIntegrated() noexcept
    {
        histEnergy.fill (0.0);
        histCount.fill (0);
        integrated = -200.0;
        blocksGated = 0;
    }

    /** One sample of every channel. Returns true when a 100 ms sub-block was completed (the
        loudness values were updated). */
    bool process (const double* x, int numChannels) noexcept
    {
        const int C = std::min (numChannels, channels);
        double e = 0.0;
        for (int c = 0; c < C; ++c)
        {
            const double k = stage2[(std::size_t) c].process (stage1[(std::size_t) c].process (x[c]));
            e += weights[(std::size_t) c] * k * k;
        }
        acc += e;
        if (++accSamples < subBlockLength)
            return false;
        completeSubBlock();
        return true;
    }

    [[nodiscard]] double momentaryLufs() const noexcept { return momentary; }
    [[nodiscard]] double shortTermLufs() const noexcept { return shortTerm; }
    [[nodiscard]] double integratedLufs() const noexcept { return integrated; }
    /** Gated loudness of the last 10 s (for loudness matching). */
    [[nodiscard]] double windowedLufs() const noexcept { return windowed; }

    /** Magnitude of the K-weighting at f Hz (for the tests). */
    [[nodiscard]] double kWeightingDb (double f) const noexcept
    {
        return amplitudeToDb (stage1[0].magnitudeAt (f / fs) * stage2[0].magnitudeAt (f / fs));
    }

private:
    static double toLufs (double meanEnergy) noexcept
    {
        return meanEnergy > 0.0 ? -0.691 + 10.0 * std::log10 (meanEnergy) : -200.0;
    }

    void designShelf (Biquad& b) const noexcept
    {
        // RBJ high shelf with the BS.1770 parameters (analog prototype, bilinear with pre-warping)
        const double f0 = 1681.974450955533, gDb = 3.999843853973347, q = 0.7071752369554196;
        const double k = std::tan (kPi * f0 / fs);
        const double vh = std::pow (10.0, gDb / 20.0), vb = std::pow (vh, 0.4996667741545416);
        const double a0 = 1.0 + k / q + k * k;
        b.b0 = (vh + vb * k / q + k * k) / a0;
        b.b1 = 2.0 * (k * k - vh) / a0;
        b.b2 = (vh - vb * k / q + k * k) / a0;
        b.a1 = 2.0 * (k * k - 1.0) / a0;
        b.a2 = (1.0 - k / q + k * k) / a0;
    }

    void designHighPass (Biquad& b) const noexcept
    {
        const double f0 = 38.13547087602444, q = 0.5003270373238773;
        const double k = std::tan (kPi * f0 / fs);
        const double a0 = 1.0 + k / q + k * k;
        b.b0 = 1.0;
        b.b1 = -2.0;
        b.b2 = 1.0;
        b.a1 = 2.0 * (k * k - 1.0) / a0;
        b.a2 = (1.0 - k / q + k * k) / a0;
    }

    void completeSubBlock() noexcept
    {
        sub[(std::size_t) subPos] = acc / (double) accSamples;
        subPos = (subPos + 1) % kSubBlocksShort;
        subCount = std::min (subCount + 1, kSubBlocksShort);
        acc = 0.0;
        accSamples = 0;

        auto meanOfLast = [this] (int count) {
            double s = 0.0;
            for (int i = 1; i <= count; ++i)
                s += sub[(std::size_t) ((subPos - i + kSubBlocksShort) % kSubBlocksShort)];
            return s / (double) count;
        };
        if (subCount >= 4)
        {
            const double blockEnergy = meanOfLast (4); // the 400 ms gating block ending now
            momentary = toLufs (blockEnergy);
            addGatingBlock (blockEnergy, momentary);
        }
        shortTerm = subCount >= kSubBlocksShort ? toLufs (meanOfLast (kSubBlocksShort)) : (subCount >= 4 ? toLufs (meanOfLast (subCount)) : -200.0);
    }

    void addGatingBlock (double energy, double lufs) noexcept
    {
        // integrated (histogram, whole history)
        if (lufs > kAbsoluteGate)
        {
            const int bin = std::clamp ((int) ((lufs - kHistMin) / kHistStep), 0, kHistBins - 1);
            histEnergy[(std::size_t) bin] += energy;
            ++histCount[(std::size_t) bin];
            ++blocksGated;
            integrated = gatedMean (histEnergy.data(), histCount.data());
        }
        // windowed (last 10 s)
        window[(std::size_t) windowPos] = lufs;
        windowEnergy[(std::size_t) windowPos] = energy;
        windowPos = (windowPos + 1) % kWindowBlocks;
        windowCount = std::min (windowCount + 1, kWindowBlocks);
        double sum = 0.0;
        int n = 0;
        for (int i = 0; i < windowCount; ++i)
            if (window[(std::size_t) i] > kAbsoluteGate)
            {
                sum += windowEnergy[(std::size_t) i];
                ++n;
            }
        if (n > 0)
        {
            const double relative = toLufs (sum / n) + kRelativeGate;
            double s2 = 0.0;
            int n2 = 0;
            for (int i = 0; i < windowCount; ++i)
                if (window[(std::size_t) i] > kAbsoluteGate && window[(std::size_t) i] > relative)
                {
                    s2 += windowEnergy[(std::size_t) i];
                    ++n2;
                }
            windowed = n2 > 0 ? toLufs (s2 / n2) : -200.0;
        }
        else
        {
            windowed = -200.0;
        }
    }

    [[nodiscard]] double gatedMean (const double* energy, const std::int64_t* count) const noexcept
    {
        double sum = 0.0;
        std::int64_t n = 0;
        for (int i = 0; i < kHistBins; ++i)
        {
            sum += energy[i];
            n += count[i];
        }
        if (n == 0)
            return -200.0;
        const double relative = toLufs (sum / (double) n) + kRelativeGate;
        double s2 = 0.0;
        std::int64_t n2 = 0;
        for (int i = 0; i < kHistBins; ++i)
        {
            // a bin counts when its lower edge is above the relative threshold (0.05 LU resolution)
            if (kHistMin + i * kHistStep >= relative)
            {
                s2 += energy[i];
                n2 += count[i];
            }
        }
        return n2 > 0 ? toLufs (s2 / (double) n2) : -200.0;
    }

    double fs = 48000.0;
    int channels = 2, subBlockLength = 4800;
    std::array<Biquad, kMaxChannels> stage1 {}, stage2 {};
    std::array<double, kMaxChannels> weights {};
    std::array<double, kSubBlocksShort> sub {};
    int subPos = 0, subCount = 0, accSamples = 0;
    double acc = 0.0;
    std::array<double, kHistBins> histEnergy {};
    std::array<std::int64_t, kHistBins> histCount {};
    std::int64_t blocksGated = 0;
    std::array<double, kWindowBlocks> window {}, windowEnergy {};
    int windowPos = 0, windowCount = 0;
    double momentary = -200.0, shortTerm = -200.0, integrated = -200.0, windowed = -200.0;
};

} // namespace zygote::dsp
