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
    constexpr double kGuardStepHz = 25.0;
    /** The detection (halfband cascade) and the verification (direct polyphase) interpolators differ
        slightly in their passbands: on a steady signal held exactly at the ceiling by the detection,
        the verification can read a tiny over that is only estimator noise. Correcting it modulated
        every peak of steady tones (measured, v0.2.0 at 48 kHz: 3rd harmonic at -149 dB for 300 Hz;
        the first v0.3 build: -122 dB at 100 Hz). Apparent overs below 5e-5 (0.0004 dB) are not
        corrected. Measured tolerance sweep (0, 5e-5, 1e-4, 2e-4, 4e-4): 5e-5 is the smallest that
        removes the modulation (worst THD under limiting -151.9 dB, 100 Hz-3 kHz, 44.1/48/96 kHz),
        and with it the worst true peak on the stress signals is exactly the one without tolerance. */
    constexpr double kVerifyTolerance = 5.0e-5;

    /** Verification window W_v = max(16, K_v): the correction ramp spans at least the half-length
        of the interpolation kernel. (Tried: 16 at every rate leaves the stress signals unchanged but
        lets dense noise limited by 9 dB overshoot by 0.14 dB at 48 kHz: the faster ramps create
        inter-sample peaks of their own.) */
    int verifyWindowFor (int verifyKernel) noexcept { return std::max (16, verifyKernel); }
} // namespace

LimiterEngine::TpBand LimiterEngine::tpBandFor (double sampleRate) noexcept
{
    TpBand b;
    if (! (sampleRate > 0.0) || kGuardMinStopHz >= kGuardStopEdge * sampleRate - 1.0e-6)
        return b; // 44.1 kHz and below: the v0.2 design (bit-identical)
    // Chebyshev-II order for the passband edge (kGuardPassDb) and the stop edge (-80 dB), bilinear
    // prewarping: N = acosh(sqrt((10^(As/10) - 1) / (10^(Ap/10) - 1))) / acosh(tan(pi S/fs) / tan(pi B/fs)).
    const double wp = std::tan (kPi * kAudioBandHz / sampleRate);
    const double v = std::acosh (std::sqrt ((std::pow (10.0, 0.1 * kGuardAttenuationDb) - 1.0)
                                            / (std::pow (10.0, 0.1 * kGuardPassDb) - 1.0)));
    // The lowest stop edge whose design has order <= 16 and delays low frequencies by <= 12.5 us
    // (the guard is minimum phase: a steeper design delays and disperses the audio band more).
    double stopHz = kGuardMinStopHz;
    int order = kGuardOrder;
    Cheby2Lowpass<kGuardMaxOrder / 2> trial;
    for (; stopHz < kGuardStopEdge * sampleRate; stopHz += kGuardStepHz)
    {
        int n = (int) std::ceil (v / std::acosh (std::tan (kPi * stopHz / sampleRate) / wp));
        n += n & 1; // even orders (biquad sections)
        if (n > kGuardMaxOrder)
            continue;
        trial.design (n, kGuardAttenuationDb, stopHz / sampleRate);
        if (trial.groupDelayAtDc() / sampleRate <= kGuardMaxDelayS)
        {
            order = n;
            break;
        }
    }
    if (stopHz >= kGuardStopEdge * sampleRate)
        return b; // nothing better than the v0.2 design
    b.guardOrder = std::max (2, order);
    b.guardStop = stopHz / sampleRate;
    b.tpPass = std::min (kTpPassEdge, b.guardStop);
    b.osPass = std::min (kOsPassEdge, kAudioBandHz / sampleRate);
    return b;
}

void LimiterEngine::prepare (double sampleRate, int numChannels)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    channelsPrepared = std::clamp (numChannels, 1, kMaxChannels);
    tpBand = tpBandFor (fs);
    fullBandSet = tpBand.tpPass != kTpPassEdge;
    const double tpStop = fullBandSet ? 1.0 - tpBand.tpPass : kTpStopEdge;
    const int maxWindow = (int) std::ceil (kMaxLookaheadS * fs) + 2;
    int maxOs = 0;
    for (auto& c : ch)
    {
        for (int i = 0; i < 3; ++i)
        {
            c.up[(std::size_t) i].prepare (kFactors[i], kOsAttenuationDb, tpBand.osPass);
            c.down[(std::size_t) i].prepare (kFactors[i], kOsAttenuationDb, tpBand.osPass);
            maxOs = std::max (maxOs, c.up[(std::size_t) i].latency() + c.down[(std::size_t) i].latency());
        }
        c.osBypass.prepare (maxOs + 2);
        c.guard.design (tpBand.guardOrder, kGuardAttenuationDb, tpBand.guardStop);
        c.tp[0].prepare (4, kTpAttenuationDb, tpBand.tpPass);
        c.tp[1].prepare (8, kTpAttenuationDb, tpBand.tpPass);
        c.verifyTp[0].prepare (4, kTpAttenuationDb, tpBand.tpPass, tpStop);
        c.verifyTp[1].prepare (8, kTpAttenuationDb, tpBand.tpPass, tpStop);
        // full-band set (the v0.2 design), selected with the guard off above 44.1 kHz
        c.tp[2].prepare (4, kTpAttenuationDb, kTpPassEdge);
        c.tp[3].prepare (8, kTpAttenuationDb, kTpPassEdge);
        c.verifyTp[2].prepare (4, kTpAttenuationDb, kTpPassEdge, kTpStopEdge);
        c.verifyTp[3].prepare (8, kTpAttenuationDb, kTpPassEdge, kTpStopEdge);
        int maxTp = 0, maxTpV = 0;
        for (std::size_t i = 0; i < c.tp.size(); ++i)
        {
            maxTp = std::max (maxTp, c.tp[i].latency());
            maxTpV = std::max (maxTpV, c.verifyTp[i].latency());
        }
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
        // with the soft clipper on from the start the oversampler starts from rest, as in v0.2
        c.osRunning = clamp01 (cfg.softClip) > 0.0;
        c.osWarmup = c.osIdle = 0;
    }
    pkEnv = msEnv = 0.0;
    grRun = quietRun = 0;
    transientness = 0.0;
    coefCounter = 0;
    drive = driveTarget;
    ceilingDb = ceilingTarget;
    thresholdDb = thresholdTarget;
    guardMix = (cfg.truePeak && cfg.tpGuard) ? 1.0 : 0.0;
    updateReleaseCoefficients();
}

int LimiterEngine::latencyFor (double lookaheadS, Oversampling os, Topology t, bool compactTruePeak, bool fullBand) const noexcept
{
    const int m = oversamplingFactor (os);
    const int w = std::clamp ((int) std::lround (lookaheadS * fs), 0, (int) std::ceil (kMaxLookaheadS * fs));
    const int osLat = (m > 1) ? ch[0].up[(std::size_t) osIndex (os)].latency() + ch[0].down[(std::size_t) osIndex (os)].latency() : 0;
    const auto slot = (std::size_t) tpSlot (m, fullBand && fullBandSet);
    const int tpLat = ch[0].tp[slot].latency();
    if (t == Topology::Compact)
        return osLat + w + (compactTruePeak ? tpLat : 0);
    const int tpvLat = ch[0].verifyTp[slot].latency();
    return osLat + tpLat + w + tpvLat + verifyWindowFor (tpvLat);
}

int LimiterEngine::compactVerifyLatencyFor (Oversampling os, bool fullBand) const noexcept
{
    const int tpvLat = ch[0].verifyTp[(std::size_t) tpSlot (oversamplingFactor (os), fullBand && fullBandSet)].latency();
    return tpvLat + verifyWindowFor (tpvLat);
}

void LimiterEngine::setConfig (const Config& c) noexcept
{
    cfg = c;
    factor = oversamplingFactor (cfg.oversampling);
    window = std::clamp ((int) std::lround (cfg.lookaheadS * fs), 0, (int) std::ceil (kMaxLookaheadS * fs));
    shortWindow = std::clamp ((int) std::lround (window * cfg.shortWindowFraction), std::min (window, 1), window);
    tpLatency = ch[0].tp[(std::size_t) tpIndex()].latency();
    verifyTpLatency = ch[0].verifyTp[(std::size_t) tpIndex()].latency();
    osLatency = (factor > 1) ? ch[0].up[(std::size_t) osIndex (cfg.oversampling)].latency() + ch[0].down[(std::size_t) osIndex (cfg.oversampling)].latency() : 0;
    osWarmupSamples = 2 * osLatency + 16;
    osIdleSamples = (int) std::ceil (0.050 * fs);
    verifyWindow = verifyWindowFor (verifyTpLatency);
    if (cfg.topology == Topology::Compact)
    {
        // shared delay D: the oversampler, the true-peak kernel (true peak only) and the window must fit
        const int tpLat = cfg.truePeak ? tpLatency : 0;
        const int minD = osLatency + window + tpLat;
        const int maxD = (int) std::ceil (kMaxLookaheadS * fs) + osLatency + tpLat;
        const int d = std::clamp (cfg.compactDelay, minD, std::max (minD, maxD));
        compactAudioDelay = d - osLatency;
        compactAlignDelay = d - minD;
        compactVerify = cfg.truePeak ? verifyTpLatency + verifyWindow : 0;
        currentLatency = d + compactVerify;
    }
    else
    {
        compactAudioDelay = compactAlignDelay = compactVerify = 0;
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
    coefDirty = true;
}

void LimiterEngine::updateReleaseCoefficients() noexcept
{
    coefDirty = false;
    coefTransientness = transientness;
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
    tEff = std::min (thresholdDb, ceilingDb);
    margin = cfg.truePeak ? std::max (0.0, cfg.truePeakMarginDb) : 0.0;
    softAmount = clamp01 (cfg.softClip);
    // the conversions run only when their inputs change (identical values, far fewer exp())
    if (ceilingDb != cachedCeilingDb || softAmount != cachedSoftAmount)
    {
        ceilingLin = dbToAmplitude (ceilingDb);
        clipLevel = ceilingLin * dbToAmplitude ((1.0 - softAmount) * 6.0);
        cachedCeilingDb = ceilingDb;
        cachedSoftAmount = softAmount;
    }
    if (tEff - margin != cachedFloorArg)
    {
        cachedFloorArg = tEff - margin;
        levelFloor = dbToAmplitude (cachedFloorArg) * (1.0 - 1.0e-9);
    }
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
        // With the clipper off the exact delay is used (no passband ripple) and the oversampler is
        // idle (after a 50 ms hold). Switched on mid-stream, the oversampler restarts from rest and
        // its output is used once its filters are full (2 K_os + 16 samples); until then the exact
        // delay plays, which is what the oversampled path gives below the clip level anyway.
        const bool wantClip = softAmount > 0.0;
        if (wantClip && ! k.osRunning)
        {
            k.up[(std::size_t) oi].reset();
            k.down[(std::size_t) oi].reset();
            k.osRunning = true;
            k.osWarmup = osWarmupSamples;
        }
        if (k.osRunning)
        {
            double hi[8], up[8];
            k.up[(std::size_t) oi].process (v, up);
            const bool clip = wantClip && k.osWarmup == 0;
            for (int r = 0; r < factor; ++r)
            {
                const double s = up[r];
                if (clip)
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
            v = clip ? filtered : k.osBypass.read (osLatency);
            if (k.osWarmup > 0)
                --k.osWarmup;
            k.osIdle = wantClip ? 0 : k.osIdle + 1;
            if (k.osIdle > osIdleSamples)
                k.osRunning = false;
        }
        else
        {
            v = k.osBypass.read (osLatency);
        }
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
    // 4. gain computer (no reduction at or below the level floor: the logarithm is skipped)
    if (peak <= levelFloor)
        return 0.0;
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
    // transientness = S(crest; 6, 12 dB) (1 - S(demand duration; 5, 20 ms)), crest = peak re RMS of
    // the same scale. The two logarithms of the crest are taken only where they matter: not after
    // 20 ms of demand (second factor 0) and not where the crest is clearly outside 6-12 dB (first
    // factor exactly 0 or 1; decided on the power ratio with a 1e-9 relative margin).
    const double runFactor = 1.0 - smoothstep ((double) grRun / fs * 1000.0, 5.0, 20.0);
    double crestFactor = 0.0;
    if (runFactor > 0.0)
    {
        static const double kRatioAt6 = std::pow (10.0, (6.0 - 3.0103) / 10.0);
        static const double kRatioAt12 = std::pow (10.0, (12.0 - 3.0103) / 10.0);
        const double pk = std::max (pkEnv, kMinAmplitude), ms = std::max (msEnv, kMinPower);
        const double ratio = pk * pk / ms;
        if (ratio <= kRatioAt6 * (1.0 - 1.0e-9))
            crestFactor = 0.0;
        else if (ratio >= kRatioAt12 * (1.0 + 1.0e-9))
            crestFactor = 1.0;
        else
            crestFactor = smoothstep (amplitudeToDb (pkEnv) - powerToDb (msEnv) + 3.0103, 6.0, 12.0);
    }
    transientness = crestFactor * runFactor;
    if (++coefCounter >= 16)
    {
        coefCounter = 0;
        if (coefDirty || transientness != coefTransientness)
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
            // Below min(threshold, ceiling) the estimate only has to be known to be below (it
            // feeds the gain computer and the verification's reuse, both compared with levels at
            // or above that): the parabolic refinement is skipped there.
            const double tp = k.tp[(std::size_t) tpIndex()].pushAbove (v, std::min (levelFloor, ceilingLin));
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
        const double delayed = k.audio.read (tpLatency + window);
        limited[c] = gr == 0.0 ? delayed : delayed * dbToAmplitude (-gr);
        k.unityRun = (gr == 0.0) ? k.unityRun + 1 : 0;
        grMax = std::max (grMax, gr);
    }

    // 9-10. true-peak verification of the limited signal (pure delay when true peak is off), clamp
    grMax = std::max (grMax, verifyAndClamp (limited, x, C, true));
    st.grDb = grMax;
    st.requiredDb = maxDemand;
    st.transientness = transientness;
}

double LimiterEngine::verifyAndClamp (const double* limited, double* out, int numChannels, bool reuse) noexcept
{
    const int C = std::min (numChannels, kMaxChannels);
    const double lambda = clamp01 (cfg.link);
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
            // same interval of the same signal) instead of interpolating again. (Standard only: in
            // Compact the caller's downward gains are applied in between.)
            double tp;
            if (reuse && k.unityRun > 2L * verifyTpLatency + 2)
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
            verifyDemand[c] = p > ceilingLin * (1.0 + kVerifyTolerance) ? amplitudeToDb (p) - ceilingDb + kRoundingGuardDb : 0.0;
        }
        else
        {
            k.verifyTp[(std::size_t) tpIndex()].pushOnly (limited[c]);
            k.verifyPrevTp = 0.0;
        }
        verifyMax = std::max (verifyMax, verifyDemand[c]);
    }
    double grMax = 0.0;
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
        out[c] = y;
        grMax = std::max (grMax, k.verifyGr);
    }
    return grMax;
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
        double p = std::abs (v); // sample peak of the sample W + align samples ahead
        if (cfg.truePeak)
        {
            // true peak of the sample K_tp in the past (the alignment delay accounts for K_tp)
            const double tp = k.tp[(std::size_t) tpIndex()].pushAbove (v, std::min (levelFloor, ceilingLin));
            p = std::max ({ std::abs (k.audio.read (tpLatency)), tp, k.prevTp });
            k.prevTp = tp;
        }
        demand[c] = demandFor (p);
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
        // the shaped demand is aligned to the sample W (+ K_tp) in the past; the output sample is
        // compactAudioDelay = W (+ K_tp) + align in the past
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
    if (! cfg.truePeak)
    {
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
        return;
    }
    // True peak: the limited signal (with the caller's downward gains) is verified like the
    // Standard output and leaves compactVerify samples later.
    double limited[kMaxChannels] {};
    for (int c = 0; c < C; ++c)
    {
        const auto& k = ch[(std::size_t) c];
        limited[c] = k.grNow > 0.0 ? y[c] * dbToAmplitude (-k.grNow) : y[c];
    }
    st.grDb = std::max (st.grDb, verifyAndClamp (limited, y, C, false));
}

} // namespace zygote::dsp
