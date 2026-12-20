#include "DSP/Core/DelayLine.h"
#include "DSP/Filters/Halfband.h"
#include "DSP/Filters/Polyphase.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <random>
#include <vector>

using namespace zygote::dsp;

TEST_CASE ("DelayLine returns the value pushed d samples ago", "[primitives]")
{
    DelayLine d;
    d.prepare (16);
    for (int i = 0; i < 40; ++i)
    {
        d.push ((double) i);
        for (int k = 0; k <= 16; ++k)
            if (i - k >= 0)
                REQUIRE (d.read (k) == (double) (i - k));
    }
}

TEST_CASE ("SlidingMax equals a brute-force running maximum, also across window changes", "[primitives]")
{
    std::mt19937 rng (11);
    std::uniform_real_distribution<double> u (0.0, 10.0);
    SlidingMax s;
    s.prepare (64);
    std::vector<double> x;
    int window = 5;
    s.setWindow (window);
    int lastChange = 0;
    for (int i = 0; i < 4000; ++i)
    {
        if (i % 500 == 0 && i > 0)
        {
            window = (i / 500) % 2 == 0 ? 37 : 3;
            s.setWindow (window);
            lastChange = i;
        }
        x.push_back (u (rng));
        const double got = s.process (x.back());
        // After a window increase, values older than the change are already discarded: compare only
        // over the part of the window that the structure can know.
        const int span = std::min (window, i - (window > 5 ? lastChange : 0));
        double ref = 0.0;
        for (int k = 0; k <= std::max (0, span) && i - k >= 0; ++k)
            ref = std::max (ref, x[(std::size_t) (i - k)]);
        if (i - lastChange > window)
            REQUIRE (got == ref);
    }
}

TEST_CASE ("HoldAverage never falls below the demand of the sample leaving the delay", "[primitives]")
{
    const int w = GENERATE (0, 1, 7, 72, 480);
    std::mt19937 rng (5 + (unsigned) w);
    std::uniform_real_distribution<double> u (0.0, 1.0);
    HoldAverage h;
    h.prepare (512);
    h.setWindow (w);
    std::vector<double> d;
    for (int i = 0; i < 20000; ++i)
    {
        // Sparse bursts of demand with random heights (the hard case for lookahead).
        d.push_back (u (rng) < 0.02 ? 20.0 * u (rng) : 0.0);
        const double out = h.process (d.back());
        if (i >= w)
            REQUIRE (out >= d[(std::size_t) (i - w)] - 1.0e-9);
        if (w == 0)
            REQUIRE (out == d.back());
    }
}

TEST_CASE ("Polyphase interpolator reproduces base samples and interpolates a sine", "[primitives]")
{
    const int m = GENERATE (2, 4, 8);
    PolyphaseInterpolator p;
    p.prepare (m);
    const int k = p.latency();
    const double fs = 48000.0, f = 9000.0;
    std::vector<double> x (4000);
    for (int i = 0; i < 4000; ++i)
        x[(std::size_t) i] = 0.7 * std::sin (2.0 * kPi * f * i / fs + 0.3);
    double maxErr = 0.0, maxErr0 = 0.0;
    for (int n = 0; n < 4000; ++n)
    {
        p.push (x[(std::size_t) n]);
        if (n < 4 * k + 10)
            continue;
        for (int r = 0; r < m; ++r)
        {
            const double t = (n - k) + (double) r / m;
            const double ref = 0.7 * std::sin (2.0 * kPi * f * t / fs + 0.3);
            maxErr = std::max (maxErr, std::abs (p.output (r) - ref));
        }
        maxErr0 = std::max (maxErr0, std::abs (p.output (0) - x[(std::size_t) (n - k)]));
    }
    CHECK (maxErr < 0.7e-3);   // better than -60 dB re the sine amplitude
    CHECK (maxErr0 < 0.7e-3);
}

TEST_CASE ("Interpolate then decimate is a pure delay of both latencies for in-band content", "[primitives]")
{
    const int m = GENERATE (2, 4, 8);
    PolyphaseInterpolator up;
    PolyphaseDecimator down;
    up.prepare (m);
    down.prepare (m);
    const int total = up.latency() + down.latency();
    const double fs = 48000.0;
    std::vector<double> x (6000), y (6000);
    for (int i = 0; i < 6000; ++i)
        x[(std::size_t) i] = 0.5 * std::sin (2.0 * kPi * 1000.0 * i / fs) + 0.3 * std::sin (2.0 * kPi * 15000.0 * i / fs + 1.0);
    std::vector<double> hi ((std::size_t) m);
    for (int i = 0; i < 6000; ++i)
    {
        up.push (x[(std::size_t) i]);
        for (int r = 0; r < m; ++r)
            hi[(std::size_t) r] = up.output (r);
        y[(std::size_t) i] = down.process (hi.data());
    }
    double maxErr = 0.0;
    for (int i = 4 * total + 10; i < 6000; ++i)
        maxErr = std::max (maxErr, std::abs (y[(std::size_t) i] - x[(std::size_t) (i - total)]));
    CHECK (maxErr < 1.0e-3);
}

TEST_CASE ("True-peak estimator finds inter-sample peaks of sines within 0.05 dB", "[primitives][truepeak]")
{
    const double fs = GENERATE (44100.0, 48000.0);
    const double f = GENERATE (997.0, 5000.0, 11025.0, 15000.0, 19000.0);
    const int m = GENERATE (4, 8);
    TruePeakEstimator tp;
    tp.prepare (m);
    double worst = 0.0;
    for (double phase : { 0.0, 0.37, 1.1, 2.0, 2.9 })
    {
        tp.reset();
        double peak = 0.0;
        for (int i = 0; i < 8000; ++i)
        {
            const double v = tp.push (std::sin (2.0 * kPi * f * i / fs + phase));
            if (i > 2000)
                peak = std::max (peak, v);
        }
        worst = std::max (worst, std::abs (20.0 * std::log10 (peak)));
    }
    INFO ("fs " << fs << " f " << f << " M " << m << " worst error " << worst << " dB");
    CHECK (worst < 0.05);
}

TEST_CASE ("Halfband cascades: phase 0 is the delayed input, up then down is a pure delay", "[primitives][halfband]")
{
    const int m = GENERATE (2, 4, 8);
    HalfbandCascadeUp up;
    HalfbandCascadeDown down;
    up.prepare (m, 90.0, 0.45);
    down.prepare (m, 90.0, 0.45);
    REQUIRE (up.factor() == m);
    const int total = up.latency() + down.latency();
    const double fs = 48000.0;
    std::vector<double> x (8000), y (8000);
    for (int i = 0; i < 8000; ++i)
        x[(std::size_t) i] = 0.5 * std::sin (2.0 * kPi * 1000.0 * i / fs) + 0.3 * std::sin (2.0 * kPi * 15000.0 * i / fs + 1.0);
    double hi[8];
    double phase0Err = 0.0;
    for (int i = 0; i < 8000; ++i)
    {
        up.process (x[(std::size_t) i], hi);
        if (i >= up.latency())
            phase0Err = std::max (phase0Err, std::abs (hi[0] - (double) (float) x[(std::size_t) (i - up.latency())]));
        y[(std::size_t) i] = down.process (hi);
    }
    double maxErr = 0.0;
    for (int i = 4 * total + 10; i < 8000; ++i)
        maxErr = std::max (maxErr, std::abs (y[(std::size_t) i] - x[(std::size_t) (i - total)]));
    INFO ("M " << m << " latency up " << up.latency() << " down " << down.latency() << " round-trip error " << maxErr);
    CHECK (phase0Err == 0.0);
    CHECK (maxErr < 1.0e-3);
}

TEST_CASE ("Halfband true-peak estimator finds inter-sample peaks of sines within 0.05 dB", "[primitives][truepeak][halfband]")
{
    const double fs = GENERATE (44100.0, 48000.0);
    const double f = GENERATE (997.0, 5000.0, 11025.0, 15000.0, 19000.0, 20400.0);
    const int m = GENERATE (4, 8);
    TruePeakEstimatorHB tp;
    tp.prepare (m, 80.0, 0.465);
    double worst = 0.0;
    for (double phase : { 0.0, 0.37, 1.1, 2.0, 2.9 })
    {
        tp.reset();
        double peak = 0.0;
        for (int i = 0; i < 8000; ++i)
        {
            const double v = tp.push (std::sin (2.0 * kPi * f * i / fs + phase));
            if (i > 2000)
                peak = std::max (peak, v);
        }
        worst = std::max (worst, std::abs (20.0 * std::log10 (peak)));
    }
    INFO ("fs " << fs << " f " << f << " M " << m << " worst error " << worst << " dB, latency " << tp.latency());
    CHECK (worst < 0.05);
}
