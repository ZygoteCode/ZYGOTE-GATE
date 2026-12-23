#include "DSP/ZSCA/ZscaProcessor.h"

#include "DSP/Core/Denormals.h"

namespace zygote::dsp
{
namespace
{
    constexpr double kButterworthQ = 0.70710678118654752440;
    constexpr double kGainTauS = 0.010;
    constexpr double kSwitchS = 0.010;
    constexpr double kBypassS = 0.020;
    constexpr double kFadeS = 0.005;
    constexpr int kOutputTpFactor = 4;
    // Voice Focus (DSP_MATHEMATICS 4.5)
    constexpr double kVoiceReliefDb = 12.0; // threshold relief at full voice evidence
    constexpr double kVoiceRaiseDb = 18.0;  // threshold raise away from voicing
    constexpr double kVoiceLo = 0.15, kVoiceHi = 0.35; // voicing above the pauses' periodicity
    constexpr double kVoiceFloorTauS = 1.0, kVoiceContextTauS = 0.30;

    double stepTowards (double v, double targetValue, double step) noexcept
    {
        return v < targetValue ? std::min (targetValue, v + step) : std::max (targetValue, v - step);
    }

    /** M = (L + R) / 2, S = (L - R) / 2 and back (L = M + S, R = M - S): exact inverse pair. With
        gains <= 1 on M and S, max(|L'|, |R'|) = |g_M M| + |g_S S| <= max(|L|, |R|). */
    void encodeMidSide (double* v) noexcept
    {
        const double m = 0.5 * (v[0] + v[1]), d = 0.5 * (v[0] - v[1]);
        v[0] = m;
        v[1] = d;
    }

    void decodeMidSide (double* v) noexcept
    {
        const double l = v[0] + v[1], r = v[0] - v[1];
        v[0] = l;
        v[1] = r;
    }
} // namespace

//==================================================================================================
void ZscaProcessor::prepare (double sampleRate, int, int numChannels)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    preparedChannels = std::clamp (numChannels, 1, kMaxChannels);
    aGain = onePoleCoefficient (kGainTauS, fs);
    aVoiceFloor = 1.0 - onePoleCoefficient (kVoiceFloorTauS, fs);
    aVoiceContext = onePoleCoefficient (kVoiceContextTauS, fs);
    switchStep = 1.0 / (kSwitchS * fs);
    bypassStep = 1.0 / (kBypassS * fs);
    fadeStep = 1.0 / (kFadeS * fs);

    limiter.prepare (fs, kMaxChannels);
    const int maxGate = (int) std::ceil (kMaxLookaheadS * fs);
    const int maxLimiter = std::max (limiter.latencyFor (LimiterEngine::kMaxLookaheadS, Oversampling::X8),
                                     limiter.latencyFor (LimiterEngine::kMaxLookaheadS, Oversampling::X8,
                                                         LimiterEngine::Topology::Standard, false, true));
    maxLatency = maxGate + maxLimiter;
    neural.prepare (fs, preparedChannels);
    const int front = neural.hasModel() ? neural.maxLatency() : 0;
    for (auto& c : ch)
    {
        c.key.prepare (front + 2);
        c.heard.prepare (front + 2);
        c.removed.prepare (front > 0 ? maxLatency + 2 : 2);
        c.audio.prepare (maxLatency + 2);
        c.limBypass.prepare (maxLimiter + 2);
        c.gainAlign.prepare (maxLatency + 2);
        c.pad.prepare (maxLatency + 2);
        c.dry.prepare (maxLatency + front + 2);
        c.listen.prepare (maxLatency + 2);
        c.gate.prepare (fs);
        c.expander.prepare (fs);
        c.outputTp.prepare (kOutputTpFactor, 60.0, 0.40); // metering only: shorter filter
    }
    preGain.prepare (maxLatency + 2);
    const auto& band = limiter.band();
    for (auto& c : ch)
    {
        c.deltaDelay.prepare (maxLimiter + 2);
        c.deltaGuard.design (band.guardOrder, LimiterEngine::kGuardAttenuationDb, band.guardStop);
    }
    outMeter.prepare (fs, preparedChannels);
    procMeter.prepare (fs, preparedChannels);
    dryMeter.prepare (fs, preparedChannels);
    analysis.prepare (fs);
    memory.prepare (fs);
    prepared = true;
    active = target;
    applyConfiguration (true);
    targetLatency = outputLatency;
    reset();
}

void ZscaProcessor::resetLatencyState() noexcept
{
    for (auto& c : ch)
    {
        c.audio.reset();
        c.limBypass.reset();
        c.gainAlign.reset();
        c.pad.reset();
        c.deltaDelay.reset();
        c.dry.reset();
        c.listen.reset();
        c.key.reset();
        c.heard.reset();
        c.removed.reset();
    }
    preGain.fill (1.0);
}

void ZscaProcessor::flush() noexcept
{
    if (! prepared)
        return;
    limiter.reset();
    neural.flush();
    resetLatencyState();
    safetyBase = limiter.status().safetyClamps;
}

void ZscaProcessor::reset() noexcept
{
    for (auto& c : ch)
    {
        c.scHpf.reset();
        c.scLpf.reset();
        c.scBell.reset();
        c.detector.reset();
        c.gate.reset();
        c.expander.reset();
        c.outputTp.reset();
        c.deltaGuard.reset();
    }
    deltaGuardRunning = false;
    voiceFloor = 0.3;
    voiceContext = 0.0;
    resetLatencyState();
    analysis.reset();
    memory.reset();
    limiter.reset();
    neural.reset();
    updateFilters (true);
    gIn = gInTarget;
    gOut = gOutTarget;
    gateMix = target.gate.enabled ? 1.0 : 0.0;
    expMix = target.expander.enabled ? 1.0 : 0.0;
    limMix = target.limiter.enabled ? 1.0 : 0.0;
    limiterRunning = target.limiter.enabled;
    limiterWarmup = 0;
    bypassMix = target.bypass ? 1.0 : 0.0;
    listenMix = target.sidechainListen ? 1.0 : 0.0;
    fade = 1.0;
    refill = 0;
    reconfigurePending = false;
    deltaMix = target.deltaListen != DeltaListen::Off ? 1.0 : 0.0;
    outMeter.reset();
    procMeter.reset();
    dryMeter.reset();
    matchGainDb = 0.0;
    matchGainTarget = matchGain = 1.0;
    sampleCounter = 0;
    block = {};
    safetyBase = limiter.status().safetyClamps;
}

//==================================================================================================
int ZscaProcessor::gateLookaheadSamples (const ZscaParameters& p) const noexcept
{
    if (p.latencyMode == LatencyMode::Zero)
        return 0;
    return std::clamp ((int) std::lround (p.lookaheadMs * 1.0e-3 * fs), 0, (int) std::ceil (kMaxLookaheadS * fs));
}

ZscaProcessor::LatencyPlan ZscaProcessor::planFor (const ZscaParameters& p) const noexcept
{
    LatencyPlan l;
    l.gateLookahead = gateLookaheadSamples (p);
    l.oversampling = p.limiter.oversampling;
    l.limiterLookaheadS = std::clamp (p.limiter.lookaheadMs, 0.0, LimiterEngine::kMaxLookaheadS * 1000.0) * 1.0e-3;
    if (p.latencyMode == LatencyMode::Zero)
    {
        l.oversampling = Oversampling::X1;
        l.limiterLookaheadS = 0.0;
    }
    l.compact = p.latencyMode != LatencyMode::Standard;
    l.compactTruePeak = p.latencyMode == LatencyMode::CompactTp;
    // With the band guard off nothing removes the content above the audio band: above 44.1 kHz the
    // true-peak chain (Standard and Compact TP) then uses its full-band interpolators (the v0.2 design).
    l.fullBandTp = limiter.hasFullBandSet() && ! p.limiter.tpGuard
                   && (p.latencyMode == LatencyMode::Standard || p.latencyMode == LatencyMode::CompactTp);
    if (l.compact)
    {
        l.limiterLatency = std::max (l.gateLookahead, limiter.latencyFor (l.limiterLookaheadS, l.oversampling,
                                                                          LimiterEngine::Topology::Compact, l.compactTruePeak,
                                                                          l.fullBandTp));
        l.compactVerify = l.compactTruePeak ? limiter.compactVerifyLatencyFor (l.oversampling, l.fullBandTp) : 0;
        l.total = l.limiterLatency + l.compactVerify;
    }
    else
    {
        l.limiterLatency = limiter.latencyFor (l.limiterLookaheadS, l.oversampling, LimiterEngine::Topology::Standard, false,
                                               l.fullBandTp);
        l.total = l.gateLookahead + l.limiterLatency;
    }
    l.neural = neural.latencyFor (p.neural);
    l.output = l.neural + (p.fixedLatency ? std::max (maxLatency, l.total) : l.total);
    return l;
}

void ZscaProcessor::keepLatencyFields (ZscaParameters& dst, const ZscaParameters& src) noexcept
{
    dst.lookaheadMs = src.lookaheadMs;
    dst.latencyMode = src.latencyMode;
    dst.fixedLatency = src.fixedLatency;
    dst.limiter.lookaheadMs = src.limiter.lookaheadMs;
    dst.limiter.oversampling = src.limiter.oversampling;
    dst.limiter.tpGuard = src.limiter.tpGuard; // selects the true-peak interpolators above 44.1 kHz
    dst.neural.mode = src.neural.mode;
    dst.neural.lookahead = src.neural.lookahead;
    dst.neural.quality = src.neural.quality;
}

ZscaParameters ZscaProcessor::allowed (const ZscaParameters& p) const noexcept
{
    auto q = p;
    q.mode = (static_cast<int> (p.mode) < kNumModes) ? p.mode : ZscaMode::VocalCleanup;
    q.latencyMode = (static_cast<int> (p.latencyMode) < static_cast<int> (LatencyMode::Count)) ? p.latencyMode : LatencyMode::Standard;
    q.stereoLink = clamp01 (p.stereoLink);
    q.lookaheadMs = std::clamp (p.lookaheadMs, 0.0, kMaxLookaheadS * 1000.0);
    q.limiter.lookaheadMs = std::clamp (p.limiter.lookaheadMs, 0.0, LimiterEngine::kMaxLookaheadS * 1000.0);
    if (static_cast<int> (p.neural.mode) >= static_cast<int> (NeuralMode::Count) || ! neural.hasModel())
        q.neural.mode = NeuralMode::Off;
    // settings that do not matter in the present mode must not cause a change of latency
    q.neural.lookahead = q.neural.mode == NeuralMode::Live ? std::clamp (p.neural.lookahead, 0, neural::kLiveOptions - 1) : 0;
    q.neural.quality = q.neural.mode == NeuralMode::Studio ? std::clamp (p.neural.quality, 0, neural::kStudioOptions - 1) : 0;
    return q;
}

void ZscaProcessor::setParameters (const ZscaParameters& p) noexcept
{
    target = allowed (p);
    gInTarget = dbToAmplitude (std::clamp (p.inputGainDb, -48.0, 48.0));
    gOutTarget = dbToAmplitude (std::clamp (p.outputGainDb, -48.0, 48.0));

    if (! prepared)
    {
        active = target;
        return;
    }
    const auto plan = planFor (target);
    const bool latencyChange = plan.gateLookahead != gateLookahead || plan.total != totalLatency || plan.output != outputLatency
                               || plan.compact != compact || plan.limiterLatency != limiterLatency
                               || plan.compactVerify != compactVerify || plan.fullBandTp != fullBandTp
                               || plan.oversampling != planFor (active).oversampling || target.neural.mode != active.neural.mode
                               || target.neural.lookahead != active.neural.lookahead || target.neural.quality != active.neural.quality;
    targetLatency = plan.output;
    if (latencyChange)
    {
        reconfigurePending = true; // applied at the bottom of a 5 ms fade (process)
        const auto keep = active;
        active = target;
        keepLatencyFields (active, keep);
        applyConfiguration (false);
    }
    else
    {
        active = target;
        applyConfiguration (false);
    }
}

void ZscaProcessor::applyConfiguration (bool latencyChange) noexcept
{
    strategy = strategyFor (active.mode);
    applyReleaseStyle (strategy, active.limiter.releaseStyle);
    const auto& s = strategy;
    const auto plan = planFor (active);
    for (auto& c : ch)
        c.detector.setTimes (s.peakFastReleaseMs * 1.0e-3, s.peakSlowReleaseMs * 1.0e-3, s.rmsMs * 1.0e-3, fs);

    const auto& g = active.gate;
    gateCfg.thresholdDb = std::clamp (g.thresholdDb, -120.0, 0.0);
    gateCfg.hysteresisDb = std::clamp (g.hysteresisDb, 0.0, 40.0);
    gateCfg.rangeDb = std::clamp (g.rangeDb, 0.0, 120.0);
    gateCfg.attackS = std::clamp (g.attackMs, 0.01, 1000.0) * 1.0e-3;
    gateCfg.holdS = std::clamp (g.holdMs, 0.0, 10000.0) * 1.0e-3;
    gateCfg.releaseS = std::clamp (g.releaseMs, 1.0, 20000.0) * 1.0e-3;
    gateCfg.floorTargetDb = g.function == GateFunction::Duck ? -120.0 : g.floorDb;
    gateCfg.preservation = clamp01 (g.preservation);
    gateCfg.breath = g.function == GateFunction::Duck ? 0.0 : clamp01 (g.breath);
    gateCfg.voiceFocus = g.function == GateFunction::Duck ? 0.0 : clamp01 (g.voiceFocus);
    gateCfg.voiceReliefDb = active.diagnostics.voiceReliefDb >= 0.0 ? active.diagnostics.voiceReliefDb : kVoiceReliefDb;
    gateCfg.voiceRaiseDb = active.diagnostics.voiceRaiseDb >= 0.0 ? active.diagnostics.voiceRaiseDb : kVoiceRaiseDb;
    gateCfg.voiceTailContext = 0.25;
    if (g.thresholdMode == ThresholdMode::Adaptive)
        gateCfg.thresholdDb = std::clamp (memory.floor() + std::clamp (g.floorOffsetDb, 0.0, 60.0), -90.0, -6.0);
    gateCfg.lookaheadS = plan.gateLookahead / fs;
    gateCfg.tailMarginDb = s.tailMarginDb;
    gateCfg.decayMinDbPerS = s.decayMinDbPerS;
    gateCfg.tailMaxS = s.tailMaxS;
    gateCfg.reopenWindowS = s.reopenWindowMs * 1.0e-3;
    gateCfg.reopenDropDb = s.reopenDropDb;
    gateCfg.gapHoldFactor = s.gapHoldFactor;

    const auto& e = active.expander;
    expCfg.thresholdDb = std::clamp (e.thresholdDb, -120.0, 0.0);
    expCfg.ratio = std::clamp (e.ratio, 1.0, 50.0);
    expCfg.kneeDb = std::clamp (e.kneeDb, 0.0, 48.0);
    expCfg.attackS = std::clamp (e.attackMs, 0.01, 1000.0) * 1.0e-3;
    expCfg.releaseS = std::clamp (e.releaseMs, 1.0, 20000.0) * 1.0e-3;
    expCfg.rangeDb = std::clamp (e.rangeDb, 0.0, 120.0);
    expCfg.character = e.character;
    expCfg.floorOffsetDb = std::clamp (e.floorOffsetDb, 1.0, 60.0);
    expCfg.adaptiveRelease = clamp01 (e.adaptiveRelease);
    expCfg.adaptiveReleaseMax = s.adaptiveReleaseMax;
    expCfg.upward = e.direction == ExpanderMode::Upward;

    memCfg.windowS = s.floorWindowS;
    memCfg.riseDbPerS = s.floorRiseDbPerS;
    memCfg.fallDbPerS = s.floorFallDbPerS;
    memCfg.belowActiveDb = s.floorBelowActiveDb;
    memCfg.decayMinDbPerS = s.decayMinDbPerS;
    memCfg.mode = active.floorMode;
    memCfg.manualFloorDb = active.floorValueDb;

    const auto& l = active.limiter;
    LimiterEngine::Config lc;
    lc.inputDb = l.inputDb;
    lc.thresholdDb = l.thresholdDb;
    lc.ceilingDb = l.ceilingDb;
    lc.releaseS = std::clamp (l.releaseMs, 0.1, 10000.0) * 1.0e-3;
    lc.lookaheadS = plan.limiterLookaheadS;
    lc.truePeak = plan.compact ? plan.compactTruePeak : l.truePeak;
    lc.tpGuard = l.tpGuard;
    lc.oversampling = plan.oversampling;
    lc.softClip = clamp01 (l.softClip);
    lc.transient = clamp01 (l.transient);
    // Compact + M/S: the demand computed on L/R bounds the output only with a full link.
    lc.link = (plan.compact && active.stereoMode == StereoMode::MidSide && preparedChannels == 2) ? 1.0 : clamp01 (l.link);
    lc.topology = plan.compact ? LimiterEngine::Topology::Compact : LimiterEngine::Topology::Standard;
    lc.compactDelay = plan.compact ? plan.limiterLatency : 0;
    lc.fullBandTp = plan.fullBandTp;
    lc.releaseSlowFactor = s.releaseSlowFactor;
    lc.releaseFastFactor = s.releaseFastFactor;
    lc.shortWindowFraction = s.shortWindowFraction;
    lc.truePeakMarginDb = s.truePeakMarginDb;
    lc.releaseHoldS = s.releaseHoldMs * 1.0e-3;
    limiter.setConfig (lc);
    neural.set (active.neural);

    if (latencyChange)
    {
        neuralLatency = plan.neural;
        compact = plan.compact;
        gateLookahead = plan.gateLookahead;
        limiterLatency = plan.limiterLatency;
        compactVerify = plan.compactVerify;
        fullBandTp = plan.fullBandTp;
        totalLatency = plan.total;
        outputLatency = plan.output;
        padDelay = std::max (0, outputLatency - neuralLatency - totalLatency);
        targetLatency = outputLatency;
    }
}

void ZscaProcessor::updateFilters (bool force) noexcept
{
    const double hpf = target.sidechainHpfHz, lpf = target.sidechainLpfHz;
    if (force || std::abs (hpf - appliedHpf) > 1.0e-3 * std::max (1.0, hpf))
    {
        for (auto& c : ch)
            c.scHpf.setParameters (std::max (hpf, 10.0), kButterworthQ, fs);
        appliedHpf = hpf;
    }
    if (force || std::abs (lpf - appliedLpf) > 1.0e-3 * std::max (1.0, lpf))
    {
        for (auto& c : ch)
            c.scLpf.setParameters (std::min (lpf, 0.45 * fs), kButterworthQ, fs);
        appliedLpf = lpf;
    }
    const double bf = std::clamp (target.sidechainBellHz, 20.0, 0.45 * fs);
    const double bg = std::clamp (target.sidechainBellDb, -30.0, 30.0);
    const double bq = std::clamp (target.sidechainBellQ, 0.1, 20.0);
    if (force || bf != appliedBellHz || bg != appliedBellDb || bq != appliedBellQ)
    {
        for (auto& c : ch)
            c.scBell.setParameters (bf, bq, bg, fs);
        appliedBellHz = bf;
        appliedBellDb = bg;
        appliedBellQ = bq;
    }
}

void ZscaProcessor::controlTick() noexcept
{
    updateFilters (false);
}

//==================================================================================================
void ZscaProcessor::process (float* const* channels, int numChannels, const float* const* sidechain,
                             int numSidechainChannels, int numSamples, float* telemetry) noexcept
{
    const int C = std::min (numChannels, kMaxChannels);
    if (numSamples <= 0 || C <= 0)
        return;

    ScopedFlushDenormals noDenormals;
    if (loudnessReset.exchange (false, std::memory_order_relaxed))
        outMeter.resetIntegrated();
    const bool metering = meteringActive.load (std::memory_order_relaxed);
    if (metering && ! meteringWasActive)
        for (auto& k : ch)
            k.outputTp.reset(); // its history is stale: restart from rest
    meteringWasActive = metering;
    block = {};
    block.safetyClamps = limiter.status().safetyClamps - safetyBase;
    double sumIn = 0.0, sumOut = 0.0;

    const bool useExternal = target.sidechain == SidechainSource::External && sidechain != nullptr && numSidechainChannels > 0;
    const bool hpfOn = target.sidechainHpfHz > 20.5;
    const bool lpfOn = target.sidechainLpfHz < 19999.0;
    const bool bellOn = std::abs (target.sidechainBellDb) > 0.01;
    if (hpfOn != keyHpfOn || lpfOn != keyLpfOn || bellOn != keyBellOn)
    {
        for (auto& k : ch)
        {
            if (hpfOn && ! keyHpfOn)
                k.scHpf.reset();
            if (lpfOn && ! keyLpfOn)
                k.scLpf.reset();
            if (bellOn && ! keyBellOn)
                k.scBell.reset();
        }
        keyHpfOn = hpfOn;
        keyLpfOn = lpfOn;
        keyBellOn = bellOn;
    }
    const bool duck = active.gate.function == GateFunction::Duck;
    const bool ms = C == 2 && active.stereoMode == StereoMode::MidSide;
    const double deltaTarget = active.deltaListen != DeltaListen::Off ? 1.0 : 0.0;
    const double allOffMatchDb = amplitudeToDb (gInTarget * gOutTarget);
    const bool adaptiveThreshold = active.gate.thresholdMode == ThresholdMode::Adaptive;
    const double lambda = target.stereoLink;
    const double bypassTarget = target.bypass ? 1.0 : 0.0;
    const double listenTarget = target.sidechainListen ? 1.0 : 0.0;
    const double ceilingLin = dbToAmplitude (target.limiter.ceilingDb + 0.001);

    for (int n = 0; n < numSamples; ++n)
    {
        if (sampleCounter % kControlInterval == 0)
            controlTick();
        ++sampleCounter;

        // Latency changes: fade out, reconfigure, fade in (no allocation, no discontinuity).
        if (reconfigurePending)
        {
            fade = std::max (0.0, fade - fadeStep);
            if (fade <= 0.0)
            {
                keepLatencyFields (active, target);
                applyConfiguration (true);
                limiter.reset();
                neural.restart();
                resetLatencyState();
                safetyBase = limiter.status().safetyClamps;
                reconfigurePending = false;
                refill = outputLatency; // silent until the emptied delay lines have sound to give
            }
        }
        else if (refill > 0)
            --refill;
        else if (fade < 1.0)
        {
            fade = std::min (1.0, fade + fadeStep);
        }

        gIn = gInTarget + aGain * (gIn - gInTarget);
        gOut = gOutTarget + aGain * (gOut - gOutTarget);
        gateMix = stepTowards (gateMix, active.gate.enabled ? 1.0 : 0.0, switchStep);
        expMix = stepTowards (expMix, active.expander.enabled ? 1.0 : 0.0, switchStep);
        // A switched-off limiter costs nothing: it is reset when switched on again and its output
        // is crossfaded in only after its delay line is full (no dip during the warm-up).
        if (active.limiter.enabled && ! limiterRunning)
        {
            limiter.reset();
            limiterRunning = true;
            limiterWarmup = limiter.latency() + 8;
        }
        if (limiterWarmup > 0)
            --limiterWarmup;
        limMix = stepTowards (limMix, (active.limiter.enabled && limiterWarmup == 0) ? 1.0 : 0.0, switchStep);
        if (! active.limiter.enabled && limMix <= 0.0)
            limiterRunning = false;
        bypassMix = stepTowards (bypassMix, bypassTarget, bypassStep);
        listenMix = stepTowards (listenMix, listenTarget, switchStep);
        deltaMix = stepTowards (deltaMix, deltaTarget, switchStep);
        matchGain = matchGainTarget + aGain * (matchGain - matchGainTarget);

        // Ceiling-safe output: the positive part of the output gain goes in front of the limiter. The
        // post gain divides by the pre gain that the sample now leaving the pipeline received.
        const double gPre = active.outputSafe ? std::max (1.0, gOut) : 1.0;
        preGain.push (gPre);
        double gPost = gOut / std::max (1.0e-9, preGain.read (totalLatency));
        if (active.outputSafe)
            gPost = std::min (gPost, 1.0);

        //-- A. analysis ---------------------------------------------------------------------
        double u[kMaxChannels] {}, x[kMaxChannels] {}, s[kMaxChannels] {}, ext[kMaxChannels] {};
        double power = 0.0, mono = 0.0;
        double cleaned[kMaxChannels] {}, taken[kMaxChannels] {};
        for (int c = 0; c < C; ++c)
            cleaned[c] = u[c] = sanitise ((double) channels[c][n]);
        //-- the neural gate, in front of everything (its latency is part of the reported one) ----------
        const bool neuralRuns = neural.isRunning() && C <= preparedChannels;
        if (neuralRuns)
        {
            neural.process (cleaned, C);
            for (int c = 0; c < C; ++c)
            {
                auto& k = ch[(std::size_t) c];
                k.heard.push (u[c]);
                taken[c] = (k.heard.read (neuralLatency) - cleaned[c]) * gIn;
            }
        }
        for (int c = 0; c < C; ++c)
            x[c] = cleaned[c] * gIn;
        if (ms && neuralRuns)
            encodeMidSide (taken);
        if (ms)
            encodeMidSide (x);
        if (useExternal)
        {
            if (numSidechainChannels >= C)
            {
                for (int c = 0; c < C; ++c)
                    ext[c] = sanitise ((double) sidechain[c][n]);
                if (ms)
                    encodeMidSide (ext);
            }
            else
            {
                double m = 0.0; // fewer key channels than the bus: a mono key for every channel
                for (int c = 0; c < numSidechainChannels; ++c)
                    m += sanitise ((double) sidechain[c][n]);
                m /= numSidechainChannels;
                for (int c = 0; c < C; ++c)
                    ext[c] = (ms && c == 1) ? 0.0 : m;
            }
            if (neuralLatency > 0) // the key waits as long as the neural gate keeps the main signal
                for (int c = 0; c < C; ++c)
                {
                    ch[(std::size_t) c].key.push (ext[c]);
                    ext[c] = ch[(std::size_t) c].key.read (neuralLatency);
                }
        }
        for (int c = 0; c < C; ++c)
        {
            auto& k = ch[(std::size_t) c];
            double key = useExternal ? ext[c] : x[c];
            // Key filters run only while switched on (they shape the detector, never the audio; a
            // filter switched on starts from a cleared state).
            if (hpfOn)
                key = k.scHpf.process (key).hp;
            if (lpfOn)
                key = k.scLpf.process (key).lp;
            if (bellOn)
                key = k.scBell.process (key);
            s[c] = key;
            k.detector.process (key);
            power = std::max (power, 2.0 * key * key);
            mono += key;
        }
        mono = ms ? s[0] : mono / C; // the bands analyse the mid signal
        const auto& f = analysis.process (power, mono);

        //-- B. memory -------------------------------------------------------------------------
        memory.process (f, memCfg);
        const double floor = memory.floor();
        const double bandSnr = memory.bandSnrDb (f);
        // Breath and consonant cues (DSP_MATHEMATICS 4.3): spectral balance and HF onsets.
        const double aboveFloor = f.shortTermDb - floor;
        double breathCue = smoothstep (aboveFloor, 4.0, 9.0) * smoothstep (f.tiltDb, -20.0, -10.0);
        double consonantCue = smoothstep (f.hfOnsetDb, 3.0, 9.0) * smoothstep (f.bandDb[2] - memory.bandFloor (2), 10.0, 18.0);
        if (! active.diagnostics.consonantCue)
            consonantCue = 0.0;
        const bool legacyBreath = ! active.diagnostics.spectralBreathCue;
        if (adaptiveThreshold)
            gateCfg.thresholdDb = std::clamp (floor + active.gate.floorOffsetDb, -90.0, -6.0);

        //-- B2. voice evidence (Voice Focus, DSP_MATHEMATICS 4.5): fast periodicity of the mid band
        // above the periodicity the pauses have (noise, hum), with mid-band energy above its floor;
        // the context remembers voicing for a few hundred ms. Computed only while Voice Focus is on.
        double voice = 0.0;
        if (gateCfg.voiceFocus > 0.0)
        {
            if (! memory.isActive())
                voiceFloor += aVoiceFloor * (f.voicing - voiceFloor);
            voice = smoothstep (f.voicing - voiceFloor, kVoiceLo, kVoiceHi)
                    * smoothstep (f.bandDb[1] - memory.bandFloor (1), 0.0, 6.0);
            if (neuralRuns && ! useExternal) // the network knows better, and up to 85 ms in advance
                voice = (double) neural.voice();
            voiceContext = std::max (neuralRuns && ! useExternal ? (double) neural.voiceSoon() : voice, voiceContext * aVoiceContext);
        }

        //-- link-blended detector levels ----------------------------------------------------------
        // With a full link only the largest level of each detector is used: one logarithm each
        // (the conversions are monotonic, so this is the largest of the per-channel dB values).
        double pf[kMaxChannels] {}, ps[kMaxChannels] {}, rm[kMaxChannels] {};
        double pfMax = -120.0, psMax = -120.0, rmMax = -120.0;
        if (lambda >= 1.0)
        {
            double a = 0.0, b = 0.0, m = 0.0;
            for (int c = 0; c < C; ++c)
            {
                const auto& d = ch[(std::size_t) c].detector;
                a = std::max (a, d.peakFast());
                b = std::max (b, d.peakSlow());
                m = std::max (m, d.meanSquare());
            }
            pfMax = std::max (pfMax, amplitudeToDb (a));
            psMax = std::max (psMax, amplitudeToDb (b));
            rmMax = std::max (rmMax, powerToDb (m));
        }
        else
        {
            for (int c = 0; c < C; ++c)
            {
                pf[c] = ch[(std::size_t) c].detector.peakFastDb();
                ps[c] = ch[(std::size_t) c].detector.peakSlowDb();
                rm[c] = ch[(std::size_t) c].detector.rmsDb();
                pfMax = std::max (pfMax, pf[c]);
                psMax = std::max (psMax, ps[c]);
                rmMax = std::max (rmMax, rm[c]);
            }
        }

        //-- C/D. gate and expander, F. coordination, audio path --------------------------------
        const bool gateRunning = active.gate.enabled || gateMix > 0.0;
        const bool expanderRunning = active.expander.enabled || expMix > 0.0;
        double z[kMaxChannels] {}, gdAligned[kMaxChannels] {}, xin[kMaxChannels] {}, dDown[kMaxChannels] {};
        double gateG0 = 0.0, expG0 = 0.0, downG0 = 0.0, openL0 = 0.0, closeL0 = 0.0, expL0 = 0.0;
        for (int c = 0; c < C; ++c)
        {
            auto& k = ch[(std::size_t) c];
            // (full link: exactly the largest level; 1 * x + 0 * y == x for the finite levels here)
            const double lpf = lambda >= 1.0 ? pfMax : lambda * pfMax + (1.0 - lambda) * pf[c];
            const double lps = lambda >= 1.0 ? psMax : lambda * psMax + (1.0 - lambda) * ps[c];
            const double lrm = lambda >= 1.0 ? rmMax : lambda * rmMax + (1.0 - lambda) * rm[c];

            double openL = lpf, closeL = lpf;
            switch (active.gate.detector)
            {
                case DetectorMode::Rms:    openL = closeL = lrm; break;
                case DetectorMode::Hybrid: openL = lpf; closeL = lps; break;
                case DetectorMode::Peak:
                case DetectorMode::Count:  break;
            }
            double expL = lrm;
            if (active.expander.detector == DetectorMode::Peak)
                expL = lpf;
            else if (active.expander.detector == DetectorMode::Hybrid)
                expL = std::max (lrm, lpf - 6.0);

            if (legacyBreath)
                breathCue = smoothstep (closeL - floor, 6.0, 12.0);
            // A switched-off module whose crossfade has settled is not computed (its output would
            // be multiplied by 0); it resumes from its last state when switched on again.
            double gG = 0.0;
            if (gateRunning)
            {
                gG = k.gate.process ({ openL, closeL, floor, f.decayDbPerS, bandSnr, breathCue, consonantCue, voice, voiceContext }, gateCfg);
                if (duck)
                    gG = -gateCfg.rangeDb - gG; // inverse gate: attenuated while the key is above the threshold
                block.chatter = std::max (block.chatter, (float) k.gate.chatter());
            }
            const double gE = expanderRunning ? k.expander.process (expL, floor, memory.tail(), expCfg, memory.activeLevel()) : 0.0;

            const double gateC = gateMix * gG;
            double expC = expMix * gE;
            double gD = 0.0;
            if (expCfg.upward || active.coordination == Coordination::Serial)
            {
                gD = gateC + expC; // an upward boost (>= 0) is independent of the gate's attenuation
            }
            else
            {
                // A preserved gate tail (or hold) also protects the tail from the expander.
                if (gateMix > 0.0 && (k.gate.isPreservingTail() || k.gate.isHolding()))
                    expC *= 1.0 - strategy.tailRelief * gateCfg.preservation * gateMix;
                gD = std::min (gateC, expC);
            }

            // Compact: an upward boost is applied in front of the shared delay (without lookahead
            // alignment), so the limiter's demand still bounds the output; only gains <= 0 dB are
            // applied after the delay.
            double gDown = gD, boost = 0.0;
            if (compact && expCfg.upward)
            {
                gDown = std::min (0.0, gateC);
                boost = std::max (0.0, expC);
            }
            const double xp = x[c] * gPre * (boost > 0.0 ? dbToAmplitude (boost) : 1.0);
            k.audio.push (xp);
            if (compact)
            {
                // Compact: one shared delay D; the downward gain (computed for the sample La behind
                // the input) is delayed by D - La, the limiter sees the input before it.
                k.gainAlign.push (gDown);
                gdAligned[c] = k.gainAlign.read (limiterLatency - gateLookahead);
                const double xa = k.audio.read (limiterLatency);
                z[c] = xa * dbToAmplitude (gdAligned[c]);
                dDown[c] = xa - z[c];
                xin[c] = xp;
            }
            else
            {
                const double xa = k.audio.read (gateLookahead);
                z[c] = gD == 0.0 ? xa : xa * dbToAmplitude (gD);
                dDown[c] = xa - z[c];
            }
            if (neuralRuns)
            {
                k.removed.push (taken[c] * gPre);
                dDown[c] += k.removed.read (compact ? limiterLatency : gateLookahead);
            }
            if (c == 0)
            {
                gateG0 = gateC;
                expG0 = expC;
                downG0 = gD;
                openL0 = openL;
                closeL0 = closeL;
                expL0 = expL;
            }
            block.gateGrMax = std::max (block.gateGrMax, (float) -gateC);
            block.expanderGrMax = std::max (block.expanderGrMax, (float) -expC);
            block.expanderBoostMax = std::max (block.expanderBoostMax, (float) expC);
            block.downwardGrMax = std::max (block.downwardGrMax, (float) -gD);
        }

        //-- E. limiter (always on left/right) ---------------------------------------------------
        if (ms)
        {
            decodeMidSide (z);
            decodeMidSide (dDown);
        }
        double dLim[kMaxChannels] {};
        // Delta listen of the limiter in true-peak mode: the reference goes through the band guard
        // too (started with the delta's 10 ms fade-in, whose first milliseconds hide the guard's
        // start from rest).
        const double guardAmount = limiterRunning ? limiter.guardAmount() : 0.0;
        const bool deltaGuard = deltaMix > 0.0 && guardAmount > 0.0;
        if (deltaGuard && ! deltaGuardRunning)
            for (auto& k : ch)
                k.deltaGuard.reset();
        deltaGuardRunning = deltaGuard;
        auto limiterReference = [&] (int c, double free) noexcept
        {
            if (! deltaGuard)
                return free;
            const double g = ch[(std::size_t) c].deltaGuard.process (free);
            return free + guardAmount * (g - free);
        };
        if (compact)
        {
            // Compact TP: the limiter output is verified and leaves compactVerify samples after the
            // shared delay; the limiter-free path and the downward delta are delayed to match.
            double lim[kMaxChannels] {}, zb[kMaxChannels] {};
            for (int c = 0; c < C; ++c)
            {
                if (compactVerify > 0)
                {
                    auto& k = ch[(std::size_t) c];
                    k.limBypass.push (z[c]);
                    z[c] = k.limBypass.read (compactVerify);
                    k.deltaDelay.push (dDown[c]);
                    dDown[c] = k.deltaDelay.read (compactVerify);
                }
                zb[c] = z[c];
                lim[c] = z[c];
            }
            if (limiterRunning)
            {
                if (ms)
                    decodeMidSide (xin);
                limiter.compactInput (xin, C);
                for (int c = 0; c < C; ++c)
                    lim[c] = limiter.compactAudio (c);
                if (ms)
                    encodeMidSide (lim);
                for (int c = 0; c < C; ++c)
                    lim[c] *= dbToAmplitude (gdAligned[c]);
                if (ms)
                    decodeMidSide (lim);
                limiter.compactOutput (lim, C);
            }
            for (int c = 0; c < C; ++c)
            {
                // zb: the limiter-free signal at the output time
                z[c] = limMix >= 1.0 ? lim[c] : (limMix <= 0.0 ? zb[c] : zb[c] + limMix * (lim[c] - zb[c]));
                dLim[c] = limiterReference (c, zb[c]) - z[c];
            }
        }
        else
        {
            double lim[kMaxChannels] {};
            for (int c = 0; c < C; ++c)
                lim[c] = z[c];
            if (limiterRunning)
                limiter.process (lim, C);
            for (int c = 0; c < C; ++c)
            {
                auto& k = ch[(std::size_t) c];
                k.limBypass.push (z[c]);
                const double bypassed = k.limBypass.read (limiterLatency);
                z[c] = limMix >= 1.0 ? lim[c] : (limMix <= 0.0 ? bypassed : bypassed + limMix * (lim[c] - bypassed));
                dLim[c] = limiterReference (c, bypassed) - z[c];
                k.deltaDelay.push (dDown[c]);
                dDown[c] = k.deltaDelay.read (limiterLatency); // aligned to the limiter output
            }
        }

        //-- output, listen, bypass, G. verification -------------------------------------------
        const bool ceilingApplies = limMix >= 1.0 && bypassMix <= 0.0 && listenMix <= 0.0 && deltaMix <= 0.0 && fade >= 1.0
                                    && (active.outputSafe || gOutTarget <= 1.0);
        double processed[kMaxChannels] {}, outFinal[kMaxChannels] {};
        double lis[kMaxChannels] {};
        for (int c = 0; c < C; ++c)
        {
            ch[(std::size_t) c].listen.push (s[c]);
            lis[c] = ch[(std::size_t) c].listen.read (outputLatency - neuralLatency);
        }
        if (ms)
            decodeMidSide (lis);
        for (int c = 0; c < C; ++c)
        {
            auto& k = ch[(std::size_t) c];
            double y = z[c] * gPost;
            processed[c] = y;
            if (ceilingApplies && std::abs (y) > ceilingLin)
                ++block.ceilingOvers; // checked before the fixed-latency pad (a pure delay)
            if (deltaMix > 0.0)
            {
                const double delta = active.deltaListen == DeltaListen::Downward ? dDown[c]
                                   : active.deltaListen == DeltaListen::Limiter  ? dLim[c]
                                                                                 : dDown[c] + dLim[c];
                y += deltaMix * (delta * gPost - y);
            }
            if (padDelay > 0)
            {
                k.pad.push (y);
                y = k.pad.read (padDelay);
            }
            if (listenMix > 0.0)
                y += listenMix * (lis[c] - y);
            k.dry.push (u[c]);
            if (bypassMix > 0.0)
            {
                const double dry = k.dry.read (outputLatency) * (active.loudnessMatch ? matchGain : 1.0);
                y = bypassMix >= 1.0 ? dry : y + bypassMix * (dry - y);
            }
            y *= fade;
            outFinal[c] = y;
            channels[c][n] = (float) y;

            block.inputPeak[c] = std::max (block.inputPeak[c], (float) std::abs (u[c]));
            block.outputPeak[c] = std::max (block.outputPeak[c], (float) std::abs (y));
            // display only: skipped while nobody looks; the refinement only where it can raise
            // the block's maximum (the same maximum, fewer divisions)
            if (metering)
                block.outputTruePeak = std::max (block.outputTruePeak, (float) k.outputTp.pushAbove (y, (double) block.outputTruePeak));
            sumIn += u[c] * u[c];
            sumOut += y * y;
        }

        // Loudness: output meter; processed and dry for the loudness-matched bypass (both meters
        // complete their 100 ms sub-blocks on the same sample).
        outMeter.process (outFinal, C);
        if (! gateRunning && ! expanderRunning && ! limiterRunning && ! neuralRuns)
        {
            // Nothing is processed: the processed signal is the input times the gains, so the match
            // gain is known exactly and the two matching meters are not needed.
            matchGainDb = allOffMatchDb;
            matchGainTarget = gInTarget * gOutTarget;
        }
        else
        {
            dryMeter.process (u, C);
            if (procMeter.process (processed, C))
            {
                const double lp = procMeter.windowedLufs(), ld = dryMeter.windowedLufs();
                if (lp > LoudnessMeter::kAbsoluteGate && ld > LoudnessMeter::kAbsoluteGate)
                {
                    matchGainDb += 0.1 * (std::clamp (lp - ld, -24.0, 24.0) - matchGainDb); // ~1 s smoothing
                    matchGainTarget = dbToAmplitude (matchGainDb);
                }
            }
        }

        const auto& ls = limiter.status();
        block.limiterGrMax = std::max (block.limiterGrMax, (float) (limMix * ls.grDb));
        if (telemetry != nullptr)
        {
            float* r = telemetry + (std::size_t) n * kTelNumColumns;
            r[kTelGateGain]        = (float) gateG0;
            r[kTelExpanderGain]    = (float) expG0;
            r[kTelDownwardGain]    = (float) downG0;
            r[kTelLimiterGr]       = (float) (limMix * ls.grDb);
            r[kTelGateState]       = (float) static_cast<int> (ch[0].gate.getState());
            r[kTelFloor]           = (float) floor;
            r[kTelFloorConfidence] = (float) memory.confidence();
            r[kTelActivity]        = memory.isActive() ? 1.0f : 0.0f;
            r[kTelTail]            = (float) memory.tail();
            r[kTelOpenLevel]       = (float) openL0;
            r[kTelCloseLevel]      = (float) closeL0;
            r[kTelExpanderLevel]   = (float) expL0;
            r[kTelLimiterDemand]   = (float) ls.requiredDb;
            r[kTelTransientness]   = (float) ls.transientness;
            r[kTelDecaySlope]      = (float) f.decayDbPerS;
            r[kTelBandSnr]         = (float) bandSnr;
            r[kTelBreathCue]       = (float) breathCue;
            r[kTelConsonantCue]    = (float) consonantCue;
            r[kTelGateThreshold]   = (float) gateCfg.thresholdDb;
            r[kTelHarmonicity]     = (float) f.harmonicity;
            r[kTelStationary]      = (float) memory.stationaryTime();
            r[kTelVoice]           = (float) voice;
            r[kTelVoicing]         = (float) f.voicing;
            r[kTelNeuralVoice]     = neuralRuns ? neural.voice() : 0.0f;
        }
        block.gateOpenDb = (float) openL0;
        block.expanderLevelDb = (float) expL0;
    }

    const double denom = (double) numSamples * C;
    block.inputRmsDb = (float) powerToDb (sumIn / denom);
    block.outputRmsDb = (float) powerToDb (sumOut / denom);
    block.gateState = static_cast<int> (ch[0].gate.getState());
    block.holdProgress = (float) ch[0].gate.holdProgress();
    block.floorDb = (float) memory.floor();
    block.floorConfidence = (float) memory.confidence();
    block.floorLearning = memory.isLearning();
    block.tail = (float) memory.tail();
    block.transientness = (float) limiter.status().transientness;
    block.active = memory.isActive();
    block.gateThresholdDb = (float) gateCfg.thresholdDb;
    block.safetyClamps = limiter.status().safetyClamps - safetyBase;
    block.neuralActive = neural.isRunning();
    if (block.neuralActive)
    {
        block.neuralVoice = neural.voice();
        block.neuralBreath = neural.breath();
        for (std::size_t b = 0; b < block.neuralGainDb.size(); ++b)
            block.neuralGainDb[b] = neural.bandGains()[b] * 8.68588963806503655f; // 20 / ln 10
    }
}

} // namespace zygote::dsp
