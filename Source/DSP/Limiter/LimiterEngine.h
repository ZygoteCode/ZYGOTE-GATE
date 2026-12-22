#pragma once

#include "DSP/Core/DelayLine.h"
#include "DSP/Core/OnePole.h"
#include "DSP/Filters/Cheby2.h"
#include "DSP/Filters/Halfband.h"
#include "DSP/Filters/Polyphase.h"
#include "DSP/ZSCA/ZscaParameters.h"

#include <array>
#include <cstdint>
#include <limits>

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
    Band guard: a Chebyshev-II low-pass (-80 dB stopband) in front of the true-peak detection.
    Content near Nyquist cannot be interpolated accurately by any short filter; removing it brings
    the estimator error on broadband noise from ~1 dB to a few hundredths of a dB (measured,
    Analysis/Reports). Audio band of the true-peak chain (tpBandFor, section 7.2): the guard passes
    20.45 kHz (-0.011 dB) at every sample rate. At 44.1 kHz and below it is the 14th-order design
    stopping at 0.475 fs (v0.2); above, it stops at the lowest frequency >= 20.95 kHz that a design
    of order <= 16 reaches with a low-frequency group delay <= 12.5 us (21.35 kHz at 48 kHz, 39.2 kHz
    at 96 kHz), and the interpolators of the detection and the verification are designed for that
    band instead of for 0.465 fs (the oversampler for 20.45 kHz): wider transitions, shorter
    filters, less latency and CPU, the same accuracy. Switchable, crossfaded (10 ms). With the guard
    off nothing removes the content above the audio band, so the interpolators must cover the whole
    band again: above 44.1 kHz the processor then selects the full-band set (Config::fullBandTp, the
    v0.2 design, 0.465 fs) at the cost of its longer latency (measured: the audio-band set read
    bright broadband noise up to 0.46 dB higher than v0.2 at 96 kHz without the guard).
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
      Compact:  the limiter receives the input BEFORE the caller's downward gains (each <= 0 dB, so
                its demand is an upper bound) and shares the caller's lookahead: D >= W + 2 K_os
                (+ K_tp in true-peak mode), where the caller chooses D = max(gate lookahead, that).
                Sample peak: L = D. True peak: the verification stage runs on the final signal (after
                the caller's downward gains, whose fast ramps can create inter-sample peaks of their
                own) and adds K_v + W_v: L = D + K_v + W_v.
                Used in three steps per sample: compactInput, compactAudio, compactOutput. */
class LimiterEngine
{
public:
    static constexpr int kMaxChannels = 8; // up to 7.1
    static constexpr double kMaxLookaheadS = 0.010;
    static constexpr int kGuardOrder = 14;          // design at 44.1 kHz and below (v0.2)
    static constexpr int kGuardMaxOrder = 16;       // above 44.1 kHz
    static constexpr double kGuardAttenuationDb = 80.0;
    static constexpr double kGuardStopEdge = 0.475; // x fs, highest stop edge
    static constexpr double kTpPassEdge = 0.465;    // x fs, true-peak interpolator band edges (highest)
    static constexpr double kTpStopEdge = 0.535;
    static constexpr double kOsPassEdge = 0.45;     // x fs, oversampler pass edge (highest)
    static constexpr double kAudioBandHz = 20450.0; // guard passband edge
    static constexpr double kGuardPassDb = 0.0111;  // guard attenuation at the passband edge
    static constexpr double kGuardMinStopHz = 20947.5; // 0.475 x 44.1 kHz
    static constexpr double kGuardMaxDelayS = 12.5e-6;  // low-frequency group delay of the guard

    /** Band layout of the true-peak chain at a sample rate (docs/DSP_MATHEMATICS.md section 7.2). */
    struct TpBand
    {
        int guardOrder = kGuardOrder;
        double guardStop = kGuardStopEdge; // x fs
        double tpPass = kTpPassEdge;       // x fs (stop edge 1 - tpPass)
        double osPass = kOsPassEdge;       // x fs
    };
    static TpBand tpBandFor (double sampleRate) noexcept;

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
        bool fullBandTp = false; // true-peak interpolators for the whole band (guard off above 44.1 kHz)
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

    /** Standard: full latency. Compact: the minimum shared delay D = W + 2 K_os (+ K_tp with true
        peak); the verification stage of Compact true peak adds compactVerifyLatencyFor. fullBand:
        with the full-band true-peak interpolators (see hasFullBandSet). */
    [[nodiscard]] int latencyFor (double lookaheadS, Oversampling os, Topology t = Topology::Standard,
                                  bool compactTruePeak = false, bool fullBand = false) const noexcept;
    [[nodiscard]] int compactVerifyLatencyFor (Oversampling os, bool fullBand = false) const noexcept;
    /** True when the audio-band design differs from the full-band one (above 44.1 kHz): only then
        does Config::fullBandTp select other interpolators (and another latency). */
    [[nodiscard]] bool hasFullBandSet() const noexcept { return fullBandSet; }
    [[nodiscard]] int latency() const noexcept { return currentLatency; }
    [[nodiscard]] const TpBand& band() const noexcept { return tpBand; }
    /** 0..1: how much of the band guard is in the signal path now (crossfaded switch). */
    [[nodiscard]] double guardAmount() const noexcept { return guardMix; }

    /** Standard topology: one sample for C channels, in place. */
    void process (double* x, int numChannels) noexcept;

    /** Compact topology, step 1: drive, soft clip, detection and gain shaping of the undelayed input. */
    void compactInput (const double* x, int numChannels) noexcept;
    /** Step 2: the processed input of a channel, delayed to the output time (gain it with <= 0 dB). */
    [[nodiscard]] double compactAudio (int channel) const noexcept;
    /** Step 3: applies the limiter gain and the safety clamp in place. In true-peak mode the
        result is verified and comes out compactVerifyLatencyFor() samples later. */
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
        Cheby2Lowpass<kGuardMaxOrder / 2> guard;   // true-peak band guard
        std::array<TruePeakEstimatorHB, 4> tp;     // [audio band 4x, 8x, full band 4x, 8x] detection
        DelayLine audio;                           // TP alignment + lookahead
        DelayLine grDelay;                         // short attack path alignment
        DelayLine compactAlign;                    // Compact: GR alignment to the shared delay
        HoldAverage longPath, shortPath;
        SlidingMax releaseHold;                    // holds GR before the release (LF distortion)
        // true-peak verification stage (direct polyphase: storing the input keeps it warm, so it can
        // be skipped while the gain is exactly unity and resume instantly)
        std::array<TruePeakEstimator, 4> verifyTp; // same layout as tp
        DelayLine verifyDelay;
        HoldAverage verifyPath;
        double prevTp = 0.0, grFast = 0.0, grSlow = 0.0, verifyPrevTp = 0.0, verifyGr = 0.0;
        double clipPrev = 0.0;                     // ADAA state (previous clipper input)
        bool osRunning = false;                    // the oversampler runs only around soft clipping
        int osWarmup = 0, osIdle = 0;
        double grNow = 0.0;                        // Compact: GR for the sample at the output
        DelayLine detectTp;                        // detection TP history (verification reuse)
        long unityRun = 0;                         // samples in a row output with exactly unity gain
    };

    static int osIndex (Oversampling o) noexcept { return o == Oversampling::X2 ? 0 : (o == Oversampling::X4 ? 1 : 2); }
    [[nodiscard]] static int tpSlot (int m, bool fullBand) noexcept { return (fullBand ? 2 : 0) + (m >= 8 ? 1 : 0); }
    [[nodiscard]] int tpIndex() const noexcept { return tpSlot (factor, cfg.fullBandTp && fullBandSet); }
    void updateReleaseCoefficients() noexcept;
    void smoothParameters() noexcept;
    double inputStage (Channel& k, double x) noexcept;
    [[nodiscard]] double demandFor (double peak) const noexcept;
    double classify (const double* demand, int numChannels, double linkedPeak) noexcept;
    double releaseStage (Channel& k, double grAttack) noexcept;
    /** Step 9-10: true-peak verification of the limited signal and the safety clamp. With reuse,
        the detection estimate is reused while a channel leaves with exactly unity gain (Standard). */
    double verifyAndClamp (const double* limited, double* out, int numChannels, bool reuse) noexcept;

    double fs = 48000.0;
    int channelsPrepared = 2;
    std::array<Channel, kMaxChannels> ch;
    Config cfg;
    int factor = 4, window = 0, shortWindow = 0, tpLatency = 0, verifyTpLatency = 0, osLatency = 0, verifyWindow = 0, currentLatency = 0;
    int compactAudioDelay = 0, compactAlignDelay = 0, compactVerify = 0, osWarmupSamples = 0, osIdleSamples = 0;
    TpBand tpBand;
    bool fullBandSet = false;
    double drive = 1.0, driveTarget = 1.0, ceilingDb = -1.0, ceilingTarget = -1.0, thresholdDb = -1.0, thresholdTarget = -1.0;
    double aParam = 0.0, aFast = 0.0, aSlow = 0.0, aInt = 0.0, aVerify = 0.0;
    double pkEnv = 0.0, msEnv = 0.0, aPk = 0.0, aMs = 0.0;
    double guardMix = 1.0, guardStep = 0.0;
    // per-sample values shared by the steps
    double ceilingLin = 1.0, tEff = -1.0, margin = 0.0, softAmount = 0.0, clipLevel = 1.0, alpha = 0.0, awareness = 0.0;
    // Cached conversions (recomputed only when their input changes: bit-identical, fewer exp/log).
    // levelFloor: linear peak at or below which the gain computer gives no reduction (with a 1e-9
    // relative margin covering the rounding of log/exp), so the logarithm is skipped there.
    double cachedCeilingDb = std::numeric_limits<double>::quiet_NaN(), cachedSoftAmount = std::numeric_limits<double>::quiet_NaN();
    double cachedFloorArg = std::numeric_limits<double>::quiet_NaN(), levelFloor = 0.0;
    double coefTransientness = std::numeric_limits<double>::quiet_NaN();
    bool coefDirty = true;
    long grRun = 0, quietRun = 0;
    double transientness = 0.0;
    int coefCounter = 0;
    Status st;
};

} // namespace zygote::dsp
