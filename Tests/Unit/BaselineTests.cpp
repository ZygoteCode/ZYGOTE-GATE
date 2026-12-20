#include "DSP/Baselines/Baselines.h"
#include "Support/TestSignals.h"

#include <catch2/catch_test_macros.hpp>

using namespace zygote::dsp;
using namespace zygote::test;

namespace
{
std::vector<float> runGate (BaselineGate& g, Signal s)
{
    std::vector<float> gain (s.size());
    float* ch[] = { s.data() };
    g.process (ch, 1, (int) s.size(), gain.data());
    return gain;
}
} // namespace

TEST_CASE ("Baseline gate opens above threshold and closes after hysteresis and hold", "[baseline]")
{
    const double fs = 48000.0;
    BaselineGate gate;
    BaselineGate::Settings s;
    s.thresholdDb = -40.0;
    s.hysteresisDb = 6.0;
    s.rangeDb = 60.0;
    s.attackMs = 0.2;
    s.holdMs = 50.0;
    s.releaseMs = 20.0;
    gate.setSettings (s);
    gate.prepare (fs);

    // -30 dBFS tone (open) then -43 dBFS (between thresholds: stays open) then -50 dBFS (closes).
    auto sig = concat ({ vowel (fs, 0.3, 200.0, -30.0), vowel (fs, 0.3, 200.0, -43.0), vowel (fs, 0.6, 200.0, -50.0) });
    const auto g = runGate (gate, sig);
    CHECK (g[(std::size_t) (0.25 * fs)] > -0.1f);               // open
    CHECK (g[(std::size_t) (0.55 * fs)] > -0.1f);               // hysteresis keeps it open
    CHECK (g[(std::size_t) (0.6 * fs + 0.04 * fs)] > -0.1f);    // still in hold
    CHECK (g[(std::size_t) (1.15 * fs)] < -59.0f);              // closed to the range
}

TEST_CASE ("Baseline expander static curve: ratio, knee continuity and range", "[baseline]")
{
    const double t = -40.0;
    CHECK (BaselineExpander::staticGainDb (-30.0, t, 2.0, 0.0, 60.0) == 0.0);
    CHECK (BaselineExpander::staticGainDb (-50.0, t, 2.0, 0.0, 60.0) == -10.0);
    CHECK (BaselineExpander::staticGainDb (-50.0, t, 4.0, 0.0, 60.0) == -30.0);
    CHECK (BaselineExpander::staticGainDb (-90.0, t, 4.0, 0.0, 20.0) == -20.0);
    // Soft knee: continuous at both knee edges and equal to the hard curve outside the knee.
    const double k = 10.0;
    CHECK (std::abs (BaselineExpander::staticGainDb (t + 0.5 * k + 1.0e-9, t, 3.0, k, 60.0)) < 1.0e-6);
    CHECK (std::abs (BaselineExpander::staticGainDb (t - 0.5 * k, t, 3.0, k, 60.0) - (-2.0 * 0.5 * k)) < 1.0e-9);
    CHECK (BaselineExpander::staticGainDb (t - 20.0, t, 3.0, k, 60.0) == -40.0);
}

TEST_CASE ("Baseline limiters: the simple one overshoots, the lookahead one stays close", "[baseline]")
{
    const double fs = 48000.0;
    // Silence then a full-scale burst: the hardest case for a limiter without lookahead.
    auto make = [&] { return concat ({ silence (fs, 0.05), vowel (fs, 0.2, 150.0, 0.0), silence (fs, 0.05) }); };
    for (auto type : { BaselineLimiter::Type::Simple, BaselineLimiter::Type::Lookahead })
    {
        BaselineLimiter lim;
        BaselineLimiter::Settings s;
        s.type = type;
        s.ceilingDb = -6.0;
        lim.setSettings (s);
        lim.prepare (fs);
        auto x = make();
        float* ch[] = { x.data() };
        lim.process (ch, 1, (int) x.size());
        float peak = 0.0f;
        for (float v : x)
            peak = std::max (peak, std::abs (v));
        const double overshoot = 20.0 * std::log10 (peak) - s.ceilingDb;
        INFO ((type == BaselineLimiter::Type::Simple ? "simple" : "lookahead") << " overshoot " << overshoot << " dB");
        if (type == BaselineLimiter::Type::Simple)
            CHECK (overshoot > 0.5);
        else
            CHECK (overshoot < 0.6);
    }
}
