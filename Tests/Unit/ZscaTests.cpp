// ZSCA engine tests: neutrality, module combinations, gate / tail preservation, expander curve,
// limiter ceiling guarantee (sample and true peak), floor tracking, latency, stereo link.
#include "DSP/Core/Simd.h"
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

double peakDb (const Signal& s)
{
    double m = 0.0;
    for (float v : s)
        m = std::max (m, (double) std::abs (v));
    return 20.0 * std::log10 (std::max (m, 1e-12));
}

std::size_t argmaxAbs (const Signal& s)
{
    std::size_t k = 0;
    for (std::size_t i = 0; i < s.size(); ++i)
        if (std::abs (s[i]) > std::abs (s[k]))
            k = i;
    return k;
}

/** Level (dB re a full-scale sine) of the component at f (cycles per sample) in s[a, b), Hann
    window, Goertzel recursion. */
double goertzelDb (const Signal& s, std::size_t a, std::size_t b, double f)
{
    const std::size_t n = b - a;
    const double w = 2.0 * kPi * f, coeff = 2.0 * std::cos (w);
    double s1 = 0.0, s2 = 0.0, wsum = 0.0;
    for (std::size_t i = 0; i < n; ++i)
    {
        const double win = 0.5 - 0.5 * std::cos (2.0 * kPi * (double) i / (double) (n - 1));
        wsum += win;
        const double s0 = (double) s[a + i] * win + coeff * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    const double re = s1 - s2 * std::cos (w), im = s2 * std::sin (w);
    return 20.0 * std::log10 (std::max (2.0 * std::sqrt (re * re + im * im) / wsum, 1e-15));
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

namespace
{
/** Differentiated white noise (+6 dB/octave: fricative / plosive-burst like) with a 1 ms fade. */
Signal hfBurst (double fs, double seconds, double rmsDbValue, unsigned seed)
{
    auto w = whiteNoise (fs, seconds + 1.0 / fs, 0.0, seed);
    Signal b (w.size() - 1);
    double e = 0.0;
    for (std::size_t i = 0; i < b.size(); ++i)
    {
        b[i] = w[i + 1] - w[i];
        e += (double) b[i] * b[i];
    }
    const double g = dbAmp (rmsDbValue) / std::sqrt (e / (double) b.size());
    const auto fadeN = (std::size_t) (0.001 * fs);
    for (std::size_t i = 0; i < b.size(); ++i)
    {
        const double fade = std::min ({ 1.0, (double) i / (double) fadeN, (double) (b.size() - 1 - i) / (double) fadeN });
        b[i] = (float) (b[i] * g * fade);
    }
    return b;
}

ZscaParameters gateOnly()
{
    auto p = allOff();
    p.gate.enabled = true;
    p.gate.breath = 0.0;
    return p;
}
} // namespace

TEST_CASE ("Consonant cue: a weak plosive burst after a closure re-opens the gate", "[zsca][gate][vtp]")
{
    const double fs = 48000.0;
    // vowel, 150 ms closure, 25 ms burst whose peak stays below the (lowered) re-open threshold
    auto l = concat ({ silence (fs, 0.5), vowel (fs, 0.3, 160.0, -12.0), silence (fs, 0.15), hfBurst (fs, 0.025, -47.0, 5),
                       silence (fs, 0.5) });
    mixInto (l, whiteNoise (fs, (double) l.size() / fs, -72.0, 6), 0);
    const auto b0 = (std::size_t) ((0.5 + 0.3 + 0.15) * fs), b1 = b0 + (std::size_t) (0.025 * fs);
    // Fast settings (RMS detector, short hold, moderate preservation): without the cue the gate is
    // already closing when the burst arrives and the burst stays below the re-open threshold.
    auto p = gateOnly();
    p.gate.detector = DetectorMode::Rms;
    p.gate.thresholdDb = -30.0;
    p.gate.holdMs = 20.0;
    p.gate.releaseMs = 100.0;
    p.gate.preservation = 0.3;
    const auto with = render (p, l, l, fs);
    p.diagnostics.consonantCue = false;
    const auto without = render (p, l, l, fs);
    const double in = rmsDb (l, b0, b1);
    INFO ("burst: in " << in << " dB, with cue " << rmsDb (with.l, b0, b1) << ", without " << rmsDb (without.l, b0, b1));
    CHECK (rmsDb (with.l, b0, b1) - in > -3.0);
    CHECK (rmsDb (without.l, b0, b1) - in < -6.0);
}

TEST_CASE ("Duck mode attenuates by the range while the external key is above the threshold", "[zsca][gate]")
{
    const double fs = 48000.0;
    auto p = gateOnly();
    p.gate.function = GateFunction::Duck;
    p.gate.thresholdDb = -40.0;
    p.gate.rangeDb = 12.0;
    p.gate.holdMs = 50.0;
    p.gate.releaseMs = 200.0;
    p.sidechain = SidechainSource::External;
    const auto n = (std::size_t) (2.0 * fs);
    Signal music (n);
    for (std::size_t i = 0; i < n; ++i)
        music[i] = (float) (0.1 * std::sin (2.0 * kPi * 330.0 * (double) i / fs));
    // key: voice-like tone from 0.5 s to 1.2 s
    auto key = concat ({ silence (fs, 0.5), vowel (fs, 0.7, 180.0, -10.0), silence (fs, 0.8) });
    ZscaProcessor proc;
    proc.setParameters (p);
    proc.prepare (fs, 512, 2);
    Signal l = music, r = music;
    for (std::size_t off = 0; off < n; off += 512)
    {
        const int len = (int) std::min<std::size_t> (512, n - off);
        float* ch[] = { l.data() + off, r.data() + off };
        const float* sc[] = { key.data() + off, key.data() + off };
        proc.process (ch, 2, sc, 2, len);
    }
    const auto lat = (std::size_t) proc.getLatencySamples();
    const auto at = [&] (double t0, double t1) { return rmsDb (l, (std::size_t) (t0 * fs) + lat, (std::size_t) (t1 * fs) + lat); };
    const double ref = rmsDb (music, 0, n);
    INFO ("before " << at (0.2, 0.45) - ref << " during " << at (0.7, 1.1) - ref << " after " << at (1.8, 1.95) - ref);
    CHECK (std::abs (at (0.2, 0.45) - ref) < 0.1);       // key quiet: unity
    CHECK (std::abs (at (0.7, 1.1) - ref + 12.0) < 0.5); // key loud: ducked by the range
    CHECK (std::abs (at (1.8, 1.95) - ref) < 0.1);       // returned after hold + release
}

TEST_CASE ("Adaptive gate threshold follows the tracked floor plus the offset", "[zsca][gate][floor]")
{
    const double fs = 48000.0;
    // 6 s of noise at -50 dBFS RMS (a level an absolute -50 threshold would chatter on), then a phrase
    auto l = whiteNoise (fs, 8.0, -50.0, 9);
    mixInto (l, concat ({ silence (fs, 6.0), vowel (fs, 0.6, 150.0, -10.0) }), 0);
    auto p = gateOnly();
    p.gate.thresholdMode = ThresholdMode::Adaptive;
    p.gate.floorOffsetDb = 18.0;
    p.gate.rangeDb = 30.0;
    const auto out = render (p, l, l, fs, 512, 0, true);
    const auto tel = [&] (double t, int col) { return out.tel[(std::size_t) (t * fs) * kTelNumColumns + (std::size_t) col]; };
    INFO ("floor " << tel (5.0, kTelFloor) << " threshold " << tel (5.0, kTelGateThreshold));
    CHECK (std::abs (tel (5.0, kTelGateThreshold) - (tel (5.0, kTelFloor) + 18.0)) < 0.01);
    CHECK (rmsDb (out.l, (std::size_t) (4.0 * fs), (std::size_t) (5.8 * fs)) - rmsDb (l, (std::size_t) (4.0 * fs), (std::size_t) (5.8 * fs)) < -25.0);
    const auto v0 = (std::size_t) (6.1 * fs) + (std::size_t) out.latency, v1 = (std::size_t) (6.5 * fs) + (std::size_t) out.latency;
    CHECK (rmsDb (out.l, v0, v1) - rmsDb (l, v0 - (std::size_t) out.latency, v1 - (std::size_t) out.latency) > -0.5);
}

TEST_CASE ("Key EQ bell changes what the gate hears", "[zsca][gate]")
{
    const double fs = 48000.0;
    const auto n = (std::size_t) fs;
    Signal tone (n);
    for (std::size_t i = 0; i < n; ++i)
        tone[i] = (float) (dbAmp (-56.0) * std::sin (2.0 * kPi * 3000.0 * (double) i / fs));
    auto p = gateOnly();
    p.gate.thresholdDb = -50.0;
    p.gate.rangeDb = 40.0;
    p.sidechainHpfHz = 20.0;
    const auto plain = render (p, tone, tone, fs);
    p.sidechainBellHz = 3000.0;
    p.sidechainBellDb = 12.0;
    p.sidechainBellQ = 1.0;
    const auto boosted = render (p, tone, tone, fs);
    const double in = rmsDb (tone, 24000, 47000);
    CHECK (rmsDb (plain.l, 24000, 47000) - in < -30.0);  // -56 dB tone stays gated
    CHECK (rmsDb (boosted.l, 24000, 47000) - in > -0.5); // +12 dB on the key: the gate opens
}

TEST_CASE ("Chatter indicator: high for a level flapping around the threshold, low for speech", "[zsca][gate]")
{
    const double fs = 48000.0;
    // tone whose level alternates 6 dB above / 6 dB below the threshold every 60 ms
    const auto n = (std::size_t) (3.0 * fs);
    Signal flap (n);
    for (std::size_t i = 0; i < n; ++i)
    {
        const bool up = ((i / (std::size_t) (0.06 * fs)) % 2) == 0;
        flap[i] = (float) (dbAmp (up ? -34.0 : -46.0) * std::sin (2.0 * kPi * 500.0 * (double) i / fs));
    }
    auto p = gateOnly();
    p.gate.thresholdDb = -40.0;
    p.gate.hysteresisDb = 3.0;
    p.gate.holdMs = 5.0;
    p.gate.releaseMs = 20.0;
    p.gate.preservation = 0.0;
    ZscaProcessor proc;
    proc.setParameters (p);
    proc.prepare (fs, 512, 2);
    float maxChatter = 0.0f;
    Signal l = flap, r = flap;
    for (std::size_t off = 0; off < n; off += 512)
    {
        float* ch[] = { l.data() + off, r.data() + off };
        proc.process (ch, 2, nullptr, 0, (int) std::min<std::size_t> (512, n - off));
        if (off > (std::size_t) fs)
            maxChatter = std::max (maxChatter, proc.getBlockTelemetry().chatter);
    }
    CHECK (maxChatter >= 3.0f);

    auto speech = concat ({ vowel (fs, 0.35, 150.0, -12.0), silence (fs, 0.4), vowel (fs, 0.3, 170.0, -14.0), silence (fs, 0.5),
                            vowel (fs, 0.4, 140.0, -12.0), silence (fs, 0.6) });
    auto q = gateOnly();
    q.gate.thresholdDb = -40.0;
    ZscaProcessor proc2;
    proc2.setParameters (q);
    proc2.prepare (fs, 512, 2);
    float speechChatter = 0.0f;
    Signal sl = speech, sr = speech;
    for (std::size_t off = 0; off < speech.size(); off += 512)
    {
        float* ch[] = { sl.data() + off, sr.data() + off };
        proc2.process (ch, 2, nullptr, 0, (int) std::min<std::size_t> (512, speech.size() - off));
        speechChatter = std::max (speechChatter, proc2.getBlockTelemetry().chatter);
    }
    CHECK (speechChatter < 2.0f); // isolated re-openings are not chatter (indicator threshold: 3)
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

TEST_CASE ("Upward expander boosts above the threshold by (R - 1)(x - T), limited by the range", "[zsca][expander]")
{
    const double fs = 48000.0;
    for (const double level : { -40.0, -25.0, -20.0, -12.0 })
    {
        auto p = allOff();
        p.expander = { true, -30.0, 2.0, 0.0, 1.0, 20.0, 10.0, DetectorMode::Rms, ExpanderCharacter::Custom, 10.0, 0.0, ExpanderMode::Upward };
        p.floorMode = FloorMode::Manual;
        p.floorValueDb = -100.0;
        Signal s ((std::size_t) fs);
        for (std::size_t i = 0; i < s.size(); ++i)
            s[i] = (float) (dbAmp (level) * std::sin (2.0 * kPi * 1000.0 * (double) i / fs));
        const auto out = render (p, s, s, fs);
        const double gain = rmsDb (out.l, (std::size_t) (0.7 * fs), s.size()) - rmsDb (s, (std::size_t) (0.7 * fs), s.size());
        const double expected = std::min (10.0, std::max (0.0, level + 30.0)); // range 10 dB
        INFO ("level " << level << " gain " << gain);
        CHECK (std::abs (gain - expected) < 0.25);
    }
}

TEST_CASE ("Upward expansion in front of the limiter keeps the ceiling in every latency mode", "[zsca][expander][limiter]")
{
    const double fs = 48000.0;
    const auto lm = GENERATE (LatencyMode::Standard, LatencyMode::Compact, LatencyMode::Zero);
    auto p = allOff();
    p.latencyMode = lm;
    p.expander = { true, -30.0, 2.0, 6.0, 0.5, 80.0, 12.0, DetectorMode::Peak, ExpanderCharacter::Custom, 10.0, 0.0, ExpanderMode::Upward };
    p.floorMode = FloorMode::Manual;
    p.floorValueDb = -100.0;
    p.limiter.enabled = true;
    p.limiter.truePeak = false;
    Signal l = whiteNoise (fs, 1.0, -16.0, 51), r = whiteNoise (fs, 1.0, -16.0, 52);
    for (std::size_t i = 0; i < l.size(); ++i)
    {
        const double env = (i / (std::size_t) (0.05 * fs)) % 3 == 0 ? 1.0 : 0.15; // bursts the expander boosts
        l[i] = (float) (l[i] * env);
        r[i] = (float) (r[i] * env);
    }
    const auto out = render (p, l, r, fs, 512, 3);
    INFO ("latency mode " << latencyModeName (lm) << " peak " << std::max (peakDb (out.l), peakDb (out.r)));
    CHECK (std::max (peakDb (out.l), peakDb (out.r)) <= -1.0 + 1.0e-4);
    CHECK (out.safetyClamps == 0);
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

TEST_CASE ("True-peak limiting of broadband noise up to Nyquist stays within 0.05 dB of the ceiling", "[zsca][limiter][truepeak]")
{
    // Without the band guard the estimator cannot see content between 0.475 fs and Nyquist and the
    // output overshoots by up to ~0.6 dB; with it the residual is the estimator's own error.
    const double fs = GENERATE (44100.0, 96000.0);
    const auto os = GENERATE (Oversampling::X1, Oversampling::X8);
    auto p = allOff();
    p.limiter.enabled = true;
    p.limiter.inputDb = 12.0;
    p.limiter.oversampling = os;
    Signal l = whiteNoise (fs, 1.0, -9.0, 41), r = whiteNoise (fs, 1.0, -9.0, 42);
    const auto out = render (p, l, r, fs);
    // reference: 16x with edges at 0.48 / 0.52 fs (the guarded signal has nothing above 0.475 fs)
    auto refTp = [] (const Signal& s) {
        PolyphaseInterpolator up;
        up.prepare (16, 100.0, 0.48, 0.52);
        double peak = 0.0;
        for (float v : s)
        {
            up.push (v);
            for (int k = 0; k < 16; ++k)
                peak = std::max (peak, std::abs (up.output (k)));
        }
        return 20.0 * std::log10 (std::max (peak, 1e-12));
    };
    const auto start = (std::size_t) (0.1 * fs);
    const double tp = std::max (refTp (Signal (out.l.begin() + (long) start, out.l.end())),
                                refTp (Signal (out.r.begin() + (long) start, out.r.end())));
    INFO ("fs " << fs << " os " << oversamplingName (os) << " true peak " << tp << " dBTP");
    CHECK (tp < -1.0 + 0.05);
    CHECK (out.safetyClamps == 0);
}

TEST_CASE ("Loudness: K-weighting and the EBU Tech 3341 reference cases", "[loudness]")
{
    // K-weighting equals the BS.1770 48 kHz coefficients
    LoudnessMeter m;
    m.prepare (48000.0, 2);
    Biquad s1 { 1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, 0.73248077421585 };
    Biquad s2 { 1.0, -2.0, 1.0, -1.99004745483398, 0.99007225036621 };
    for (const double f : { 20.0, 50.0, 100.0, 1000.0, 2000.0, 5000.0, 10000.0, 20000.0 })
        CHECK (std::abs (m.kWeightingDb (f) - amplitudeToDb (s1.magnitudeAt (f / 48000.0) * s2.magnitudeAt (f / 48000.0))) < 0.01);

    const double fs = GENERATE (44100.0, 48000.0);
    auto measure = [fs] (std::initializer_list<std::pair<double, double>> parts) { // (seconds, dBFS) of 1 kHz
        LoudnessMeter lm;
        lm.prepare (fs, 2);
        std::size_t i = 0;
        for (const auto& [sec, db] : parts)
            for (std::size_t k = 0; k < (std::size_t) (sec * fs); ++k, ++i)
            {
                const double v = dbAmp (db) * std::sin (2.0 * kPi * 1000.0 * (double) i / fs);
                const double x[2] = { v, v };
                lm.process (x, 2);
            }
        return lm;
    };
    const auto a = measure ({ { 20.0, -23.0 } });   // case 1: -23 dBFS stereo -> -23.0 LUFS
    CHECK (std::abs (a.momentaryLufs() + 23.0) < 0.1);
    CHECK (std::abs (a.shortTermLufs() + 23.0) < 0.1);
    CHECK (std::abs (a.integratedLufs() + 23.0) < 0.1);
    const auto b = measure ({ { 10.0, -36.0 }, { 60.0, -23.0 }, { 10.0, -36.0 } }); // case 3: relative gate
    CHECK (std::abs (b.integratedLufs() + 23.0) < 0.1);
    const auto c = measure ({ { 10.0, -72.0 }, { 10.0, -36.0 }, { 60.0, -23.0 }, { 10.0, -36.0 }, { 10.0, -72.0 } }); // case 4
    CHECK (std::abs (c.integratedLufs() + 23.0) < 0.1);
}

TEST_CASE ("Delta listen: processed output plus the delta equals the input", "[zsca][delta]")
{
    const double fs = 48000.0;
    const auto lm = GENERATE (LatencyMode::Standard, LatencyMode::Compact);
    auto l = concat ({ whiteNoise (fs, 0.3, -55.0, 81), vowel (fs, 0.5, 150.0, -3.0), whiteNoise (fs, 0.4, -55.0, 82) });
    auto r = concat ({ whiteNoise (fs, 0.3, -57.0, 83), vowel (fs, 0.5, 180.0, -4.0), whiteNoise (fs, 0.4, -56.0, 84) });
    auto p = modeDefaults (ZscaMode::Podcast);
    p.latencyMode = lm;
    p.limiter.truePeak = false;
    p.limiter.inputDb = 6.0; // the limiter works on the vowel
    p.limiter.softClip = 0.0;
    const auto y = render (p, l, r, fs);
    p.deltaListen = DeltaListen::Total;
    const auto d = render (p, l, r, fs);
    p.deltaListen = DeltaListen::Downward;
    const auto dd = render (p, l, r, fs);
    p.deltaListen = DeltaListen::Limiter;
    const auto dl = render (p, l, r, fs);
    const auto lat = (std::size_t) y.latency;
    double worst = 0.0, worstParts = 0.0;
    for (std::size_t i = lat + 4800; i < l.size(); ++i)
    {
        worst = std::max (worst, std::abs ((double) y.l[i] + d.l[i] - l[i - lat]));
        worstParts = std::max (worstParts, std::abs ((double) dd.l[i] + dl.l[i] - d.l[i]));
    }
    INFO ("latency mode " << latencyModeName (lm) << " worst |y + delta - x| " << worst);
    CHECK (worst < 1.0e-5);
    CHECK (worstParts < 1.0e-5);
}

TEST_CASE ("Loudness-matched bypass plays the dry signal at the processed loudness", "[zsca][loudness]")
{
    const double fs = 48000.0;
    auto p = allOff();
    p.outputGainDb = -6.0; // the "processing" makes it 6 dB quieter
    p.loudnessMatch = true;
    ZscaProcessor proc;
    proc.setParameters (p);
    proc.prepare (fs, 512, 2);
    auto noise = whiteNoise (fs, 16.0, -20.0, 91);
    Signal l = noise, r = noise;
    for (std::size_t off = 0; off < l.size(); off += 512)
    {
        if (off == (std::size_t) (12.0 * fs) / 512 * 512)
        {
            p.bypass = true;
            proc.setParameters (p);
        }
        float* ch[] = { l.data() + off, r.data() + off };
        proc.process (ch, 2, nullptr, 0, (int) std::min<std::size_t> (512, l.size() - off));
    }
    INFO ("match gain " << proc.getLoudness().matchGainDb << " dB");
    CHECK (std::abs (proc.getLoudness().matchGainDb + 6.0) < 0.2);
    const double before = rmsDb (l, (std::size_t) (10.0 * fs), (std::size_t) (11.5 * fs));
    const double after = rmsDb (l, (std::size_t) (14.0 * fs), (std::size_t) (15.5 * fs));
    CHECK (std::abs (after - before) < 0.3); // bypassed, but at the processed loudness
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

TEST_CASE ("Floor tracker: continuous tonal program never raises the floor, a steady hum is acquired", "[zsca][floor]")
{
    const double fs = 48000.0;
    auto p = gateOnly();
    p.gate.enabled = false;
    p.floorMode = FloorMode::Auto;
    p.mode = ZscaMode::Singing;
    // 3 s of noise (-60 dBFS RMS: -57 on the AES17 scale), then 30 s of legato "singing" without
    // pauses: a harmonic tone gliding between notes, with vibrato and slow dynamics.
    const auto n = (std::size_t) (33.0 * fs);
    Signal x = whiteNoise (fs, 33.0, -60.0, 101);
    double phase = 0.0;
    for (std::size_t i = (std::size_t) (3.0 * fs); i < n; ++i)
    {
        const double t = (double) i / fs;
        const double note = 196.0 * std::pow (2.0, (double) ((int) (t * 1.3) % 7) / 12.0);
        phase += 2.0 * kPi * note * (1.0 + 0.006 * std::sin (2.0 * kPi * 5.5 * t)) / fs;
        double v = 0.0;
        for (int k = 1; k <= 10; ++k)
            v += std::sin (k * phase) / k;
        x[i] += (float) (0.12 * v * std::pow (10.0, (-6.0 * (1.0 + std::sin (2.0 * kPi * t / 7.0))) / 20.0));
    }
    const auto out = render (p, x, x, fs, 512, 0, true);
    double worst = -200.0;
    for (std::size_t i = (std::size_t) (4.0 * fs); i < n; i += 480)
        worst = std::max (worst, (double) out.tel[i * kTelNumColumns + kTelFloor]);
    INFO ("highest floor estimate during the singing " << worst << " dB (noise -57 dB)");
    CHECK (worst < -57.0 + 6.0);

    // A steady 100 Hz hum with harmonics appears at 5 s (-45 dBFS RMS): acquired within 10 s.
    const auto m = (std::size_t) (25.0 * fs);
    Signal h = whiteNoise (fs, 25.0, -60.0, 102);
    std::vector<double> hum (m, 0.0);
    double e = 0.0;
    for (std::size_t i = 0; i < m; ++i)
    {
        const double t = (double) i / fs;
        for (int k = 1; k <= 11; ++k)
            hum[i] += std::sin (2.0 * kPi * 100.0 * k * t) / k;
        e += hum[i] * hum[i];
    }
    const double g = dbAmp (-45.0) / std::sqrt (e / (double) m);
    for (std::size_t i = (std::size_t) (5.0 * fs); i < m; ++i)
        h[i] += (float) (g * hum[i]);
    const auto outH = render (p, h, h, fs, 512, 0, true);
    const double at15 = outH.tel[(std::size_t) (15.0 * fs) * kTelNumColumns + kTelFloor];
    INFO ("floor 10 s after the hum started " << at15 << " dB (hum -42 dB AES17)");
    CHECK (at15 > -42.0 - 3.0);
}

TEST_CASE ("Reported latency equals the measured delay of an impulse", "[zsca]")
{
    const double fs = GENERATE (44100.0, 96000.0);
    auto p = modeDefaults (ZscaMode::Podcast);
    p.gate.enabled = p.expander.enabled = false;
    p.limiter.enabled = true;
    p.limiter.inputDb = 0.0;
    // The true-peak band guard (an IIR low-pass, 0.27 samples of group delay at low frequencies)
    // spreads an impulse over two samples; the integer latency is measured without it.
    p.limiter.tpGuard = false;
    Signal s ((std::size_t) (0.2 * fs), 0.0f);
    s[1000] = 0.25f;
    const auto out = render (p, s, s, fs);
    CHECK ((int) argmaxAbs (out.l) - 1000 == out.latency);
    // With the guard on (the default) and true peak off the guard is out of the signal path while the
    // latency is the true-peak one (Standard does not change latency with the true-peak switch).
    p.limiter.tpGuard = true;
    p.limiter.truePeak = false;
    const auto on = render (p, s, s, fs);
    CHECK ((int) argmaxAbs (on.l) - 1000 == on.latency);
    if (fs > 44100.0)
        CHECK (on.latency < out.latency); // the audio-band interpolators are shorter
    else
        CHECK (on.latency == out.latency);
}

TEST_CASE ("Compact and Zero latency modes: latency, alignment and ceiling", "[zsca][limiter][latency]")
{
    const double fs = GENERATE (44100.0, 96000.0);
    const auto mode = GENERATE (LatencyMode::Compact, LatencyMode::Zero);
    auto p = modeDefaults (ZscaMode::Podcast);
    p.latencyMode = mode;
    p.gate.enabled = p.expander.enabled = false;
    p.limiter.inputDb = 0.0;
    const int la = (int) std::lround (p.lookaheadMs * 1.0e-3 * fs), w = (int) std::lround (p.limiter.lookaheadMs * 1.0e-3 * fs);
    const int expected = mode == LatencyMode::Zero ? 0 : std::max (la, w); // 1x: no oversampler latency

    Signal s ((std::size_t) (0.2 * fs), 0.0f);
    s[1000] = 0.25f;
    const auto imp = render (p, s, s, fs);
    CHECK (imp.latency == expected);
    CHECK ((int) argmaxAbs (imp.l) - 1000 == expected);

    // Loud broadband material with the gate and expander active: the sample peak never exceeds the
    // ceiling and the safety clamp never acts (the limiter's demand is an upper bound).
    auto q = modeDefaults (ZscaMode::Podcast);
    q.latencyMode = mode;
    q.limiter.inputDb = 12.0;
    q.limiter.ceilingDb = q.limiter.thresholdDb = -1.0;
    Signal l = whiteNoise (fs, 1.0, -12.0, 11), r = whiteNoise (fs, 1.0, -12.0, 12);
    for (std::size_t i = 0; i < l.size(); ++i)
    {
        const double env = (i / (std::size_t) (0.1 * fs)) % 2 == 0 ? 1.0 : 0.02; // bursts for the gate
        l[i] = (float) (l[i] * env);
        r[i] = (float) (r[i] * env);
    }
    const auto out = render (q, l, r, fs, 512, 7);
    CHECK (peakDb (out.l) <= -1.0 + 1.0e-4);
    CHECK (peakDb (out.r) <= -1.0 + 1.0e-4);
    CHECK (out.safetyClamps == 0);
}

TEST_CASE ("Fixed latency always reports the maximum and the output stays aligned to it", "[zsca][latency]")
{
    const double fs = 48000.0;
    auto p = allOff();
    p.limiter.enabled = true;
    p.limiter.tpGuard = false;
    p.fixedLatency = true;
    ZscaProcessor proc;
    proc.setParameters (p);
    proc.prepare (fs, 512, 2);
    const int maxLatency = proc.getMaxLatencySamples();
    CHECK (proc.getLatencySamples() == maxLatency);
    for (const auto lm : { LatencyMode::Standard, LatencyMode::Compact, LatencyMode::Zero, LatencyMode::CompactTp })
    {
        p.latencyMode = lm;
        p.lookaheadMs = lm == LatencyMode::Compact ? 7.0 : 2.0;
        proc.setParameters (p);
        CHECK (proc.getLatencySamples() == maxLatency);
    }
    p.latencyMode = LatencyMode::Compact;
    p.lookaheadMs = 3.0;
    Signal s ((std::size_t) (0.3 * fs), 0.0f);
    s[2000] = 0.25f;
    const auto out = render (p, s, s, fs);
    CHECK (out.latency == maxLatency);
    CHECK ((int) argmaxAbs (out.l) - 2000 == maxLatency);
}

TEST_CASE ("Ceiling-safe output: positive output gain cannot push the output past the ceiling", "[zsca][limiter]")
{
    const double fs = 48000.0;
    auto p = allOff();
    p.limiter.enabled = true;
    p.limiter.truePeak = false;
    p.limiter.ceilingDb = p.limiter.thresholdDb = -1.0;
    p.outputGainDb = 6.0;
    Signal loud = whiteNoise (fs, 1.0, -6.0, 21);
    const auto safe = render (p, loud, loud, fs);
    CHECK (peakDb (safe.l) <= -1.0 + 1.0e-4);
    CHECK (safe.safetyClamps == 0);

    p.outputSafe = false; // classic post-limiter gain: the documented alternative
    const auto unsafe = render (p, loud, loud, fs);
    CHECK (peakDb (unsafe.l) > 4.0);

    // Below the threshold the output gain is applied exactly in both modes.
    p.outputSafe = true;
    Signal quiet ((std::size_t) fs);
    for (std::size_t i = 0; i < quiet.size(); ++i)
        quiet[i] = (float) (0.03 * std::sin (2.0 * kPi * 1000.0 * (double) i / fs));
    const auto q = render (p, quiet, quiet, fs);
    CHECK (std::abs (rmsDb (q.l, 24000, 40000) - rmsDb (quiet, 24000, 40000) - 6.0) < 0.01);
}

TEST_CASE ("Every release style keeps the ceiling without safety clamps", "[zsca][limiter]")
{
    const double fs = 48000.0;
    const auto style = GENERATE (ReleaseStyle::Mode, ReleaseStyle::Clean, ReleaseStyle::Smooth, ReleaseStyle::Punchy, ReleaseStyle::Dense);
    auto p = allOff();
    p.limiter.enabled = true;
    p.limiter.inputDb = 12.0;
    p.limiter.releaseStyle = style;
    Signal l = whiteNoise (fs, 1.0, -14.0, 31), r = whiteNoise (fs, 1.0, -14.0, 32);
    const auto out = render (p, l, r, fs, 256);
    CHECK (out.safetyClamps == 0);
    CHECK (peakDb (out.l) <= -1.0 + 1.0e-4);
}

TEST_CASE ("True-peak band guard: flat passband, -80 dB stopband", "[limiter]")
{
    Cheby2Lowpass<7> g;
    g.design (LimiterEngine::kGuardOrder, LimiterEngine::kGuardAttenuationDb, LimiterEngine::kGuardStopEdge);
    CHECK (std::abs (amplitudeToDb (g.magnitudeAt (0.0))) < 1.0e-9);
    for (const double f : { 0.01, 0.1, 0.3, 0.4, 0.45, 0.46 })
        CHECK (amplitudeToDb (g.magnitudeAt (f)) > -0.01);
    for (double f = 0.475; f <= 0.5; f += 0.0005)
        CHECK (amplitudeToDb (g.magnitudeAt (f)) < -79.9);
}

TEST_CASE ("Soft clipper ADAA: exact residual antiderivative, lower aliasing", "[limiter]")
{
    const double c = 0.5;
    for (double v = -1.5; v <= 1.5; v += 0.0137)
    {
        const double h = 1.0e-6;
        const double d = (LimiterEngine::softClipResidualIntegral (v + h, c) - LimiterEngine::softClipResidualIntegral (v - h, c)) / (2.0 * h);
        CHECK (std::abs (d - (LimiterEngine::softClipSample (v, c) - v)) < 1.0e-6);
    }
    const double fs = 48000.0;
    const std::size_t n = 48000;
    auto clip = [&] (double f0, Signal& plain, Signal& adaa) {
        plain.assign (n, 0.0f);
        adaa.assign (n, 0.0f);
        double prev = 0.0;
        for (std::size_t i = 0; i < n; ++i)
        {
            const double x = 2.0 * c * std::sin (2.0 * kPi * f0 * (double) i / fs); // 6 dB over the clip level
            plain[i] = (float) LimiterEngine::softClipSample (x, c);
            adaa[i] = (float) LimiterEngine::softClipAdaa (x, prev, c);
        }
    };
    const auto level = [&] (const Signal& s, double f) { return goertzelDb (s, 4800, 48000, f / fs); };
    Signal plain, adaa;
    // 7.3 kHz: the 5th and 7th harmonics alias to 11.5 kHz and 3.1 kHz; ADAA lowers both (measured
    // about 22-25 dB).
    clip (7300.0, plain, adaa);
    INFO ("alias 11.5 kHz plain " << level (plain, 11500.0) << " adaa " << level (adaa, 11500.0));
    INFO ("alias 3.1 kHz plain " << level (plain, 3100.0) << " adaa " << level (adaa, 3100.0));
    CHECK (level (adaa, 11500.0) < level (plain, 11500.0) - 15.0);
    CHECK (level (adaa, 3100.0) < level (plain, 3100.0) - 15.0);
    // At typical clipping frequencies the clipper's harmonic content is unchanged. (At high
    // frequencies the residual is low-passed by cos(pi f / fs) and offset by half a sample, so heavy
    // clipping of treble is slightly softer: documented in DSP_MATHEMATICS 7.6.)
    clip (1200.0, plain, adaa);
    CHECK (std::abs (level (adaa, 1200.0) - level (plain, 1200.0)) < 0.1);
    CHECK (std::abs (level (adaa, 3600.0) - level (plain, 3600.0)) < 0.5);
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

TEST_CASE ("5.1 surround: all modules off is bit-exact, full link gives one gain to every channel", "[zsca][surround]")
{
    const double fs = 48000.0;
    constexpr int C = 6;
    const auto n = (std::size_t) fs;
    std::vector<Signal> in ((std::size_t) C);
    for (int c = 0; c < C; ++c)
        in[(std::size_t) c] = c == 0 ? concat ({ silence (fs, 0.3), vowel (fs, 0.4, 150.0, -10.0), silence (fs, 0.3) })
                                     : whiteNoise (fs, 1.0, -60.0 - 2.0 * c, 60u + (unsigned) c);
    auto run = [&] (const ZscaParameters& p, std::vector<Signal> io) {
        ZscaProcessor proc;
        proc.setParameters (p);
        proc.prepare (fs, 512, C);
        for (std::size_t off = 0; off < n; off += 512)
        {
            float* ch[C];
            for (int c = 0; c < C; ++c)
                ch[c] = io[(std::size_t) c].data() + off;
            proc.process (ch, C, nullptr, 0, (int) std::min<std::size_t> (512, n - off));
        }
        return std::make_pair (io, proc.getLatencySamples());
    };
    const auto [off, latOff] = run (allOff(), in);
    for (int c = 0; c < C; ++c)
        for (std::size_t i = (std::size_t) latOff; i < n; ++i)
            REQUIRE (off[(std::size_t) c][i] == in[(std::size_t) c][i - (std::size_t) latOff]);

    auto p = gateOnly();
    p.stereoLink = 1.0;
    p.gate.thresholdDb = -40.0;
    const auto [lin, lat] = run (p, in);
    // the voice in the centre channel opens the gate for every channel: same gain on each
    for (std::size_t i = (std::size_t) lat + 2000; i < n; i += 997)
    {
        const double ref = (double) in[1][i - (std::size_t) lat];
        if (std::abs (ref) < 1.0e-4)
            continue;
        const double g1 = lin[1][i] / ref;
        for (int c = 2; c < C; ++c)
        {
            const double r = (double) in[(std::size_t) c][i - (std::size_t) lat];
            if (std::abs (r) > 1.0e-4)
                CHECK (std::abs (lin[(std::size_t) c][i] / r - g1) < 1.0e-4);
        }
    }
}

TEST_CASE ("M/S mode gates the side independently of the mid", "[zsca][stereo]")
{
    const double fs = 48000.0;
    // mid: a voice; side: noise bursts at -45 dBFS that a linked L/R gate would let through with the voice
    auto voice = concat ({ silence (fs, 0.2), vowel (fs, 0.6, 150.0, -8.0), silence (fs, 0.2) });
    auto side = whiteNoise (fs, 1.0, -45.0, 71);
    Signal l (voice.size()), r (voice.size());
    for (std::size_t i = 0; i < l.size(); ++i)
    {
        l[i] = voice[i] + side[i];
        r[i] = voice[i] - side[i];
    }
    auto p = gateOnly();
    p.stereoMode = StereoMode::MidSide;
    p.stereoLink = 0.0;
    p.gate.thresholdDb = -30.0;
    p.gate.rangeDb = 40.0;
    const auto out = render (p, l, r, fs);
    const auto lat = (std::size_t) out.latency;
    // during the voice: mid passes, side (below threshold on its own) is gated
    double mIn = 0.0, sIn = 0.0, mOut = 0.0, sOut = 0.0;
    for (std::size_t i = (std::size_t) (0.4 * fs); i < (std::size_t) (0.7 * fs); ++i)
    {
        mIn += 0.25 * std::pow ((double) l[i] + r[i], 2.0);
        sIn += 0.25 * std::pow ((double) l[i] - r[i], 2.0);
        mOut += 0.25 * std::pow ((double) out.l[i + lat] + out.r[i + lat], 2.0);
        sOut += 0.25 * std::pow ((double) out.l[i + lat] - out.r[i + lat], 2.0);
    }
    INFO ("mid change " << 10.0 * std::log10 (mOut / mIn) << " dB, side change " << 10.0 * std::log10 (sOut / sIn) << " dB");
    CHECK (10.0 * std::log10 (mOut / mIn) > -0.2);
    CHECK (10.0 * std::log10 (sOut / sIn) < -30.0);

    // compact latency + M/S + limiter: still ceiling-safe
    p.latencyMode = LatencyMode::Compact;
    p.limiter.enabled = true;
    p.limiter.truePeak = false;
    p.limiter.inputDb = 14.0;
    const auto lim = render (p, l, r, fs, 256);
    CHECK (std::max (peakDb (lim.l), peakDb (lim.r)) <= -1.0 + 1.0e-4);
    CHECK (lim.safetyClamps == 0);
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

TEST_CASE ("Compact TP: latency, alignment and the true-peak ceiling with the gate active", "[zsca][limiter][latency][truepeak]")
{
    const double fs = GENERATE (44100.0, 48000.0, 96000.0);
    const auto os = GENERATE (Oversampling::X1, Oversampling::X4);
    auto p = modeDefaults (ZscaMode::Podcast);
    p.latencyMode = LatencyMode::CompactTp;
    p.gate.enabled = p.expander.enabled = false;
    p.limiter.inputDb = 0.0;
    p.limiter.tpGuard = false; // integer delay for the impulse (above 44.1 kHz: the full-band interpolators)
    p.limiter.oversampling = os;
    LimiterEngine lim;
    lim.prepare (fs, 2);
    const int la = (int) std::lround (p.lookaheadMs * 1.0e-3 * fs);
    const int expected = std::max (la, lim.latencyFor (p.limiter.lookaheadMs * 1.0e-3, os, LimiterEngine::Topology::Compact, true, true))
                         + lim.compactVerifyLatencyFor (os, true);
    Signal s ((std::size_t) (0.2 * fs), 0.0f);
    s[1000] = 0.25f;
    const auto imp = render (p, s, s, fs);
    CHECK (imp.latency == expected);
    CHECK ((int) argmaxAbs (imp.l) - 1000 == expected);

    // Loud broadband bursts with the gate and expander working: inter-sample peaks at the ceiling,
    // no safety clamp (the verification runs after the downward gains, whose ramps it covers).
    auto q = modeDefaults (ZscaMode::Podcast);
    q.latencyMode = LatencyMode::CompactTp;
    q.limiter.oversampling = os;
    q.limiter.inputDb = 12.0;
    q.limiter.ceilingDb = q.limiter.thresholdDb = -1.0;
    Signal l = whiteNoise (fs, 1.0, -12.0, 21), r = whiteNoise (fs, 1.0, -12.0, 22);
    for (std::size_t i = 0; i < l.size(); ++i)
    {
        const double env = (i / (std::size_t) (0.1 * fs)) % 2 == 0 ? 1.0 : 0.02;
        l[i] = (float) (l[i] * env);
        r[i] = (float) (r[i] * env);
    }
    const auto out = render (q, l, r, fs, 512, 9);
    const auto start = (std::size_t) (0.05 * fs);
    const double tp = std::max (referenceTruePeakDb (Signal (out.l.begin() + (long) start, out.l.end())),
                                referenceTruePeakDb (Signal (out.r.begin() + (long) start, out.r.end())));
    INFO ("fs " << fs << " true peak " << tp << " dBTP");
    CHECK (tp <= -1.0 + 0.05);
    CHECK (out.safetyClamps == 0);
}

TEST_CASE ("Band of the true-peak chain: v0.2 at 44.1 kHz, shorter filters above, guard delay <= 12.5 us", "[limiter][truepeak]")
{
    const auto b441 = LimiterEngine::tpBandFor (44100.0);
    CHECK (b441.guardOrder == LimiterEngine::kGuardOrder);
    CHECK (b441.guardStop == LimiterEngine::kGuardStopEdge);
    CHECK (b441.tpPass == LimiterEngine::kTpPassEdge);
    CHECK (b441.osPass == LimiterEngine::kOsPassEdge);
    for (const double fs : { 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 })
    {
        const auto b = LimiterEngine::tpBandFor (fs);
        INFO ("fs " << fs << " order " << b.guardOrder << " stop " << b.guardStop * fs);
        CHECK (b.guardOrder <= LimiterEngine::kGuardMaxOrder);
        CHECK (b.guardStop * fs >= LimiterEngine::kGuardMinStopHz - 1.0e-6);
        CHECK (b.guardStop < LimiterEngine::kGuardStopEdge); // a wider transition than v0.2
        CHECK (b.tpPass == std::min (LimiterEngine::kTpPassEdge, b.guardStop));
        Cheby2Lowpass<LimiterEngine::kGuardMaxOrder / 2> g;
        g.design (b.guardOrder, LimiterEngine::kGuardAttenuationDb, b.guardStop);
        CHECK (g.groupDelayAtDc() / fs <= LimiterEngine::kGuardMaxDelayS);
        CHECK (20.0 * std::log10 (g.magnitudeAt (20000.0 / fs)) > -0.02);              // audio band flat
        CHECK (20.0 * std::log10 (g.magnitudeAt (LimiterEngine::kAudioBandHz / fs)) > -0.0112);
        CHECK (20.0 * std::log10 (g.magnitudeAt (b.guardStop)) < -79.9);              // stopband
        CHECK (20.0 * std::log10 (g.magnitudeAt (0.499)) < -79.9);
        // the latency of the limiter is lower than with the v0.2 band
        LimiterEngine lim;
        lim.prepare (fs, 2);
        CHECK (lim.latencyFor (0.0015, Oversampling::X4) < (int) std::lround (0.0015 * fs) + 64 + 39 + 36 + 36);
    }
}

TEST_CASE ("Band guard off above 44.1 kHz: the full-band true-peak interpolators of v0.2", "[zsca][limiter][truepeak][latency]")
{
    // Without the guard nothing removes the content above the audio band, which the audio-band
    // interpolators misread (measured in v0.3 development: bright noise up to 0.46 dB higher than
    // v0.2.0 at 96 kHz). Above 44.1 kHz the guard switch therefore also selects the full-band set
    // (the v0.2 design) and its latency; at 44.1 kHz both sets are the same.
    {
        LimiterEngine lim;
        lim.prepare (44100.0, 2);
        CHECK_FALSE (lim.hasFullBandSet());
        CHECK (lim.latencyFor (0.0015, Oversampling::X4)
               == lim.latencyFor (0.0015, Oversampling::X4, LimiterEngine::Topology::Standard, false, true));
    }
    {
        LimiterEngine lim;
        lim.prepare (48000.0, 2);
        REQUIRE (lim.hasFullBandSet());
        CHECK (lim.latencyFor (0.0015, Oversampling::X1) == 144);
        CHECK (lim.latencyFor (0.0015, Oversampling::X1, LimiterEngine::Topology::Standard, false, true) == 183); // v0.2.0
    }
    // The processor: Podcast at 48 kHz, 216 samples with the guard, 255 (v0.2.0) without.
    auto p = modeDefaults (ZscaMode::Podcast);
    p.limiter.enabled = true;
    const Signal z ((std::size_t) (0.05 * 48000.0), 0.0f);
    CHECK (render (p, z, z, 48000.0).latency == 216);
    p.limiter.tpGuard = false;
    CHECK (render (p, z, z, 48000.0).latency == 255);
    p.latencyMode = LatencyMode::CompactTp;
    const int compactOff = render (p, z, z, 48000.0).latency;
    p.limiter.tpGuard = true;
    CHECK (render (p, z, z, 48000.0).latency == 144);
    CHECK (compactOff > 144);
    p.latencyMode = LatencyMode::Compact; // sample peak: the guard does not change the latency
    const int compactOn = render (p, z, z, 48000.0).latency;
    p.limiter.tpGuard = false;
    CHECK (render (p, z, z, 48000.0).latency == compactOn);

    // Accuracy without the guard at 96 kHz, broadband noise up to Nyquist: the full-band set reads
    // the peaks the audio-band set misses.
    const double fs = 96000.0;
    const Signal noise = whiteNoise (fs, 1.0, -9.0, 77);
    auto run = [&] (bool fullBand) {
        LimiterEngine lim;
        lim.prepare (fs, 1);
        LimiterEngine::Config c;
        c.inputDb = 12.0;
        c.thresholdDb = c.ceilingDb = -1.0;
        c.truePeak = true;
        c.tpGuard = false;
        c.oversampling = Oversampling::X1;
        c.fullBandTp = fullBand;
        lim.setConfig (c);
        lim.reset();
        Signal out;
        out.reserve (noise.size());
        for (const float v : noise)
        {
            double x = v;
            lim.process (&x, 1);
            out.push_back ((float) x);
        }
        return referenceTruePeakDb (Signal (out.begin() + (long) (0.1 * fs), out.end()));
    };
    const double full = run (true), audio = run (false);
    INFO ("guard off, 96 kHz: full-band set " << full << " dBTP, audio-band set " << audio << " dBTP");
    CHECK (full < audio - 0.1);
}

TEST_CASE ("AVX and SSE2 kernels give bit-identical output", "[zsca][simd]")
{
    if (! simd::cpuSupportsAvx())
        SUCCEED ("no AVX on this CPU");
    else
    {
        auto p = modeDefaults (ZscaMode::Podcast);
        p.limiter.oversampling = Oversampling::X8;
        p.limiter.softClip = 0.4;
        p.limiter.inputDb = 6.0;
        const double fs = 48000.0;
        const Signal l = whiteNoise (fs, 1.0, -10.0, 31), r = whiteNoise (fs, 1.0, -12.0, 32);
        simd::setAvxEnabled (true);
        REQUIRE (simd::avxActive());
        const auto a = render (p, l, r, fs);
        simd::setAvxEnabled (false);
        const auto b = render (p, l, r, fs);
        simd::setAvxEnabled (true);
        CHECK (a.l == b.l);
        CHECK (a.r == b.r);
    }
}

TEST_CASE ("Limiter delta listen holds the limiter's work, not the band guard's phase", "[zsca][delta][truepeak]")
{
    // A quiet signal (no gain reduction) through the true-peak limiter with the guard: the delta of
    // the limiter is (practically) silent; before v0.3 it held the guard's phase response.
    const double fs = 48000.0;
    auto p = allOff();
    p.limiter.enabled = true;
    p.limiter.truePeak = true;
    p.limiter.tpGuard = true;
    p.deltaListen = DeltaListen::Limiter;
    const Signal l = whiteNoise (fs, 1.0, -30.0, 41), r = whiteNoise (fs, 1.0, -30.0, 42);
    const auto out = render (p, l, r, fs);
    const auto start = (std::size_t) (0.1 * fs);
    CHECK (rmsDb (out.l, start, out.l.size()) < -30.0 - 100.0);
}

TEST_CASE ("Output true-peak meter: skipped while metering is off, the same maximum otherwise", "[zsca][meter]")
{
    // pushAbove: the running maximum is the same as with push() at every step
    TruePeakEstimatorHB a, b;
    a.prepare (4, 60.0, 0.40);
    b.prepare (4, 60.0, 0.40);
    std::mt19937 rng (5);
    std::normal_distribution<double> nd (0.0, 0.2);
    double ma = 0.0, mb = 0.0;
    for (int i = 0; i < 48000; ++i)
    {
        const double x = nd (rng) * (i % 4800 < 2400 ? 1.0 : 0.05);
        ma = std::max (ma, a.push (x));
        mb = std::max (mb, b.pushAbove (x, mb));
        REQUIRE (ma == mb);
        if (i % 512 == 0)
            ma = mb = 0.0; // block maxima
    }
    // metering off: no true-peak measurement in the block telemetry
    ZscaProcessor proc;
    proc.setParameters (allOff());
    proc.prepare (48000.0, 512, 2);
    proc.setMeteringActive (false);
    Signal l = whiteNoise (48000.0, 0.1, -10.0, 51), r = l;
    float* ch[] = { l.data(), r.data() };
    proc.process (ch, 2, nullptr, 0, 512);
    CHECK (proc.getBlockTelemetry().outputTruePeak == 0.0f);
    proc.setMeteringActive (true);
    proc.process (ch, 2, nullptr, 0, 512);
    CHECK (proc.getBlockTelemetry().outputTruePeak > 0.0f);
}
