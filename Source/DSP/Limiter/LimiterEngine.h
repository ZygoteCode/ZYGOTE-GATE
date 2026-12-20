#pragma once

#include "DSP/Core/DelayLine.h"
#include "DSP/Core/OnePole.h"
#include "DSP/Filters/Cheby2.h"
#include "DSP/Filters/Halfband.h"
#include "DSP/Filters/Polyphase.h"
#include "DSP/ZSCA/ZscaParameters.h"

#include <array>
#include <cstdint>

namespace zygote::dsp
{
/** E. Limiter Engine: ceiling-safe peak / true-peak limiter with Transient-Aware Limiting
    (docs/DSP_MATHEMATICS.md section 7).

    Signal path (per channel, stereo-linked demands):
        x -> drive -> [soft clipper at M x fs, ADAA, optional] -> [band guard, true-peak mode]
          -> detection -> gain computer -> link -> attack shaping (two lookahead paths)
          -> release hold -> two-stage release -> gain -> true-peak verification -> safety clamp
    Detection: sample peak |x[j]|, or in true-peak mode max(|x[j]|, TP[j-1], TP[j]) where TP[j] is the
    inter-sample peak of the interval [j, j+1) estimated at max(4, M) x with parabolic refinement.
    Band guard: a 14th-order Chebyshev-II low-pass (stopband from 0.475 fs, -80 dB) in front of the
    true-peak detection. Content between 0.475 fs and Nyquist cannot be interpolated accurately by
    any short filter; removing it brings the estimator error on broadband noise from ~1 dB to a few
    hundredths of a dB (measured, Analysis/Reports). Passband: -0.01 dB at 0.4636 fs (20.4 kHz at
    44.1 kHz); group delay at low frequencies 0.27 samples. Switchable, crossfaded (10 ms).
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
    fundamental of interest, 5-15 ms by mode or release style).
    True-peak verification: a second, small stage estimates the true peak of the limited signal again
    and removes the residual with its own provably safe lookahead path (window W_v = max(16, K_v)).
    While the limited signal leaves with exactly unity gain it is the detected signal delayed, so the
    verification reuses the detection estimate instead of interpolating again.
    A final clamp at the ceiling catches only what the guarantee does not cover; every intervention
    is counted.

    Topologies (docs/DSP_MATHEMATICS.md section 9):
      Standard: L = K_os,up + K_os,down + K_tp + W + K_v + W_v, constant while lookahead and oversampling are
                unchanged (independent of the true-peak and soft-clip switches).
      Compact:  sample peak only. The limiter receives the input BEFORE the caller's downward gains
                (each <= 0 dB, so its demand is an upper bound) and shares the caller's lookahead:
                L = D >= W + 2 K_os, where the caller chooses D = max(gate lookahead, W + 2 K_os).
                Used in three steps per sample: compactInput, compactAudio, compactOutput. */
class LimiterEngine
{
public:
    static constexpr int kMaxChannels = 8; // up to 7.1
    static constexpr double kMaxLookaheadS = 0.010;
    static constexpr int kGuardOrder = 14;
    static constexpr double kGuardAttenuationDb = 80.0;
    static constexpr double kGuardStopEdge = 0.475; // x fs
    static constexpr double kTpPassEdge = 0.465;    // x fs, true-peak interpolator band edges
    static constexpr double kTpStopEdge = 0.535;

    enum class Topology : std::uint8_t
    {
        Standard = 0,
        Compact
    };

    struct Config
    {
        double inputDb = 0.0;
        double thresholdDb = -1.0;
        double ceilingDb = -1.0;
        double releaseS = 0.06;
        double lookaheadS = 0.0015;
        bool truePeak = true;
        bool tpGuard = true;
        Oversampling oversampling = Oversampling::X4;
        double softClip = 0.0;
        double transient = 0.5;
        double link = 1.0;
        Topology topology = Topology::Standard;
        int compactDelay = 0; // Compact: total delay D (clamped to >= W + 2 K_os)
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

    /** Applies a configuration. Latency-relevant changes (lookahead, oversampling, topology,
        compact delay) take effect immediately: call reset() around them (the processor fades). */
    void setConfig (const Config& c) noexcept;

    /** Standard: full latency. Compact: the minimum D = W + 2 K_os. */
    [[nodiscard]] int latencyFor (double lookaheadS, Oversampling os, Topology t = Topology::Standard) const noexcept;
    [[nodiscard]] int latency() const noexcept { return currentLatency; }

    /** Standard topology: one sample for C channels, in place. */
    void process (double* x, int numChannels) noexcept;

    /** Compact topology, step 1: drive, soft clip, detection and gain shaping of the undelayed input. */
    void compactInput (const double* x, int numChannels) noexcept;
    /** Step 2: the processed input of a channel, delayed to the output time (gain it with <= 0 dB). */
    [[nodiscard]] double compactAudio (int channel) const noexcept;
    /** Step 3: applies the limiter gain and the safety clamp in place. */
    void compactOutput (double* y, int numChannels) noexcept;

    [[nodiscard]] const Status& status() const noexcept { return st; }

    /** Soft-clipper transfer function, its residual antiderivative and the ADAA form (exposed for
        the tests). softClipAdaa updates `prev` (the previous input). */
    static double softClipSample (double v, double clipLevel) noexcept;
    static double softClipResidualIntegral (double v, double clipLevel) noexcept;
    static double softClipAdaa (double v, double& prev, double clipLevel) noexcept;

private:
    struct Channel
    {
        std::array<HalfbandCascadeUp, 3> up;       // M = 2, 4, 8 (halfband cascades, section 7.7)
        std::array<HalfbandCascadeDown, 3> down;
        DelayLine osBypass;                        // exact delay of the oversampler latency
        Cheby2Lowpass<kGuardOrder / 2> guard;      // true-peak band guard
        std::array<TruePeakEstimatorHB, 2> tp;     // 4x, 8x detection (halfband cascades)
        DelayLine audio;                           // TP alignment + lookahead
        DelayLine grDelay;                         // short attack path alignment
        DelayLine compactAlign;                    // Compact: GR alignment to the shared delay
        HoldAverage longPath, shortPath;
        SlidingMax releaseHold;                    // holds GR before the release (LF distortion)
        // true-peak verification stage (direct polyphase: storing the input keeps it warm, so it can
        // be skipped while the gain is exactly unity and resume instantly)
        std::array<TruePeakEstimator, 2> verifyTp;
        DelayLine verifyDelay;
        HoldAverage verifyPath;
        double prevTp = 0.0, grFast = 0.0, grSlow = 0.0, verifyPrevTp = 0.0, verifyGr = 0.0;
        double clipPrev = 0.0;                     // ADAA state (previous clipper input)
        double grNow = 0.0;                        // Compact: GR for the sample at the output
        DelayLine detectTp;                        // detection TP history (verification reuse)
        long unityRun = 0;                         // samples in a row output with exactly unity gain
    };

    static int osIndex (Oversampling o) noexcept { return o == Oversampling::X2 ? 0 : (o == Oversampling::X4 ? 1 : 2); }
    [[nodiscard]] int tpIndex() const noexcept { return factor >= 8 ? 1 : 0; }
    void updateReleaseCoefficients() noexcept;
    void smoothParameters() noexcept;
    double inputStage (Channel& k, double x) noexcept;
    [[nodiscard]] double demandFor (double peak) const noexcept;
    double classify (const double* demand, int numChannels, double linkedPeak) noexcept;
    double releaseStage (Channel& k, double grAttack) noexcept;

    double fs = 48000.0;
    int channelsPrepared = 2;
    std::array<Channel, kMaxChannels> ch;
    Config cfg;
    int factor = 4, window = 0, shortWindow = 0, tpLatency = 0, verifyTpLatency = 0, osLatency = 0, verifyWindow = 0, currentLatency = 0;
    int compactAudioDelay = 0, compactAlignDelay = 0;
    double drive = 1.0, driveTarget = 1.0, ceilingDb = -1.0, ceilingTarget = -1.0, thresholdDb = -1.0, thresholdTarget = -1.0;
    double aParam = 0.0, aFast = 0.0, aSlow = 0.0, aInt = 0.0, aVerify = 0.0;
    double pkEnv = 0.0, msEnv = 0.0, aPk = 0.0, aMs = 0.0;
    double guardMix = 1.0, guardStep = 0.0;
    // per-sample values shared by the steps
    double ceilingLin = 1.0, tEff = -1.0, margin = 0.0, softAmount = 0.0, clipLevel = 1.0, alpha = 0.0, awareness = 0.0;
    long grRun = 0, quietRun = 0;
    double transientness = 0.0;
    int coefCounter = 0;
    Status st;
};

} // namespace zygote::dsp
