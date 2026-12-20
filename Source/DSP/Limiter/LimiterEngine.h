#pragma once

#include "DSP/Core/DelayLine.h"
#include "DSP/Core/OnePole.h"
#include "DSP/Filters/Polyphase.h"
#include "DSP/ZSCA/ZscaParameters.h"

#include <array>

namespace zygote::dsp
{
/** E. Limiter Engine: ceiling-safe peak / true-peak limiter with Transient-Aware Limiting
    (docs/DSP_MATHEMATICS.md section 7).

    Signal path (per channel, stereo-linked demands):
        x -> drive -> [soft clipper at M x fs, optional] -> detection -> gain computer -> link
          -> attack shaping (two lookahead paths) -> two-stage release -> gain -> safety clamp
    Detection: sample peak |x[j]|, or in true-peak mode max(|x[j]|, TP[j-1], TP[j]) where TP[j] is the
    inter-sample peak of the interval [j, j+1) estimated at max(4, M) x with parabolic refinement.
    Gain computer (dB, GR >= 0): with T_eff = min(T, C)
        hard (T_eff = C):  GR = max(0, L - C)
        soft (T_eff < C):  y = T + (C - T) tanh((L - T) / (C - T)) for L > T,  GR = L - y  (> L - C)
    Attack shaping: each path is a running maximum followed by a moving average over W + 1 samples
    (HoldAverage); with the audio delayed by W, its output is >= the demand of the output sample
    (proof in 7.3). The short path (W_s = f W) runs on demands delayed by W - W_s, so it is aligned to
    the same output sample. Any convex blend alpha GR_s + (1 - alpha) GR_l keeps the guarantee, and so
    does every later step that can only increase GR:
        release   GR_f = max(GR_att, a_f GR_f[n-1])           (dB-exponential release)
        sustained GR_s2 integrates GR_f (30 ms) and decays slowly (release x slowFactor)
        output    GR = max(GR_f, A GR_s2)                     (A = transient awareness)
    Release hold: before the release stage GR is held for H (about half the period of the lowest
    fundamental of interest, 5-15 ms by mode), so the gain does not ripple between the peaks of a
    sustained low-frequency waveform (the main source of limiter THD/IMD on bass and voices).
    Transient awareness A in [0, 1] blends in: shorter attack window and faster release for short
    high-crest events (tau_x = S(crest; 6, 12) (1 - S(duration; 5, 20 ms))), slower release for
    sustained limiting. A = 0 is a conventional single-window, single-release limiter.
    True-peak verification: applying a fast-changing gain at the base rate creates new inter-sample
    peaks (measured: up to +0.56 dB over the ceiling on white noise limited by 17 dB). A second,
    small stage therefore estimates the true peak of the limited signal again and removes the
    residual with its own provably safe lookahead path (window W_v = max(16, K_tp)); its gain
    changes are tiny, so it creates almost no new overs. With true peak off it is a pure delay.
    A final clamp at the ceiling catches only what the guarantee does not cover (parameter jumps,
    estimation error); every intervention is counted.
    Latency (constant while lookahead and oversampling are unchanged; independent of the true-peak
    and soft-clip switches): L = 2 K_os(M) + K_tp + W + K_tp + W_v. */
class LimiterEngine
{
public:
    static constexpr int kMaxChannels = 2;
    static constexpr double kMaxLookaheadS = 0.010;

    struct Config
    {
        double inputDb = 0.0;
        double thresholdDb = -1.0;
        double ceilingDb = -1.0;
        double releaseS = 0.06;
        double lookaheadS = 0.0015;
        bool truePeak = true;
        Oversampling oversampling = Oversampling::X4;
        double softClip = 0.0;
        double transient = 0.5;
        double link = 1.0;
        // strategy
        double releaseSlowFactor = 4.0;
        double releaseFastFactor = 0.35;
        double shortWindowFraction = 0.25;
        double truePeakMarginDb = 0.0;
        double releaseHoldS = 0.010;
    };

    struct Status
    {
        double grDb = 0.0;          // largest channel GR of the last sample
        double requiredDb = 0.0;    // largest raw demand (before shaping)
        double transientness = 0.0;
        long safetyClamps = 0;      // cumulative
    };

    void prepare (double sampleRate, int numChannels);
    void reset() noexcept;

    /** Applies a configuration. Latency-relevant changes (lookahead, oversampling) take effect
        immediately: call reset() around them (the processor fades the output). */
    void setConfig (const Config& c) noexcept;

    [[nodiscard]] int latencyFor (double lookaheadS, Oversampling os) const noexcept;
    [[nodiscard]] int latency() const noexcept { return currentLatency; }

    /** One sample for C channels, in place. */
    void process (double* x, int numChannels) noexcept;

    [[nodiscard]] const Status& status() const noexcept { return st; }

private:
    struct Channel
    {
        std::array<PolyphaseInterpolator, 3> up;   // M = 2, 4, 8
        std::array<PolyphaseDecimator, 3> down;
        DelayLine osBypass;                        // exact delay of the oversampler latency
        std::array<TruePeakEstimator, 2> tp;       // 4x, 8x
        DelayLine audio;                           // TP alignment + lookahead
        DelayLine grDelay;                         // short attack path alignment
        HoldAverage longPath, shortPath;
        SlidingMax releaseHold;                    // holds GR before the release (LF distortion)
        // true-peak verification stage
        std::array<TruePeakEstimator, 2> verifyTp;
        DelayLine verifyDelay;
        HoldAverage verifyPath;
        double prevTp = 0.0, grFast = 0.0, grSlow = 0.0, verifyPrevTp = 0.0, verifyGr = 0.0;
    };

    static int osIndex (Oversampling o) noexcept { return o == Oversampling::X2 ? 0 : (o == Oversampling::X4 ? 1 : 2); }
    [[nodiscard]] int tpIndex() const noexcept { return factor >= 8 ? 1 : 0; }
    static double softClipSample (double v, double clipLevel) noexcept;
    void updateReleaseCoefficients() noexcept;

    double fs = 48000.0;
    int channelsPrepared = 2;
    std::array<Channel, kMaxChannels> ch;
    Config cfg;
    int factor = 4, window = 0, shortWindow = 0, tpLatency = 0, osLatency = 0, verifyWindow = 0, currentLatency = 0;
    double drive = 1.0, driveTarget = 1.0, ceilingDb = -1.0, ceilingTarget = -1.0, thresholdDb = -1.0, thresholdTarget = -1.0;
    double aParam = 0.0, aFast = 0.0, aSlow = 0.0, aInt = 0.0, aVerify = 0.0;
    double pkEnv = 0.0, msEnv = 0.0, aPk = 0.0, aMs = 0.0;
    long grRun = 0, quietRun = 0;
    double transientness = 0.0;
    int coefCounter = 0;
    Status st;
};

} // namespace zygote::dsp
