#include "DSP/Limiter/LimiterEngine.h"

namespace zygote::dsp
{
namespace
{
    constexpr int kFactors[3] = { 2, 4, 8 };
    constexpr double kOsAttenuationDb = 90.0;
    constexpr double kTpAttenuationDb = 80.0;
    constexpr double kSoftKnee = 0.6;      // soft clipper: linear up to 60 % of the clip level
    constexpr double kRoundingGuardDb = 1.0e-6; // covers log/exp and running-sum rounding (inaudible)
    constexpr double kGuardSwitchS = 0.010;
    constexpr double kAdaaEpsilon = 1.0e-7;
} // namespace

void LimiterEngine::prepare (double sampleRate, int numChannels)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    channelsPrepared = std::clamp (numChannels, 1, kMaxChannels);
    const int maxWindow = (int) std::ceil (kMaxLookaheadS * fs) + 2;
    int maxOs = 0;
    for (auto& c : ch)
    {
        for (int i = 0; i < 3; ++i)
        {
            c.up[(std::size_t) i].prepare (kFactors[i], kOsAttenuationDb, 0.45);
            c.down[(std::size_t) i].prepare (kFactors[i], kOsAttenuationDb, 0.45);
            maxOs = std::max (maxOs, c.up[(std::size_t) i].latency() + c.down[(std::size_t) i].latency());
        }
        c.osBypass.prepare (maxOs + 2);
        c.guard.design (kGuardOrder, kGuardAttenuationDb, kGuardStopEdge);
        c.tp[0].prepare (4, kTpAttenuationDb, kTpPassEdge);
        c.tp[1].prepare (8, kTpAttenuationDb, kTpPassEdge);
        c.verifyTp[0].prepare (4, kTpAttenuationDb, kTpPassEdge, kTpStopEdge);
        c.verifyTp[1].prepare (8, kTpAttenuationDb, kTpPassEdge, kTpStopEdge);
        const int maxTp = std::max (c.tp[0].latency(), c.tp[1].latency());
        const int maxTpV = std::max (c.verifyTp[0].latency(), c.verifyTp[1].latency());
        c.audio.prepare (maxWindow + maxTp + 2);
        c.grDelay.prepare (maxWindow + 2);
        c.compactAlign.prepare (maxWindow + 2);
        c.longPath.prepare (maxWindow);
        c.shortPath.prepare (maxWindow);
        c.releaseHold.prepare ((int) std::ceil (0.050 * fs) + 2);
        c.verifyDelay.prepare (2 * maxTpV + 18);
        c.verifyPath.prepare (maxTpV + 18);
        c.detectTp.prepare (maxWindow + maxTpV + 2);
    }
    aParam = onePoleCoefficient (0.010, fs);
    aInt = onePoleCoefficient (0.030, fs);
    aPk = onePoleCoefficient (0.001, fs);
    aMs = onePoleCoefficient (0.020, fs);
    aVerify = onePoleCoefficient (0.020, fs);
    guardStep = 1.0 / (kGuardSwitchS * fs);
    setConfig (cfg);
    reset();
}

void LimiterEngine::reset() noexcept
{
    for (auto& c : ch)
    {
        for (auto& u : c.up)
            u.reset();
        for (auto& d : c.down)
            d.reset();
        c.osBypass.reset();
        c.guard.reset();
        for (auto& t : c.tp)
            t.reset();
        c.audio.reset();
        c.grDelay.reset();
        c.compactAlign.reset();
        c.longPath.reset();
        c.shortPath.reset();
        c.releaseHold.reset();
        for (auto& t : c.verifyTp)
            t.reset();
        c.verifyDelay.reset();
        c.verifyPath.reset();
        c.detectTp.reset();
        c.unityRun = 0;
        c.prevTp = c.grFast = c.grSlow = c.verifyPrevTp = c.verifyGr = c.clipPrev = c.grNow = 0.0;
    }
    pkEnv = msEnv = 0.0;
    grRun = quietRun = 0;
    transientness = 0.0;
    coefCounter = 0;
    drive = driveTarget;
    ceilingDb = ceilingTarget;
    thresholdDb = thresholdTarget;
    guardMix = (cfg.truePeak && cfg.tpGuard && cfg.topology == Topology::Standard) ? 1.0 : 0.0;
    updateReleaseCoefficients();
}

int LimiterEngine::latencyFor (double lookaheadS, Oversampling os, Topology t) const noexcept
{
    const int m = oversamplingFactor (os);
    const int w = std::clamp ((int) std::lround (lookaheadS * fs), 0, (int) std::ceil (kMaxLookaheadS * fs));
    const int osLat = (m > 1) ? ch[0].up[(std::size_t) osIndex (os)].latency() + ch[0].down[(std::size_t) osIndex (os)].latency() : 0;
    if (t == Topology::Compact)
        return osLat + w;
    const int tpLat = ch[0].tp[m >= 8 ? 1 : 0].latency();
    const int tpvLat = ch[0].verifyTp[m >= 8 ? 1 : 0].latency();
    return osLat + tpLat + w + tpvLat + std::max (16, tpvLat);
}

void LimiterEngine::setConfig (const Config& c) noexcept
{
    cfg = c;
    if (cfg.topology == Topology::Compact)
        cfg.truePeak = false; // sample peak only
    factor = oversamplingFactor (cfg.oversampling);
    window = std::clamp ((int) std::lround (cfg.lookaheadS * fs), 0, (int) std::ceil (kMaxLookaheadS * fs));
    shortWindow = std::clamp ((int) std::lround (window * cfg.shortWindowFraction), std::min (window, 1), window);
    tpLatency = ch[0].tp[(std::size_t) tpIndex()].latency();
    verifyTpLatency = ch[0].verifyTp[(std::size_t) tpIndex()].latency();
    osLatency = (factor > 1) ? ch[0].up[(std::size_t) osIndex (cfg.oversampling)].latency() + ch[0].down[(std::size_t) osIndex (cfg.oversampling)].latency() : 0;
    verifyWindow = std::max (16, verifyTpLatency);
    if (cfg.topology == Topology::Compact)
    {
        const int maxD = (int) std::ceil (kMaxLookaheadS * fs) + osLatency;
        const int d = std::clamp (cfg.compactDelay, osLatency + window, std::max (osLatency + window, maxD));
        compactAudioDelay = d - osLatency;
        compactAlignDelay = d - osLatency - window;
        currentLatency = d;
    }
    else
    {
        compactAudioDelay = compactAlignDelay = 0;
        currentLatency = osLatency + tpLatency + window + verifyTpLatency + verifyWindow;
    }
    const int hold = std::clamp ((int) std::lround (cfg.releaseHoldS * fs), 0, (int) std::ceil (0.050 * fs));
    for (auto& k : ch)
    {
        k.longPath.setWindow (window);
        k.shortPath.setWindow (shortWindow);
        k.releaseHold.setWindow (hold);
        k.verifyPath.setWindow (verifyWindow);
    }
    driveTarget = dbToAmplitude (std::clamp (cfg.inputDb, -24.0, 36.0));
    ceilingTarget = std::clamp (cfg.ceilingDb, -60.0, 0.0);
    thresholdTarget = std::clamp (cfg.thresholdDb, -60.0, 0.0);
}

void LimiterEngine::updateReleaseCoefficients() noexcept
{
    const double a = clamp01 (cfg.transient);
    const double rel = std::max (cfg.releaseS, 1.0e-4);
    const double fast = rel * (1.0 - (1.0 - std::clamp (cfg.releaseFastFactor, 0.05, 1.0)) * a * transientness);
    aFast = onePoleCoefficient (fast, fs);
    aSlow = onePoleCoefficient (rel * std::max (1.0, cfg.releaseSlowFactor), fs);
}

//==================================================================================================
double LimiterEngine::softClipSample (double v, double clipLevel) noexcept
{
    const double u = std::abs (v) / clipLevel;
    if (u <= kSoftKnee)
        return v;
    const double y = (u >= 2.0 - kSoftKnee) ? 1.0 : u - (u - kSoftKnee) * (u - kSoftKnee) / (4.0 * (1.0 - kSoftKnee));
    return std::copysign (y * clipLevel, v);
}

double LimiterEngine::softClipResidualIntegral (double v, double c) noexcept
{
    // R(v) = integral_0^v (f(s) - s) ds, even in v (docs/DSP_MATHEMATICS.md section 7.6).
    const double a = std::abs (v);
    const double knee = kSoftKnee * c, top = (2.0 - kSoftKnee) * c, w = 1.0 - kSoftKnee;
    if (a <= knee)
        return 0.0;
    if (a < top)
    {
        const double e = a - knee;
        return -e * e * e / (12.0 * w * c);
    }
    return -(2.0 / 3.0) * w * w * c * c + c * (a - top) - 0.5 * (a * a - top * top);
}

double LimiterEngine::softClipAdaa (double v, double& prev, double c) noexcept
{
    // First-order antiderivative anti-aliasing applied to the distortion residual r = f(v) - v only:
    // y = v + (R(v) - R(v1)) / (v - v1). The linear part passes unfiltered and without delay; the
    // residual (all the harmonics) is anti-aliased (Parker et al., DAFx 2016, applied to the residual).
    const double v1 = prev;
    prev = v;
    const double knee = kSoftKnee * c;
    if (std::abs (v) <= knee && std::abs (v1) <= knee)
        return v;
    const double dv = v - v1;
    double r;
    if (std::abs (dv) > kAdaaEpsilon * std::max (1.0, c))
    {
        r = (softClipResidualIntegral (v, c) - softClipResidualIntegral (v1, c)) / dv;
    }
    else
    {
        const double m = 0.5 * (v + v1);
        r = softClipSample (m, c) - m;
    }
    return v + r;
}

//==================================================================================================
void LimiterEngine::smoothParameters() noexcept
{
    drive = driveTarget + aParam * (drive - driveTarget);
    ceilingDb = ceilingTarget + aParam * (ceilingDb - ceilingTarget);
    thresholdDb = thresholdTarget + aParam * (thresholdDb - thresholdTarget);
    ceilingLin = dbToAmplitude (ceilingDb);
    tEff = std::min (thresholdDb, ceilingDb);
    margin = cfg.truePeak ? std::max (0.0, cfg.truePeakMarginDb) : 0.0;
    softAmount = clamp01 (cfg.softClip);
    clipLevel = ceilingLin * dbToAmplitude ((1.0 - softAmount) * 6.0);
    const double guardTarget = (cfg.truePeak && cfg.tpGuard) ? 1.0 : 0.0;
    guardMix = guardMix < guardTarget ? std::min (guardTarget, guardMix + guardStep) : std::max (guardTarget, guardMix - guardStep);
}

double LimiterEngine::inputStage (Channel& k, double x) noexcept
{
    // 1-2. drive and the (oversampled) soft clipper
    double v = x * drive;
    if (factor > 1)
    {
        const int oi = osIndex (cfg.oversampling);
        k.osBypass.push (v);
        // The oversampler always runs, so that switching the soft clipper on starts from warm filters;
        // with the clipper off the exact delay is used (no passband ripple).
        double hi[8], up[8];
        k.up[(std::size_t) oi].process (v, up);
        for (int r = 0; r < factor; ++r)
        {
            const double s = up[r];
            if (softAmount > 0.0)
            {
                hi[r] = softClipAdaa (s, k.clipPrev, clipLevel);
            }
            else
            {
                hi[r] = s;
                k.clipPrev = s;
            }
        }
        const double filtered = k.down[(std::size_t) oi].process (hi);
        v = softAmount > 0.0 ? filtered : k.osBypass.read (osLatency);
    }
    else if (softAmount > 0.0)
    {
        v = softClipAdaa (v, k.clipPrev, clipLevel);
    }
    else
    {
        k.clipPrev = v;
    }

    // band guard (true-peak mode): always running so that switching it is a plain crossfade
    const double guarded = k.guard.process (v);
    if (guardMix >= 1.0)
        v = guarded;
    else if (guardMix > 0.0)
        v += guardMix * (guarded - v);
    return v;
}

double LimiterEngine::demandFor (double peak) const noexcept
{
    // 4. gain computer
    const double l = amplitudeToDb (peak) + margin;
    double gr = 0.0;
    if (l > tEff)
    {
        if (ceilingDb - tEff < 1.0e-6)
            gr = l - ceilingDb;
        else
            gr = l - (tEff + (ceilingDb - tEff) * std::tanh ((l - tEff) / (ceilingDb - tEff)));
    }
    return gr > 0.0 ? gr + kRoundingGuardDb : 0.0;
}

double LimiterEngine::classify (const double* demand, int numChannels, double linkedPeak) noexcept
{
    // Transient classifier on the linked limiter input: crest factor and demand duration.
    pkEnv = std::max (linkedPeak, aPk * pkEnv);
    const double p2 = 2.0 * linkedPeak * linkedPeak;
    msEnv = p2 + aMs * (msEnv - p2);
    double maxDemand = 0.0;
    for (int c = 0; c < numChannels; ++c)
        maxDemand = std::max (maxDemand, demand[c]);
    if (maxDemand > 0.1)
    {
        ++grRun;
        quietRun = 0;
    }
    else if (++quietRun > (long) (0.005 * fs))
    {
        grRun = 0;
    }
    const double crest = amplitudeToDb (pkEnv) - powerToDb (msEnv) + 3.0103; // peak re RMS of the same scale
    transientness = smoothstep (crest, 6.0, 12.0) * (1.0 - smoothstep ((double) grRun / fs * 1000.0, 5.0, 20.0));
    if (++coefCounter >= 16)
    {
        coefCounter = 0;
        updateReleaseCoefficients();
    }
    awareness = clamp01 (cfg.transient);
    alpha = awareness * transientness;
    return maxDemand;
}

double LimiterEngine::releaseStage (Channel& k, double grAttack) noexcept
{
    const double grHeld = k.releaseHold.process (grAttack); // >= grAttack: the guarantee holds
    k.grFast = std::max (grHeld, aFast * k.grFast);
    if (k.grFast > k.grSlow)
        k.grSlow = k.grFast + aInt * (k.grSlow - k.grFast);
    else
        k.grSlow *= aSlow;
    return std::max (k.grFast, awareness * k.grSlow);
}

//==================================================================================================
void LimiterEngine::process (double* x, int numChannels) noexcept
{
    const int C = std::min (numChannels, kMaxChannels);
    smoothParameters();

    double demand[kMaxChannels] {};
    double linkedPeak = 0.0;
    for (int c = 0; c < C; ++c)
    {
        auto& k = ch[(std::size_t) c];
        const double v = inputStage (k, x[c]);
        linkedPeak = std::max (linkedPeak, std::abs (v));

        // 3. detection, aligned to the sample K_tp in the past
        k.audio.push (v);
        const double xj = k.audio.read (tpLatency);
        double p = std::abs (xj);
        if (cfg.truePeak)
        {
            const double tp = k.tp[(std::size_t) tpIndex()].push (v);
            p = std::max ({ p, tp, k.prevTp });
            k.prevTp = tp;
            k.detectTp.push (tp);
        }
        else
        {
            k.tp[(std::size_t) tpIndex()].pushOnly (v); // keep the filter warm, skip the estimate
            k.prevTp = 0.0;
            k.detectTp.push (0.0);
        }
        demand[c] = demandFor (p);
    }
    const double maxDemand = classify (demand, C, linkedPeak);

    // 5-8. link, attack shaping, release hold, release, gain
    double grMax = 0.0, limited[kMaxChannels] {};
    const double lambda = clamp01 (cfg.link);
    for (int c = 0; c < C; ++c)
    {
        auto& k = ch[(std::size_t) c];
        const double d = lambda * maxDemand + (1.0 - lambda) * demand[c];
        const double grLong = k.longPath.process (d);
        k.grDelay.push (d);
        const double grShort = k.shortPath.process (k.grDelay.read (window - shortWindow));
        const double gr = releaseStage (k, alpha * grShort + (1.0 - alpha) * grLong);
        limited[c] = k.audio.read (tpLatency + window) * dbToAmplitude (-gr);
        k.unityRun = (gr == 0.0) ? k.unityRun + 1 : 0;
        grMax = std::max (grMax, gr);
    }

    // 9. true-peak verification of the limited signal (pure delay when true peak is off)
    double verifyDemand[kMaxChannels] {}, verifyMax = 0.0;
    for (int c = 0; c < C; ++c)
    {
        auto& k = ch[(std::size_t) c];
        k.verifyDelay.push (limited[c]);
        if (cfg.truePeak)
        {
            // While the last 2 K_v + 1 samples left with exactly unity gain, the limited signal is the
            // detected signal delayed by K_tp + W, so the interval the verification estimates now was
            // estimated by the detection K_v + W samples ago: reuse that value (an estimate of the
            // same interval of the same signal) instead of interpolating again.
            double tp;
            if (k.unityRun > 2L * verifyTpLatency + 2)
            {
                k.verifyTp[(std::size_t) tpIndex()].pushOnly (limited[c]);
                tp = k.detectTp.read (verifyTpLatency + window); // same interval of the same signal
            }
            else
            {
                tp = k.verifyTp[(std::size_t) tpIndex()].push (limited[c]);
            }
            const double p = std::max ({ std::abs (k.verifyDelay.read (verifyTpLatency)), tp, k.verifyPrevTp });
            k.verifyPrevTp = tp;
            verifyDemand[c] = p > ceilingLin ? amplitudeToDb (p) - ceilingDb + kRoundingGuardDb : 0.0;
        }
        else
        {
            k.verifyTp[(std::size_t) tpIndex()].pushOnly (limited[c]);
            k.verifyPrevTp = 0.0;
        }
        verifyMax = std::max (verifyMax, verifyDemand[c]);
    }
    for (int c = 0; c < C; ++c)
    {
        auto& k = ch[(std::size_t) c];
        const double d = lambda * verifyMax + (1.0 - lambda) * verifyDemand[c];
        k.verifyGr = std::max (k.verifyPath.process (d), aVerify * k.verifyGr);
        double y = k.verifyDelay.read (verifyTpLatency + verifyWindow);
        if (k.verifyGr > 0.0)
            y *= dbToAmplitude (-k.verifyGr);

        // 10. safety clamp (counted: it should never act)
        if (std::abs (y) > ceilingLin)
        {
            y = std::copysign (ceilingLin, y);
            ++st.safetyClamps;
        }
        x[c] = y;
        grMax = std::max (grMax, k.verifyGr);
    }
    st.grDb = grMax;
    st.requiredDb = maxDemand;
    st.transientness = transientness;
}

//==================================================================================================
void LimiterEngine::compactInput (const double* x, int numChannels) noexcept
{
    const int C = std::min (numChannels, kMaxChannels);
    smoothParameters();

    double demand[kMaxChannels] {};
    double linkedPeak = 0.0;
    for (int c = 0; c < C; ++c)
    {
        auto& k = ch[(std::size_t) c];
        const double v = inputStage (k, x[c]);
        linkedPeak = std::max (linkedPeak, std::abs (v));
        k.audio.push (v);
        demand[c] = demandFor (std::abs (v)); // sample peak of the sample W + align samples ahead
    }
    const double maxDemand = classify (demand, C, linkedPeak);

    double grMax = 0.0;
    const double lambda = clamp01 (cfg.link);
    for (int c = 0; c < C; ++c)
    {
        auto& k = ch[(std::size_t) c];
        const double d = lambda * maxDemand + (1.0 - lambda) * demand[c];
        const double grLong = k.longPath.process (d);
        k.grDelay.push (d);
        const double grShort = k.shortPath.process (k.grDelay.read (window - shortWindow));
        // the shaped demand is aligned to the sample W in the past; the output sample is
        // compactAudioDelay = W + align in the past
        k.compactAlign.push (alpha * grShort + (1.0 - alpha) * grLong);
        k.grNow = releaseStage (k, k.compactAlign.read (compactAlignDelay));
        grMax = std::max (grMax, k.grNow);
    }
    st.grDb = grMax;
    st.requiredDb = maxDemand;
    st.transientness = transientness;
}

double LimiterEngine::compactAudio (int channel) const noexcept
{
    return ch[(std::size_t) std::clamp (channel, 0, kMaxChannels - 1)].audio.read (compactAudioDelay);
}

void LimiterEngine::compactOutput (double* y, int numChannels) noexcept
{
    const int C = std::min (numChannels, kMaxChannels);
    for (int c = 0; c < C; ++c)
    {
        auto& k = ch[(std::size_t) c];
        double v = y[c];
        if (k.grNow > 0.0)
            v *= dbToAmplitude (-k.grNow);
        if (std::abs (v) > ceilingLin)
        {
            v = std::copysign (ceilingLin, v);
            ++st.safetyClamps;
        }
        y[c] = v;
    }
}

} // namespace zygote::dsp
