// ZSCA engine tests: neutrality, module combinations, gate / tail preservation, expander curve,
// limiter ceiling guarantee (sample and true peak), floor tracking, latency, stereo link.
#include "DSP/ZSCA/ZscaProcessor.h"
#include "Support/AllocationCounter.h"
#include "Support/TestSignals.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <random>

using namespace zygote::dsp;
using namespace zygote::test;

namespace
{
struct Rendered
{
    Signal l, r;
    std::vector<float> tel;
    int latency = 0;
    long safetyClamps = 0;
};

Rendered render (const ZscaParameters& p, Signal l, Signal r, double fs, int block = 512, unsigned randomSeed = 0,
                 bool telemetry = false, std::size_t* allocations = nullptr)
{
    ZscaProcessor proc;
    proc.setParameters (p);
    proc.prepare (fs, 2048, 2);
    Rendered out;
    out.latency = proc.getLatencySamples();
    if (telemetry)
        out.tel.resize (l.size() * kTelNumColumns);
    std::mt19937 rng (randomSeed);
    std::uniform_int_distribution<int> sizes (1, 2048);
    ScopedAllocationCounter counter;
    for (std::size_t off = 0; off < l.size();)
    {
        const int len = (int) std::min<std::size_t> (l.size() - off, (std::size_t) (randomSeed != 0 ? sizes (rng) : block));
        float* ch[] = { l.data() + off, r.data() + off };
        proc.process (ch, 2, nullptr, 0, len, telemetry ? out.tel.data() + off * kTelNumColumns : nullptr);
        out.safetyClamps += proc.getBlockTelemetry().safetyClamps;
        off += (std::size_t) len;
    }
    if (allocations != nullptr)
        *allocations = counter.allocations();
    out.l = std::move (l);
    out.r = std::move (r);
    return out;
}

ZscaParameters allOff()
{
    ZscaParameters p;
    p.gate.enabled = false;
    p.expander.enabled = false;
    p.limiter.enabled = false;
    return p;
}

double rmsDb (const Signal& s, std::size_t a, std::size_t b)
{
    double e = 0.0;
    for (std::size_t i = a; i < b && i < s.size(); ++i)
        e += (double) s[i] * s[i];
    return 10.0 * std::log10 (std::max (e / (double) std::max<std::size_t> (1, b - a), 1e-30));
}

Signal whiteNoise (double fs, double seconds, double rmsDbValue, unsigned seed)
{
    std::mt19937 rng (seed);
    std::normal_distribution<double> d (0.0, 1.0);
    Signal s ((std::size_t) std::lround (fs * seconds));
    const double g = dbAmp (rmsDbValue);
    for (auto& v : s)
        v = (float) (g * d (rng));
    return s;
}

/** Independent true-peak reference: 16x interpolation with a long filter. */
double referenceTruePeakDb (const Signal& s)
{
    PolyphaseInterpolator up;
    up.prepare (16, 100.0, 0.45, 0.55);
    double peak = 0.0;
    for (float v : s)
    {
        up.push (v);
        for (int r = 0; r < 16; ++r)
            peak = std::max (peak, std::abs (up.output (r)));
    }
    for (int i = 0; i < 2 * up.latency() + 4; ++i)
    {
        up.push (0.0);
        for (int r = 0; r < 16; ++r)
            peak = std::max (peak, std::abs (up.output (r)));
    }
    return 20.0 * std::log10 (std::max (peak, 1e-12));
}
} // namespace

TEST_CASE ("All modules off: the output is the input delayed by the latency, bit-exact", "[zsca]")
{
    const double fs = 48000.0;
    auto l = concat ({ vowel (fs, 0.3, 180.0, -12.0), whiteNoise (fs, 0.3, -40.0, 1) });
    auto r = concat ({ whiteNoise (fs, 0.3, -30.0, 2), vowel (fs, 0.3, 220.0, -6.0) });
    const auto out = render (allOff(), l, r, fs);
    REQUIRE (out.latency > 0);
    for (std::size_t i = (std::size_t) out.latency; i < l.size(); ++i)
    {
        REQUIRE (out.l[i] == l[i - (std::size_t) out.latency]);
        REQUIRE (out.r[i] == r[i - (std::size_t) out.latency]);
    }
}

TEST_CASE ("Every module combination: finite, allocation-free and block-size invariant", "[zsca]")
{
    const double fs = 48000.0;
    auto l = concat ({ whiteNoise (fs, 0.4, -65.0, 3), vowel (fs, 0.4, 160.0, -3.0), whiteNoise (fs, 0.4, -65.0, 4) });
    auto r = concat ({ whiteNoise (fs, 0.4, -62.0, 5), vowel (fs, 0.4, 190.0, -9.0), whiteNoise (fs, 0.4, -62.0, 6) });
    for (int combo = 0; combo < 8; ++combo)
    {
        auto p = modeDefaults (ZscaMode::VocalCleanup);
        p.gate.enabled = (combo & 1) != 0;
        p.expander.enabled = (combo & 2) != 0;
        p.limiter.enabled = (combo & 4) != 0;
        p.limiter.inputDb = 6.0;
        std::size_t allocations = 99;
        const auto a = render (p, l, r, fs, 512, 0, false, &allocations);
        const auto b = render (p, l, r, fs, 512, 1234);
        INFO ("combination " << combo);
        CHECK (allocations == 0);
        bool identical = true, finite = true;
        for (std::size_t i = 0; i < l.size(); ++i)
        {
            identical = identical && a.l[i] == b.l[i] && a.r[i] == b.r[i];
            finite = finite && std::isfinite (a.l[i]) && std::isfinite (a.r[i]);
        }
        CHECK (identical);
        CHECK (finite);
    }
}

TEST_CASE ("Gate closes to the range after hold and release, opens on signal", "[zsca][gate]")
{
    const double fs = 48000.0;
    auto p = allOff();
    p.gate = { true, -50.0, 40.0, 1.0, 20.0, 50.0, 6.0, -120.0, DetectorMode::Hybrid, 0.0, 0.0 };
    auto l = concat ({ whiteNoise (fs, 0.5, -80.0, 7), vowel (fs, 0.5, 200.0, -20.0), whiteNoise (fs, 1.0, -80.0, 8) });
    for (std::size_t i = (std::size_t) (0.5 * fs); i < (std::size_t) (1.0 * fs); ++i)
        l[i] += whiteNoise (fs, 0.0001, -80.0, 9).empty() ? 0.0f : 0.0f;
    auto r = l;
    const auto out = render (p, l, r, fs, 512, 0, true);
    const auto gateGainAt = [&] (double t) { return out.tel[(std::size_t) (t * fs) * kTelNumColumns + kTelGateGain]; };
    CHECK (gateGainAt (0.4) < -39.0f);                 // closed on the noise floor
    CHECK (gateGainAt (0.8) > -0.01f);                 // open on the vowel
    CHECK (gateGainAt (1.9) < -39.0f);                 // closed again
    const double outNoise = rmsDb (out.l, (std::size_t) (1.6 * fs), (std::size_t) (1.95 * fs));
    const double inNoise = rmsDb (l, (std::size_t) (1.6 * fs) - (std::size_t) out.latency, (std::size_t) (1.95 * fs) - (std::size_t) out.latency);
    CHECK (std::abs ((outNoise - inNoise) + 40.0) < 0.5);
}

TEST_CASE ("Vocal Tail Preservation keeps a coherent decay that a classic gate cuts", "[zsca][gate][vtp]")
{
    const double fs = 48000.0;
    // Word at -20 dBFS, then an exponentially decaying tail (150 dB/s) into a -75 dBFS noise floor.
    auto word = vowel (fs, 0.3, 180.0, -20.0);
    auto tail = vowel (fs, 0.6, 180.0, -20.0);
    for (std::size_t i = 0; i < tail.size(); ++i)
        tail[i] *= (float) dbAmp (-150.0 * (double) i / fs);
    auto sig = concat ({ whiteNoise (fs, 1.5, -75.0, 10), word, tail, whiteNoise (fs, 1.0, -75.0, 11) });
    auto noise = whiteNoise (fs, (double) sig.size() / fs, -75.0, 12);
    for (std::size_t i = 0; i < sig.size(); ++i)
        sig[i] += noise[i];

    const std::size_t tailStart = (std::size_t) (1.8 * fs);
    // Segment where the tail lies between the close threshold (-46 dBFS peak) and floor + 6 dB.
    const std::size_t segA = tailStart + (std::size_t) (0.20 * fs);
    const std::size_t segB = tailStart + (std::size_t) (0.33 * fs);

    double kept[2] {};
    for (int i = 0; i < 2; ++i)
    {
        auto p = allOff();
        p.gate = { true, -40.0, 40.0, 1.0, 10.0, 30.0, 6.0, -120.0, DetectorMode::Hybrid, i == 0 ? 0.0 : 1.0, 0.0 };
        const auto out = render (p, sig, sig, fs);
        const auto lat = (std::size_t) out.latency;
        kept[i] = rmsDb (out.l, segA + lat, segB + lat) - rmsDb (sig, segA, segB);
    }
    INFO ("tail level change: classic " << kept[0] << " dB, VTP " << kept[1] << " dB");
    CHECK (kept[0] < -10.0); // the classic gate has already closed on the tail
    CHECK (kept[1] > -1.0);  // the tail is preserved
}

TEST_CASE ("Expander static curve follows the ratio below threshold", "[zsca][expander]")
{
    const double fs = 48000.0;
    for (double level : { -30.0, -50.0, -60.0 })
    {
        auto p = allOff();
        p.expander = { true, -40.0, 2.0, 0.0, 1.0, 20.0, 60.0, DetectorMode::Rms, ExpanderCharacter::Custom, 10.0, 0.0 };
        p.floorMode = FloorMode::Manual;
        p.floorValueDb = -100.0;
        Signal s ((std::size_t) fs);
        for (std::size_t i = 0; i < s.size(); ++i)
            s[i] = (float) (dbAmp (level) * std::sin (2.0 * kPi * 1000.0 * (double) i / fs));
        const auto out = render (p, s, s, fs);
        const double gain = rmsDb (out.l, (std::size_t) (0.7 * fs), s.size()) - rmsDb (s, (std::size_t) (0.7 * fs), s.size());
        const double expected = level >= -40.0 ? 0.0 : -(level < -40.0 ? (-40.0 - level) : 0.0);
        INFO ("level " << level << " gain " << gain);
        CHECK (std::abs (gain - expected) < 0.25);
    }
}

TEST_CASE ("Limiter never exceeds the ceiling in sample-peak mode, without safety clamps", "[zsca][limiter]")
{
    const double fs = GENERATE (44100.0, 48000.0, 96000.0, 192000.0);
    const double awareness = GENERATE (0.0, 1.0);
    const int os = GENERATE (0, 2);
    auto p = allOff();
    p.limiter = { true, 12.0, -1.0, -1.0, 40.0, 1.5, false, (Oversampling) os, 0.0, awareness, 1.0 };
    auto l = concat ({ vowel (fs, 0.3, 130.0, -6.0), whiteNoise (fs, 0.2, -10.0, 13), silence (fs, 0.05), vowel (fs, 0.2, 90.0, 0.0) });
    auto r = concat ({ whiteNoise (fs, 0.3, -14.0, 14), vowel (fs, 0.2, 300.0, -3.0), silence (fs, 0.05), whiteNoise (fs, 0.2, -6.0, 15) });
    l[(std::size_t) (0.52 * fs)] = 0.99f; // isolated full-scale clicks
    r[(std::size_t) (0.61 * fs)] = -0.99f;
    const auto out = render (p, l, r, fs);
    double peak = 0.0;
    for (std::size_t i = 0; i < l.size(); ++i)
        peak = std::max ({ peak, std::abs ((double) out.l[i]), std::abs ((double) out.r[i]) });
    INFO ("fs " << fs << " awareness " << awareness << " peak " << 20.0 * std::log10 (peak) << " dBFS clamps " << out.safetyClamps);
    CHECK (20.0 * std::log10 (peak) <= -1.0 + 1.0e-4);
    CHECK (out.safetyClamps == 0);
}

TEST_CASE ("Limiter in true-peak mode keeps inter-sample peaks at the ceiling", "[zsca][limiter][truepeak]")
{
    const double fs = GENERATE (44100.0, 48000.0);
    auto p = allOff();
    p.limiter = { true, 9.0, -1.0, -1.0, 60.0, 1.5, true, Oversampling::X4, 0.0, 0.5, 1.0 };
    // High-frequency content provokes inter-sample overs: sines near fs/4 and bright noise.
    Signal l ((std::size_t) fs), r ((std::size_t) fs);
    auto n1 = whiteNoise (fs, 1.0, -9.0, 16);
    for (std::size_t i = 0; i < l.size(); ++i)
    {
        const double t = (double) i / fs;
        l[i] = (float) (0.7 * std::sin (2.0 * kPi * 11025.0 * t + 0.4) + 0.2 * n1[i]);
        r[i] = (float) (0.8 * std::sin (2.0 * kPi * 15500.0 * t) * std::sin (2.0 * kPi * 3.0 * t));
    }
    const auto out = render (p, l, r, fs);
    const auto start = (std::size_t) (0.1 * fs);
    const double tpL = referenceTruePeakDb (Signal (out.l.begin() + (long) start, out.l.end()));
    const double tpR = referenceTruePeakDb (Signal (out.r.begin() + (long) start, out.r.end()));
    INFO ("fs " << fs << " true peak L " << tpL << " R " << tpR << " dBTP, clamps " << out.safetyClamps);
    CHECK (std::max (tpL, tpR) < -1.0 + 0.1);
}

TEST_CASE ("Floor tracker converges on stationary noise and ignores speech-like bursts", "[zsca][floor]")
{
    const double fs = 48000.0;
    auto noise = whiteNoise (fs, 12.0, -60.0, 17);
    auto sig = noise;
    // From 6 s on: vowel bursts (200 ms on, 150 ms off) at -25 dBFS on top of the noise.
    for (double t = 6.0; t < 11.8; t += 0.35)
        mixInto (sig, vowel (fs, 0.2, 170.0, -25.0), (std::size_t) (t * fs));
    sig.resize (noise.size());
    auto p = allOff();
    const auto out = render (p, sig, sig, fs, 512, 0, true);
    const auto floorAt = [&] (double t) { return out.tel[(std::size_t) (t * fs) * kTelNumColumns + kTelFloor]; };
    // White noise at -60 dBFS RMS reads -57 dBFS on the AES17 scale.
    INFO ("floor at 5 s " << floorAt (5.0) << ", at 11.5 s " << floorAt (11.5));
    CHECK (std::abs (floorAt (5.0) - (-57.0)) < 3.0);
    CHECK (std::abs (floorAt (11.5) - (-57.0)) < 3.0);
}

TEST_CASE ("Reported latency equals the measured delay of an impulse", "[zsca]")
{
    const double fs = GENERATE (44100.0, 96000.0);
    auto p = modeDefaults (ZscaMode::Podcast);
    p.gate.enabled = p.expander.enabled = false;
    p.limiter.enabled = true;
    p.limiter.inputDb = 0.0;
    Signal s ((std::size_t) (0.2 * fs), 0.0f);
    s[1000] = 0.25f;
    const auto out = render (p, s, s, fs);
    std::size_t argmax = 0;
    for (std::size_t i = 0; i < s.size(); ++i)
        if (std::abs (out.l[i]) > std::abs (out.l[argmax]))
            argmax = i;
    CHECK ((int) argmax - 1000 == out.latency);
}

TEST_CASE ("Switching the limiter on mid-stream causes no level dip", "[zsca][limiter]")
{
    // The switched-off limiter is not computed; when switched on it is reset and crossfaded in only
    // after its delay line is full. A steady tone below the ceiling must pass without a dip.
    const double fs = 48000.0;
    ZscaProcessor proc;
    auto p = allOff();
    p.limiter.ceilingDb = 0.0;
    p.limiter.thresholdDb = 0.0;
    proc.setParameters (p);
    proc.prepare (fs, 512, 2);
    Signal l ((std::size_t) fs), r ((std::size_t) fs);
    for (std::size_t i = 0; i < l.size(); ++i)
        l[i] = r[i] = (float) (0.25 * std::sin (2.0 * kPi * 440.0 * (double) i / fs));
    const auto input = l;
    for (std::size_t off = 0; off < l.size(); off += 256)
    {
        if (off == (std::size_t) (0.4 * fs) / 256 * 256)
        {
            p.limiter.enabled = true;
            proc.setParameters (p);
        }
        float* ch[] = { l.data() + off, r.data() + off };
        proc.process (ch, 2, nullptr, 0, (int) std::min<std::size_t> (256, l.size() - off));
    }
    // Envelope over 10 ms windows after the initial latency: never more than 0.2 dB below the tone.
    const auto lat = (std::size_t) proc.getLatencySamples();
    for (std::size_t a = lat + 480; a + 480 < l.size(); a += 240)
    {
        const double outDb = rmsDb (l, a, a + 480);
        const double inDb = rmsDb (input, a - lat, a - lat + 480);
        REQUIRE (outDb > inDb - 0.2);
    }
}

TEST_CASE ("Full stereo link applies identical gains to both channels", "[zsca][stereo]")
{
    const double fs = 48000.0;
    auto l = concat ({ whiteNoise (fs, 0.5, -70.0, 18), vowel (fs, 0.4, 200.0, -10.0), whiteNoise (fs, 0.5, -70.0, 19) });
    Signal r (l.size());
    for (std::size_t i = 0; i < l.size(); ++i)
        r[i] = 0.1f * l[i];
    auto p = modeDefaults (ZscaMode::VocalCleanup);
    p.stereoLink = 1.0;
    p.limiter.link = 1.0;
    p.limiter.inputDb = 6.0;
    const auto out = render (p, l, r, fs);
    double worst = 0.0;
    for (std::size_t i = 0; i < l.size(); ++i)
        worst = std::max (worst, std::abs ((double) out.r[i] - 0.1 * (double) out.l[i]));
    CHECK (worst < 1.0e-6);
}
