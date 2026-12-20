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

    double stepTowards (double v, double targetValue, double step) noexcept
    {
        return v < targetValue ? std::min (targetValue, v + step) : std::max (targetValue, v - step);
    }
} // namespace

//==================================================================================================
void ZscaProcessor::prepare (double sampleRate, int, int numChannels)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    preparedChannels = std::clamp (numChannels, 1, kMaxChannels);
    aGain = onePoleCoefficient (kGainTauS, fs);
    switchStep = 1.0 / (kSwitchS * fs);
    bypassStep = 1.0 / (kBypassS * fs);
    fadeStep = 1.0 / (kFadeS * fs);

    limiter.prepare (fs, kMaxChannels);
    const int maxGate = (int) std::ceil (kMaxLookaheadS * fs) + 2;
    const int maxLimiter = limiter.latencyFor (LimiterEngine::kMaxLookaheadS, Oversampling::X8) + 2;
    for (auto& c : ch)
    {
        c.audio.prepare (maxGate);
        c.limBypass.prepare (maxLimiter);
        c.dry.prepare (maxGate + maxLimiter);
        c.listen.prepare (maxGate + maxLimiter);
        c.gate.prepare (fs);
        c.expander.prepare (fs);
        c.outputTp.prepare (kOutputTpFactor, 60.0, 0.40, 0.60); // metering only: shorter filter
    }
    analysis.prepare (fs);
    memory.prepare (fs);
    prepared = true;
    active = target;
    applyConfiguration (true);
    reset();
}

void ZscaProcessor::reset() noexcept
{
    for (auto& c : ch)
    {
        c.scHpf.reset();
        c.scLpf.reset();
        c.detector.reset();
        c.gate.reset();
        c.expander.reset();
        c.audio.reset();
        c.limBypass.reset();
        c.dry.reset();
        c.listen.reset();
        c.outputTp.reset();
    }
    analysis.reset();
    memory.reset();
    limiter.reset();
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
    reconfigurePending = false;
    sampleCounter = 0;
    block = {};
    safetyBase = limiter.status().safetyClamps;
}

//==================================================================================================
int ZscaProcessor::gateLookaheadSamples (const ZscaParameters& p) const noexcept
{
    return std::clamp ((int) std::lround (p.lookaheadMs * 1.0e-3 * fs), 0, (int) std::ceil (kMaxLookaheadS * fs));
}

void ZscaProcessor::setParameters (const ZscaParameters& p) noexcept
{
    target = p;
    target.mode = (static_cast<int> (p.mode) < kNumModes) ? p.mode : ZscaMode::VocalCleanup;
    target.stereoLink = clamp01 (p.stereoLink);
    target.lookaheadMs = std::clamp (p.lookaheadMs, 0.0, kMaxLookaheadS * 1000.0);
    target.limiter.lookaheadMs = std::clamp (p.limiter.lookaheadMs, 0.0, LimiterEngine::kMaxLookaheadS * 1000.0);
    gInTarget = dbToAmplitude (std::clamp (p.inputGainDb, -48.0, 48.0));
    gOutTarget = dbToAmplitude (std::clamp (p.outputGainDb, -48.0, 48.0));

    if (! prepared)
    {
        active = target;
        return;
    }
    const int newLatency = gateLookaheadSamples (target)
                           + limiter.latencyFor (target.limiter.lookaheadMs * 1.0e-3, target.limiter.oversampling);
    const bool latencyChange = gateLookaheadSamples (target) != gateLookahead
                               || target.limiter.oversampling != active.limiter.oversampling
                               || newLatency != totalLatency;
    targetLatency = newLatency;
    if (latencyChange)
    {
        reconfigurePending = true; // applied at the bottom of a 5 ms fade (process)
        const auto keepLatency = active;
        active = target;
        active.lookaheadMs = keepLatency.lookaheadMs;
        active.limiter.lookaheadMs = keepLatency.limiter.lookaheadMs;
        active.limiter.oversampling = keepLatency.limiter.oversampling;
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
    const auto& s = strategy;
    for (auto& c : ch)
        c.detector.setTimes (s.peakFastReleaseMs * 1.0e-3, s.peakSlowReleaseMs * 1.0e-3, s.rmsMs * 1.0e-3, fs);

    const auto& g = active.gate;
    gateCfg.thresholdDb = std::clamp (g.thresholdDb, -120.0, 0.0);
    gateCfg.hysteresisDb = std::clamp (g.hysteresisDb, 0.0, 40.0);
    gateCfg.rangeDb = std::clamp (g.rangeDb, 0.0, 120.0);
    gateCfg.attackS = std::clamp (g.attackMs, 0.01, 1000.0) * 1.0e-3;
    gateCfg.holdS = std::clamp (g.holdMs, 0.0, 10000.0) * 1.0e-3;
    gateCfg.releaseS = std::clamp (g.releaseMs, 1.0, 20000.0) * 1.0e-3;
    gateCfg.floorTargetDb = g.floorDb;
    gateCfg.preservation = clamp01 (g.preservation);
    gateCfg.breath = clamp01 (g.breath);
    gateCfg.lookaheadS = gateLookaheadSamples (active) / fs;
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
    lc.lookaheadS = l.lookaheadMs * 1.0e-3;
    lc.truePeak = l.truePeak;
    lc.oversampling = l.oversampling;
    lc.softClip = clamp01 (l.softClip);
    lc.transient = clamp01 (l.transient);
    lc.link = clamp01 (l.link);
    lc.releaseSlowFactor = s.releaseSlowFactor;
    lc.releaseFastFactor = s.releaseFastFactor;
    lc.shortWindowFraction = s.shortWindowFraction;
    lc.truePeakMarginDb = s.truePeakMarginDb;
    lc.releaseHoldS = s.releaseHoldMs * 1.0e-3;
    limiter.setConfig (lc);

    if (latencyChange)
    {
        gateLookahead = gateLookaheadSamples (active);
        limiterLatency = limiter.latency();
        totalLatency = gateLookahead + limiterLatency;
        targetLatency = totalLatency;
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
    block = {};
    block.safetyClamps = limiter.status().safetyClamps - safetyBase;
    double sumIn = 0.0, sumOut = 0.0;

    const bool useExternal = target.sidechain == SidechainSource::External && sidechain != nullptr && numSidechainChannels > 0;
    const bool hpfOn = target.sidechainHpfHz > 20.5;
    const bool lpfOn = target.sidechainLpfHz < 19999.0;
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
                active.lookaheadMs = target.lookaheadMs;
                active.limiter.lookaheadMs = target.limiter.lookaheadMs;
                active.limiter.oversampling = target.limiter.oversampling;
                applyConfiguration (true);
                limiter.reset();
                for (auto& c : ch)
                {
                    c.audio.reset();
                    c.limBypass.reset();
                    c.dry.reset();
                    c.listen.reset();
                }
                safetyBase = limiter.status().safetyClamps;
                reconfigurePending = false;
            }
        }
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
            limiterWarmup = limiterLatency + 8;
        }
        if (limiterWarmup > 0)
            --limiterWarmup;
        limMix = stepTowards (limMix, (active.limiter.enabled && limiterWarmup == 0) ? 1.0 : 0.0, switchStep);
        if (! active.limiter.enabled && limMix <= 0.0)
            limiterRunning = false;
        bypassMix = stepTowards (bypassMix, bypassTarget, bypassStep);
        listenMix = stepTowards (listenMix, listenTarget, switchStep);

        //-- A. analysis ---------------------------------------------------------------------
        double u[kMaxChannels] {}, x[kMaxChannels] {}, s[kMaxChannels] {};
        double power = 0.0, mono = 0.0;
        for (int c = 0; c < C; ++c)
        {
            auto& k = ch[(std::size_t) c];
            u[c] = sanitise ((double) channels[c][n]);
            x[c] = u[c] * gIn;
            double key = useExternal ? sanitise ((double) sidechain[std::min (c, numSidechainChannels - 1)][n]) : x[c];
            const double hp = k.scHpf.process (key).hp;
            if (hpfOn)
                key = hp;
            const double lp = k.scLpf.process (key).lp;
            if (lpfOn)
                key = lp;
            s[c] = key;
            k.detector.process (key);
            power = std::max (power, 2.0 * key * key);
            mono += key;
        }
        mono /= C;
        const auto& f = analysis.process (power, mono);

        //-- B. memory -------------------------------------------------------------------------
        memory.process (f, memCfg);
        const double floor = memory.floor();
        const double bandSnr = memory.bandSnrDb (f);

        //-- link-blended detector levels ----------------------------------------------------------
        double pf[kMaxChannels] {}, ps[kMaxChannels] {}, rm[kMaxChannels] {};
        double pfMax = -120.0, psMax = -120.0, rmMax = -120.0;
        for (int c = 0; c < C; ++c)
        {
            pf[c] = ch[(std::size_t) c].detector.peakFastDb();
            ps[c] = ch[(std::size_t) c].detector.peakSlowDb();
            rm[c] = ch[(std::size_t) c].detector.rmsDb();
            pfMax = std::max (pfMax, pf[c]);
            psMax = std::max (psMax, ps[c]);
            rmMax = std::max (rmMax, rm[c]);
        }

        //-- C/D. gate and expander, F. coordination, audio path --------------------------------
        double z[kMaxChannels] {};
        double gateG0 = 0.0, expG0 = 0.0, downG0 = 0.0, openL0 = 0.0, closeL0 = 0.0, expL0 = 0.0;
        for (int c = 0; c < C; ++c)
        {
            auto& k = ch[(std::size_t) c];
            const double lpf = lambda * pfMax + (1.0 - lambda) * pf[c];
            const double lps = lambda * psMax + (1.0 - lambda) * ps[c];
            const double lrm = lambda * rmMax + (1.0 - lambda) * rm[c];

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

            const double gG = k.gate.process ({ openL, closeL, floor, f.decayDbPerS, bandSnr }, gateCfg);
            double gE = k.expander.process (expL, floor, memory.tail(), expCfg);

            const double gateC = gateMix * gG;
            double expC = expMix * gE;
            double gD = 0.0;
            if (active.coordination == Coordination::Serial)
            {
                gD = gateC + expC;
            }
            else
            {
                // A preserved gate tail (or hold) also protects the tail from the expander.
                if (gateMix > 0.0 && (k.gate.isPreservingTail() || k.gate.isHolding()))
                    expC *= 1.0 - strategy.tailRelief * gateCfg.preservation * gateMix;
                gD = std::min (gateC, expC);
            }

            k.audio.push (x[c]);
            z[c] = k.audio.read (gateLookahead) * dbToAmplitude (gD);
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
            block.downwardGrMax = std::max (block.downwardGrMax, (float) -gD);
        }

        //-- E. limiter ------------------------------------------------------------------------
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
        }

        //-- output, listen, bypass, G. verification -------------------------------------------
        for (int c = 0; c < C; ++c)
        {
            auto& k = ch[(std::size_t) c];
            double y = z[c] * gOut;
            k.listen.push (s[c]);
            if (listenMix > 0.0)
                y += listenMix * (k.listen.read (totalLatency) - y);
            k.dry.push (u[c]);
            if (bypassMix >= 1.0)
                y = k.dry.read (totalLatency);
            else if (bypassMix > 0.0)
                y += bypassMix * (k.dry.read (totalLatency) - y);
            y *= fade;
            channels[c][n] = (float) y;

            block.inputPeak[c] = std::max (block.inputPeak[c], (float) std::abs (u[c]));
            block.outputPeak[c] = std::max (block.outputPeak[c], (float) std::abs (y));
            block.outputTruePeak = std::max (block.outputTruePeak, (float) k.outputTp.push (y));
            if (limMix >= 1.0 && bypassMix <= 0.0 && listenMix <= 0.0 && gOutTarget <= 1.0 && std::abs (y) > ceilingLin)
                ++block.ceilingOvers;
            sumIn += u[c] * u[c];
            sumOut += y * y;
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
    block.tail = (float) memory.tail();
    block.transientness = (float) limiter.status().transientness;
    block.active = memory.isActive();
    block.safetyClamps = limiter.status().safetyClamps - safetyBase;
}

} // namespace zygote::dsp
