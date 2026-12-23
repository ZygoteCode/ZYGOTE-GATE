#pragma once

#include "DSP/Core/DelayLine.h"
#include "DSP/Expander/ExpanderEngine.h"
#include "DSP/Filters/Polyphase.h"
#include "DSP/Filters/Svf.h"
#include "DSP/Gate/GateEngine.h"
#include "DSP/Limiter/LimiterEngine.h"
#include "DSP/Meters/Loudness.h"
#include "DSP/Meters/Telemetry.h"
#include "DSP/Neural/NeuralStage.h"
#include "DSP/SignalAnalysis/SignalAnalysis.h"
#include "DSP/SignalMemory/SignalMemory.h"
#include "DSP/ZSCA/ZscaParameters.h"
#include "DSP/ZSCA/ZscaStrategy.h"

#include <array>
#include <atomic>
#include <cstdint>

namespace zygote::dsp
{
/** ZYGOTE Signal Control Architecture - top-level processor (docs/ARCHITECTURE.md section 2,
    docs/DSP_MATHEMATICS.md). Default topology:

      [neural gate, optional: a stage of its own in front of everything, with its own latency]
      input gain -> sidechain (internal or external key, HPF/LPF)
                 -> A Signal Analysis -> B Signal State Memory
                 -> C Gate + D Expander gains (dB) -> F Gain Coordination
      audio      -> lookahead delay -> x 10^(g_D / 20) -> E Limiter -> output gain -> G verification

    Module switches are click-free (10 ms) and a disabled module is exactly neutral once the switch
    has settled; its analysis keeps running so that re-enabling starts from a warm state.
    Latency (docs/DSP_MATHEMATICS.md section 9):
      Standard  gate/expander lookahead + limiter latency;
      Compact   max(lookahead, W + 2 K_os): the sample-peak limiter shares the lookahead delay;
      Compact TP  max(lookahead, W + 2 K_os + K_tp) + K_v + W_v: the same with true-peak detection
                and a verification of the final signal;
      Zero      no lookahead, sample peak, 1x: 0 samples;
      fixed     optionally the largest possible latency is always reported (the difference is a
                pure delay at the output), so the host never has to re-align the session.
    It changes only with the lookahead, oversampling and latency parameters and with the mode and the
    latency of the neural gate (the output is muted around such a change: a 5 ms fade, the new latency, a 5 ms fade). The latency of the
    neural gate is added to all of them, also to the fixed one, which therefore stays what it was without it.
    Ceiling-safe output: the positive part of the output gain is applied before the limiter (the
    rest after it, compensated for the pipeline delay), so output gain can never push the output
    past the ceiling.

    Real-time contract: no allocation, no locks, no I/O in process(); output independent of the
    host's block partitioning (control-rate work follows a global sample counter). */
class ZscaProcessor
{
public:
    static constexpr int kMaxChannels = 8; // mono, stereo and surround up to 7.1
    static constexpr int kControlInterval = 16;
    static constexpr double kMaxLookaheadS = 0.010;

    /** The network of the neural gate, or null. Call it before prepare(), never while audio runs. */
    void setNeuralModel (std::shared_ptr<const NeuralModel> model) { neural.setModel (std::move (model)); }
    [[nodiscard]] bool hasNeuralModel() const noexcept { return neural.hasModel(); }

    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    void reset() noexcept;
    /** The transport stopped: the delay lines are emptied, so that nothing of the old position sounds after the next start. Levels, noise floors
        and the memory of the neural gate stay. */
    void flush() noexcept;

    /** Sets new parameter targets (RT-safe). */
    void setParameters (const ZscaParameters& parameters) noexcept;
    [[nodiscard]] const ZscaParameters& getParameters() const noexcept { return target; }

    /** In-place processing of 1 to 8 channels. sidechain may be null; a sidechain with fewer
        channels than the main bus is used as a mono key (average). In M/S stereo mode (two
        channels) detection and the downward gains work on mid and side. If telemetry is not null it
        must hold numSamples * kTelNumColumns floats. */
    void process (float* const* channels, int numChannels, const float* const* sidechain, int numSidechainChannels,
                  int numSamples, float* telemetry = nullptr) noexcept;

    /** Latency the host should report for the current parameters (samples). */
    [[nodiscard]] int getLatencySamples() const noexcept { return targetLatency; }
    /** The same for parameters that have not been set yet (0 before prepare()). It changes nothing: any thread may ask while audio runs. */
    [[nodiscard]] int latencyFor (const ZscaParameters& p) const noexcept { return prepared ? planFor (allowed (p)).output : 0; }
    /** Largest latency any parameter combination can have at the prepared sample rate. */
    [[nodiscard]] int getMaxLatencySamples() const noexcept { return maxLatency + (neural.hasModel() ? neural.maxLatency() : 0); }

    [[nodiscard]] const BlockTelemetry& getBlockTelemetry() const noexcept { return block; }

    /** Output loudness (LUFS, BS.1770) and the current loudness-match gain of the bypass. */
    struct Loudness
    {
        double momentary = -200.0, shortTerm = -200.0, integrated = -200.0, matchGainDb = 0.0;
    };
    [[nodiscard]] Loudness getLoudness() const noexcept
    {
        return { outMeter.momentaryLufs(), outMeter.shortTermLufs(), outMeter.integratedLufs(), matchGainDb };
    }
    /** Restarts the integrated loudness at the next block (any thread). */
    void requestLoudnessReset() noexcept { loudnessReset.store (true, std::memory_order_relaxed); }
    /** Display-only metering (the output true-peak meter) runs only while someone looks at it (the
        plugin clears it while its editor is closed); default on. Any thread. */
    void setMeteringActive (bool on) noexcept { meteringActive.store (on, std::memory_order_relaxed); }
    [[nodiscard]] const SignalMemory& getSignalMemory() const noexcept { return memory; }

private:
    struct ChannelState
    {
        Svf scHpf, scLpf;
        Bell scBell;
        LevelDetector detector;
        GateEngine gate;
        ExpanderEngine expander;
        DelayLine audio;     // gate/expander lookahead (Compact: the shared delay)
        DelayLine limBypass; // limiter latency while the limiter is switched off
        DelayLine gainAlign; // Compact: downward gain delayed to the shared delay
        DelayLine pad;       // fixed latency: output padding
        DelayLine deltaDelay;// delta listen: downward delta aligned to the limiter output
        DelayLine dry;       // bypass path (output latency)
        DelayLine listen;    // sidechain listen (output latency)
        DelayLine key;       // external key, delayed by the neural gate in front of the main signal
        DelayLine heard;     // delta listen of the neural gate: its input, delayed like its output
        DelayLine removed;   // what it took away, aligned to the downward delta
        TruePeakEstimatorHB outputTp;
        // delta listen of the limiter: the limiter-free reference through the same band guard, so
        // the delta holds what the limiter does to the signal and not the guard's phase response
        Cheby2Lowpass<LimiterEngine::kGuardMaxOrder / 2> deltaGuard;
    };

    /** Latency layout of a parameter set. */
    struct LatencyPlan
    {
        bool compact = false;
        bool compactTruePeak = false;
        int gateLookahead = 0;   // samples
        int limiterLatency = 0;  // Standard: limiter latency; Compact: the shared delay D
        int compactVerify = 0;   // Compact TP: verification stage after the shared delay
        bool fullBandTp = false; // guard off above 44.1 kHz: full-band true-peak interpolators (more latency)
        int total = 0;           // processing latency
        int neural = 0;          // latency of the neural gate, in front of everything else
        int output = 0;          // reported latency (neural + total, or neural + the maximum with fixed latency)
        Oversampling oversampling = Oversampling::X1;
        double limiterLookaheadS = 0.0;
    };

    /** Parameters within their limits; neural settings that do not matter in the present mode at their first value. */
    [[nodiscard]] ZscaParameters allowed (const ZscaParameters& p) const noexcept;
    void controlTick() noexcept;
    void applyConfiguration (bool latencyChange) noexcept;
    void updateFilters (bool force) noexcept;
    [[nodiscard]] int gateLookaheadSamples (const ZscaParameters& p) const noexcept;
    [[nodiscard]] LatencyPlan planFor (const ZscaParameters& p) const noexcept;
    static void keepLatencyFields (ZscaParameters& dst, const ZscaParameters& src) noexcept;
    void resetLatencyState() noexcept;

    double fs = 48000.0;
    int preparedChannels = 2;
    bool prepared = false;

    ZscaParameters target, active;
    ZscaStrategy strategy = strategyFor (ZscaMode::VocalCleanup);
    std::array<ChannelState, kMaxChannels> ch {};
    SharedAnalysis analysis;
    SignalMemory memory;
    LimiterEngine limiter;
    NeuralStage neural;

    GateEngine::Config gateCfg;
    ExpanderEngine::Config expCfg;
    SignalMemory::Settings memCfg;

    // Smoothed gains and switches.
    double gIn = 1.0, gOut = 1.0, gInTarget = 1.0, gOutTarget = 1.0, aGain = 0.0;
    double gateMix = 1.0, expMix = 0.0, limMix = 1.0, switchStep = 0.0;
    double bypassMix = 0.0, bypassStep = 0.0;
    double listenMix = 0.0;
    bool limiterRunning = true;
    int limiterWarmup = 0;

    // Latency management.
    int gateLookahead = 0, limiterLatency = 0, totalLatency = 0, targetLatency = 0, compactVerify = 0;
    int outputLatency = 0, padDelay = 0, maxLatency = 0, neuralLatency = 0;
    bool compact = false;
    bool fullBandTp = false;
    double fade = 1.0, fadeStep = 0.0;
    bool reconfigurePending = false;
    int refill = 0; // samples until the delay lines that a change of latency emptied are full again
    DelayLine preGain;   // ceiling-safe output: pre-limiter gain history (compensation)

    // Loudness: output meter, and the processed / dry pair of the loudness-matched bypass.
    LoudnessMeter outMeter, procMeter, dryMeter;
    double matchGainDb = 0.0, matchGainTarget = 1.0, matchGain = 1.0;
    std::atomic<bool> loudnessReset { false };
    std::atomic<bool> meteringActive { true };
    bool meteringWasActive = true;
    double deltaMix = 0.0;
    bool deltaGuardRunning = false;

    // Voice Focus (DSP_MATHEMATICS 4.5): periodicity of the pauses, and the recent voicing
    double voiceFloor = 0.3, voiceContext = 0.0, aVoiceFloor = 0.0, aVoiceContext = 0.0;

    double appliedHpf = -1.0, appliedLpf = -1.0, appliedBellHz = -1.0, appliedBellDb = -100.0, appliedBellQ = -1.0;
    bool keyHpfOn = false, keyLpfOn = false, keyBellOn = false;
    std::uint64_t sampleCounter = 0;
    BlockTelemetry block;
    long safetyBase = 0;
};

} // namespace zygote::dsp
