#include "DSP/Limiter/LimiterEngine.h"

namespace zygote::dsp
{
namespace
{
    constexpr int kFactors[3] = { 2, 4, 8 };
    constexpr double kOsAttenuationDb = 90.0;
    constexpr double kSoftKnee = 0.6;      // soft clipper: linear up to 60 % of the clip level
    constexpr double kRoundingGuardDb = 1.0e-6; // covers log/exp and running-sum rounding (inaudible)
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
            c.up[(std::size_t) i].prepare (kFactors[i], kOsAttenuationDb, 0.45, 0.55);
            c.down[(std::size_t) i].prepare (kFactors[i], kOsAttenuationDb, 0.45, 0.55);
            maxOs = std::max (maxOs, c.up[(std::size_t) i].latency() + c.down[(std::size_t) i].latency());
        }
        c.osBypass.prepare (maxOs + 2);
        c.tp[0].prepare (4);
        c.tp[1].prepare (8);
        const int maxTp = std::max (c.tp[0].latency(), c.tp[1].latency());
        c.audio.prepare (maxWindow + maxTp + 2);
        c.grDelay.prepare (maxWindow + 2);
        c.longPath.prepare (maxWindow);
        c.shortPath.prepare (maxWindow);
    }
    aParam = onePoleCoefficient (0.010, fs);
    aInt = onePoleCoefficient (0.030, fs);
    aPk = onePoleCoefficient (0.001, fs);
    aMs = onePoleCoefficient (0.020, fs);
    setConfig (cfg);
    drive = driveTarget;
    ceilingDb = ceilingTarget;
    thresholdDb = thresholdTarget;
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
        for (auto& t : c.tp)
            t.reset();
        c.audio.reset();
        c.grDelay.reset();
        c.longPath.reset();
        c.shortPath.reset();
        c.prevTp = c.grFast = c.grSlow = 0.0;
    }
    pkEnv = msEnv = 0.0;
    grRun = quietRun = 0;
    transientness = 0.0;
    coefCounter = 0;
    drive = driveTarget;
    ceilingDb = ceilingTarget;
    thresholdDb = thresholdTarget;
    updateReleaseCoefficients();
}

int LimiterEngine::latencyFor (double lookaheadS, Oversampling os) const noexcept
{
    const int m = oversamplingFactor (os);
    const int w = std::clamp ((int) std::lround (lookaheadS * fs), 0, (int) std::ceil (kMaxLookaheadS * fs));
    const int osLat = (m > 1) ? ch[0].up[(std::size_t) osIndex (os)].latency() + ch[0].down[(std::size_t) osIndex (os)].latency() : 0;
    const int tpLat = ch[0].tp[m >= 8 ? 1 : 0].latency();
    return osLat + tpLat + w;
}

void LimiterEngine::setConfig (const Config& c) noexcept
{
    cfg = c;
    factor = oversamplingFactor (c.oversampling);
    window = std::clamp ((int) std::lround (c.lookaheadS * fs), 0, (int) std::ceil (kMaxLookaheadS * fs));
    shortWindow = std::clamp ((int) std::lround (window * c.shortWindowFraction), std::min (window, 1), window);
    tpLatency = ch[0].tp[(std::size_t) tpIndex()].latency();
    osLatency = (factor > 1) ? ch[0].up[(std::size_t) osIndex (c.oversampling)].latency() + ch[0].down[(std::size_t) osIndex (c.oversampling)].latency() : 0;
    currentLatency = osLatency + tpLatency + window;
    for (auto& k : ch)
    {
        k.longPath.setWindow (window);
        k.shortPath.setWindow (shortWindow);
    }
    driveTarget = dbToAmplitude (std::clamp (c.inputDb, -24.0, 36.0));
    ceilingTarget = std::clamp (c.ceilingDb, -60.0, 0.0);
    thresholdTarget = std::clamp (c.thresholdDb, -60.0, 0.0);
}

void LimiterEngine::updateReleaseCoefficients() noexcept
{
    const double a = clamp01 (cfg.transient);
    const double rel = std::max (cfg.releaseS, 1.0e-4);
    const double fast = rel * (1.0 - (1.0 - std::clamp (cfg.releaseFastFactor, 0.05, 1.0)) * a * transientness);
    aFast = onePoleCoefficient (fast, fs);
    aSlow = onePoleCoefficient (rel * std::max (1.0, cfg.releaseSlowFactor), fs);
}

double LimiterEngine::softClipSample (double v, double clipLevel) noexcept
{
    const double u = std::abs (v) / clipLevel;
    if (u <= kSoftKnee)
        return v;
    const double y = (u >= 2.0 - kSoftKnee) ? 1.0 : u - (u - kSoftKnee) * (u - kSoftKnee) / (4.0 * (1.0 - kSoftKnee));
    return std::copysign (y * clipLevel, v);
}

void LimiterEngine::process (double* x, int numChannels) noexcept
{
    const int C = std::min (numChannels, kMaxChannels);
    drive = driveTarget + aParam * (drive - driveTarget);
    ceilingDb = ceilingTarget + aParam * (ceilingDb - ceilingTarget);
    thresholdDb = thresholdTarget + aParam * (thresholdDb - thresholdTarget);
    const double ceilingLin = dbToAmplitude (ceilingDb);
    const double tEff = std::min (thresholdDb, ceilingDb);
    const double margin = cfg.truePeak ? std::max (0.0, cfg.truePeakMarginDb) : 0.0;
    const double softAmount = clamp01 (cfg.softClip);
    const double clipLevel = ceilingLin * dbToAmplitude ((1.0 - softAmount) * 6.0);

    // 1-2. drive and the (oversampled) soft clipper
    double demand[kMaxChannels] {}, aligned[kMaxChannels] {};
    double linkedPeak = 0.0;
    for (int c = 0; c < C; ++c)
    {
        auto& k = ch[(std::size_t) c];
        double v = x[c] * drive;
        if (factor > 1)
        {
            const int oi = osIndex (cfg.oversampling);
            auto& up = k.up[(std::size_t) oi];
            up.push (v);
            double hi[8];
            for (int r = 0; r < factor; ++r)
            {
                const double s = up.output (r);
                hi[r] = softAmount > 0.0 ? softClipSample (s, clipLevel) : s;
            }
            const double filtered = k.down[(std::size_t) oi].process (hi);
            k.osBypass.push (v);
            v = softAmount > 0.0 ? filtered : k.osBypass.read (osLatency);
        }
        else if (softAmount > 0.0)
        {
            v = softClipSample (v, clipLevel);
        }
        linkedPeak = std::max (linkedPeak, std::abs (v));

        // 3. detection, aligned to the sample K_tp in the past
        k.audio.push (v);
        const double tp = k.tp[(std::size_t) tpIndex()].push (v);
        const double xj = k.audio.read (tpLatency);
        double p = std::abs (xj);
        if (cfg.truePeak)
            p = std::max ({ p, tp, k.prevTp });
        k.prevTp = tp;
        aligned[c] = p;

        // 4. gain computer
        const double l = amplitudeToDb (p) + margin;
        double gr = 0.0;
        if (l > tEff)
        {
            if (ceilingDb - tEff < 1.0e-6)
                gr = l - ceilingDb;
            else
                gr = l - (tEff + (ceilingDb - tEff) * std::tanh ((l - tEff) / (ceilingDb - tEff)));
        }
        demand[c] = gr > 0.0 ? gr + kRoundingGuardDb : 0.0;
    }

    // Transient classifier on the linked limiter input: crest factor and demand duration.
    pkEnv = std::max (linkedPeak, aPk * pkEnv);
    const double p2 = 2.0 * linkedPeak * linkedPeak;
    msEnv = p2 + aMs * (msEnv - p2);
    double maxDemand = 0.0;
    for (int c = 0; c < C; ++c)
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
    const double awareness = clamp01 (cfg.transient);
    const double alpha = awareness * transientness;

    // 5-9. link, attack shaping, release, gain, safety clamp
    double grMax = 0.0;
    const double lambda = clamp01 (cfg.link);
    for (int c = 0; c < C; ++c)
    {
        auto& k = ch[(std::size_t) c];
        const double d = lambda * maxDemand + (1.0 - lambda) * demand[c];
        const double grLong = k.longPath.process (d);
        k.grDelay.push (d);
        const double grShort = k.shortPath.process (k.grDelay.read (window - shortWindow));
        const double grAttack = alpha * grShort + (1.0 - alpha) * grLong;

        k.grFast = std::max (grAttack, aFast * k.grFast);
        if (k.grFast > k.grSlow)
            k.grSlow = k.grFast + aInt * (k.grSlow - k.grFast);
        else
            k.grSlow *= aSlow;
        const double gr = std::max (k.grFast, awareness * k.grSlow);

        double y = k.audio.read (tpLatency + window) * dbToAmplitude (-gr);
        if (std::abs (y) > ceilingLin)
        {
            y = std::copysign (ceilingLin, y);
            ++st.safetyClamps;
        }
        x[c] = y;
        grMax = std::max (grMax, gr);
    }
    (void) aligned;
    st.grDb = grMax;
    st.requiredDb = maxDemand;
    st.transientness = transientness;
}

} // namespace zygote::dsp
