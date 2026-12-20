#pragma once

#include "DSP/Core/DelayLine.h"
#include "DSP/Expander/ExpanderEngine.h"
#include "DSP/Filters/Polyphase.h"
#include "DSP/Filters/Svf.h"
#include "DSP/Gate/GateEngine.h"
#include "DSP/Limiter/LimiterEngine.h"
#include "DSP/Meters/Telemetry.h"
#include "DSP/SignalAnalysis/SignalAnalysis.h"
#include "DSP/SignalMemory/SignalMemory.h"
#include "DSP/ZSCA/ZscaParameters.h"
#include "DSP/ZSCA/ZscaStrategy.h"

#include <array>
#include <cstdint>

namespace zygote::dsp
{
/** ZYGOTE Signal Control Architecture - top-level processor (docs/ARCHITECTURE.md section 2,
    docs/DSP_MATHEMATICS.md). Default topology:

      input gain -> sidechain (internal or external key, HPF/LPF)
                 -> A Signal Analysis -> B Signal State Memory
                 -> C Gate + D Expander gains (dB) -> F Gain Coordination
      audio      -> lookahead delay -> x 10^(g_D / 20) -> E Limiter -> output gain -> G verification

    Module switches are click-free (10 ms) and a disabled module is exactly neutral once the switch
    has settled; its analysis keeps running so that re-enabling starts from a warm state.
    Latency = gate/expander lookahead + limiter latency; it changes only with the lookahead and
    oversampling parameters (the output is faded for 5 ms around such a change).

    Real-time contract: no allocation, no locks, no I/O in process(); output independent of the
    host's block partitioning (control-rate work follows a global sample counter). */
class ZscaProcessor
{
public:
    static constexpr int kMaxChannels = 2;
    static constexpr int kControlInterval = 16;
    static constexpr double kMaxLookaheadS = 0.010;

    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    void reset() noexcept;

    /** Sets new parameter targets (RT-safe). */
    void setParameters (const ZscaParameters& parameters) noexcept;
    [[nodiscard]] const ZscaParameters& getParameters() const noexcept { return target; }

    /** In-place processing of 1 or 2 channels. sidechain may be null. If telemetry is not null it
        must hold numSamples * kTelNumColumns floats. */
    void process (float* const* channels, int numChannels, const float* const* sidechain, int numSidechainChannels,
                  int numSamples, float* telemetry = nullptr) noexcept;

    /** Latency the host should report for the current parameters (samples). */
    [[nodiscard]] int getLatencySamples() const noexcept { return targetLatency; }

    [[nodiscard]] const BlockTelemetry& getBlockTelemetry() const noexcept { return block; }
    [[nodiscard]] const SignalMemory& getSignalMemory() const noexcept { return memory; }

private:
    struct ChannelState
    {
        Svf scHpf, scLpf;
        LevelDetector detector;
        GateEngine gate;
        ExpanderEngine expander;
        DelayLine audio;     // gate/expander lookahead
        DelayLine limBypass; // limiter latency while the limiter is switched off
        DelayLine dry;       // bypass path (total latency)
        DelayLine listen;    // sidechain listen (total latency)
        TruePeakEstimator outputTp;
    };

    void controlTick() noexcept;
    void applyConfiguration (bool latencyChange) noexcept;
    void updateFilters (bool force) noexcept;
    [[nodiscard]] int gateLookaheadSamples (const ZscaParameters& p) const noexcept;

    double fs = 48000.0;
    int preparedChannels = 2;
    bool prepared = false;

    ZscaParameters target, active;
    ZscaStrategy strategy = strategyFor (ZscaMode::VocalCleanup);
    std::array<ChannelState, kMaxChannels> ch {};
    SharedAnalysis analysis;
    SignalMemory memory;
    LimiterEngine limiter;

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
    int gateLookahead = 0, limiterLatency = 0, totalLatency = 0, targetLatency = 0;
    double fade = 1.0, fadeStep = 0.0;
    bool reconfigurePending = false;

    double appliedHpf = -1.0, appliedLpf = -1.0;
    std::uint64_t sampleCounter = 0;
    BlockTelemetry block;
    long safetyBase = 0;
};

} // namespace zygote::dsp
