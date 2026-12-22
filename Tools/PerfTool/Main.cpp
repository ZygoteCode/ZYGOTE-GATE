// zygate_perf - CPU cost of the ZSCA engine: processes synthetic program material in host-sized
// blocks and reports the real-time load (processing time / audio time) per configuration and
// sample rate. Each figure is the MINIMUM over several repetitions, so that background load on the
// machine inflates it as little as possible (the median is printed too with --median). Results are
// machine-dependent; reports state the machine.
//
// Usage: zygate_perf [--seconds S] [--repeats N] [--median] [--rates all|48k]

#include "DSP/Core/DspInfo.h"
#include "DSP/ZSCA/ZscaProcessor.h"
#include "DSP/ZSCA/ZscaStrategy.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

using namespace zygote::dsp;

namespace
{
double measureOnce (const ZscaParameters& p, double fs, double seconds, int block, bool metering = true)
{
    ZscaProcessor proc;
    proc.setParameters (p);
    proc.prepare (fs, block, 2);
    proc.setMeteringActive (metering);
    const int total = (int) (seconds * fs);
    std::vector<float> l ((size_t) block), r ((size_t) block);
    std::mt19937 rng (1);
    std::normal_distribution<float> noise (0.0f, 0.002f);
    double phase = 0.0;
    double elapsed = 0.0;
    for (int off = 0; off < total; off += block)
    {
        for (int i = 0; i < block; ++i)
        {
            const double t = (off + i) / fs;
            phase += 2.0 * 3.141592653589793 * 160.0 / fs;
            const double env = std::fmod (t, 0.5) < 0.3 ? 0.4 * (1.0 + 0.5 * std::sin (t * 7.0)) : 0.0;
            const float v = (float) (env * (std::sin (phase) + 0.4 * std::sin (2.0 * phase) + 0.2 * std::sin (3.0 * phase))) + noise (rng);
            l[(size_t) i] = v;
            r[(size_t) i] = 0.9f * v;
        }
        float* ch[] = { l.data(), r.data() };
        const auto t0 = std::chrono::steady_clock::now();
        proc.process (ch, 2, nullptr, 0, block);
        elapsed += std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
    }
    return 100.0 * elapsed / seconds;
}

/** Per-sample cost of the building blocks (ns per stereo sample at 48 kHz, best of 5). */
template <typename F>
double nsPerSample (F&& body, int samples)
{
    double best = 1.0e300;
    for (int rep = 0; rep < 5; ++rep)
    {
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < samples; ++i)
            body (i);
        best = std::min (best, std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count());
    }
    return 1.0e9 * best / samples;
}

void components()
{
    const double fs = 48000.0;
    const int n = (int) fs * 2;
    std::vector<double> x ((size_t) n), y ((size_t) n);
    std::mt19937 rng (3);
    std::normal_distribution<double> nd (0.0, 0.3);
    for (int i = 0; i < n; ++i)
    {
        x[(size_t) i] = 0.6 * std::sin (2.0 * 3.141592653589793 * 160.0 * i / fs) * (std::fmod (i / fs, 0.5) < 0.3 ? 1.0 : 0.01) + 0.05 * nd (rng);
        y[(size_t) i] = 0.9 * x[(size_t) i];
    }
    volatile double sink = 0.0;
    std::printf ("components (ns per stereo sample, 48 kHz):\n");
    std::printf ("  %-44s %8.1f\n", "std::log10 x2", nsPerSample ([&] (int i) { sink = sink + std::log10 (std::abs (x[(size_t) i]) + 1e-9) + std::log10 (std::abs (y[(size_t) i]) + 1e-9); }, n));
    std::printf ("  %-44s %8.1f\n", "std::exp x2", nsPerSample ([&] (int i) { sink = sink + std::exp (x[(size_t) i]) + std::exp (y[(size_t) i]); }, n));
    {
        LevelDetector d[2];
        for (auto& k : d) k.setTimes (0.02, 0.1, 0.01, fs);
        std::printf ("  %-44s %8.1f\n", "level detectors + 3 dB values, x2", nsPerSample ([&] (int i) {
            d[0].process (x[(size_t) i]); d[1].process (y[(size_t) i]);
            sink = sink + d[0].peakFastDb() + d[0].peakSlowDb() + d[0].rmsDb() + d[1].peakFastDb() + d[1].peakSlowDb() + d[1].rmsDb(); }, n));
    }
    SharedAnalysis an;
    an.prepare (fs);
    std::printf ("  %-44s %8.1f\n", "shared analysis", nsPerSample ([&] (int i) { sink = sink + an.process (2.0 * x[(size_t) i] * x[(size_t) i], x[(size_t) i]).shortTermDb; }, n));
    {
        SignalMemory mem;
        mem.prepare (fs);
        SignalMemory::Settings ms;
        SharedAnalysis a2;
        a2.prepare (fs);
        std::vector<SharedAnalysis::Features> fv;
        fv.reserve ((size_t) n);
        for (int i = 0; i < n; ++i)
            fv.push_back (a2.process (2.0 * x[(size_t) i] * x[(size_t) i], x[(size_t) i]));
        std::printf ("  %-44s %8.1f\n", "signal memory (floor tracker)", nsPerSample ([&] (int i) { mem.process (fv[(size_t) i], ms); sink = sink + mem.floor(); }, n));
    }
    {
        GateEngine g[2];
        for (auto& k : g) k.prepare (fs);
        GateEngine::Config gc;
        std::printf ("  %-44s %8.1f\n", "gate engines x2", nsPerSample ([&] (int i) {
            const double l = 20.0 * std::log10 (std::abs (x[(size_t) i]) + 1e-6);
            sink = sink + g[0].process ({ l, l, -70.0, 0.0, 0.0 }, gc) + g[1].process ({ l - 1.0, l - 1.0, -70.0, 0.0, 0.0 }, gc); }, n));
    }
    {
        ExpanderEngine e[2];
        for (auto& k : e) k.prepare (fs);
        ExpanderEngine::Config ec;
        std::printf ("  %-44s %8.1f\n", "expander engines x2", nsPerSample ([&] (int i) {
            const double l = 20.0 * std::log10 (std::abs (x[(size_t) i]) + 1e-6);
            sink = sink + e[0].process (l, -70.0, 0.0, ec) + e[1].process (l - 1.0, -70.0, 0.0, ec); }, n));
    }
    for (const int variant : { 0, 1, 2, 3, 4 })
    {
        LimiterEngine lim;
        lim.prepare (fs, 2);
        LimiterEngine::Config lc;
        lc.oversampling = variant == 4 ? Oversampling::X4 : Oversampling::X1;
        lc.truePeak = variant >= 1;
        lc.tpGuard = variant >= 2;
        lc.inputDb = variant == 3 ? -20.0 : 3.0;
        lim.setConfig (lc);
        lim.reset();
        const char* names[] = { "limiter 1x, sample peak, 3 dB drive", "limiter 1x, true peak, guard off", "limiter 1x, true peak + guard, 3 dB drive",
                                "limiter 1x, true peak + guard, idle", "limiter 4x os, true peak + guard" };
        std::printf ("  %-44s %8.1f\n", names[variant], nsPerSample ([&] (int i) {
            double v[2] = { x[(size_t) i], y[(size_t) i] }; lim.process (v, 2); sink = sink + v[0]; }, n));
    }
    {
        Cheby2Lowpass<8> g[2];
        for (auto& k : g) k.design (14, 80.0, 0.475);
        std::printf ("  %-44s %8.1f\n", "band guard x2 (14th order)", nsPerSample ([&] (int i) { sink = sink + g[0].process (x[(size_t) i]) + g[1].process (y[(size_t) i]); }, n));
        TruePeakEstimatorHB t[2];
        for (auto& k : t) k.prepare (4, 80.0, 0.465);
        std::printf ("  %-44s %8.1f\n", "detection TP estimators x2 (4x, 80 dB)", nsPerSample ([&] (int i) { sink = sink + t[0].push (x[(size_t) i]) + t[1].push (y[(size_t) i]); }, n));
        TruePeakEstimator v[2];
        for (auto& k : v) k.prepare (4, 80.0, 0.465, 0.535);
        std::printf ("  %-44s %8.1f\n", "verification TP estimators x2 (polyphase)", nsPerSample ([&] (int i) { sink = sink + v[0].push (x[(size_t) i]) + v[1].push (y[(size_t) i]); }, n));
    }
    {
        LoudnessMeter m;
        m.prepare (fs, 2);
        std::printf ("  %-44s %8.1f\n", "loudness meter (one)", nsPerSample ([&] (int i) { double v[2] = { x[(size_t) i], y[(size_t) i] }; m.process (v, 2); }, n));
    }
    {
        TruePeakEstimatorHB t[2];
        for (auto& k : t) k.prepare (4, 60.0, 0.40);
        std::printf ("  %-44s %8.1f\n", "output true-peak meter x2", nsPerSample ([&] (int i) { sink = sink + t[0].push (x[(size_t) i]) + t[1].push (y[(size_t) i]); }, n));
    }
    {
        ZscaProcessor proc;
        auto p = modeDefaults (ZscaMode::Podcast);
        proc.setParameters (p);
        proc.prepare (fs, 512, 2);
        std::vector<float> l ((size_t) n), r ((size_t) n);
        for (int i = 0; i < n; ++i) { l[(size_t) i] = (float) x[(size_t) i]; r[(size_t) i] = (float) y[(size_t) i]; }
        std::printf ("  %-44s %8.1f\n", "whole processor, Podcast", nsPerSample ([&] (int i) {
            if (i % 512 == 0) { float* c[] = { l.data() + i, r.data() + i }; proc.process (c, 2, nullptr, 0, std::min (512, n - i)); } }, n));
    }
}

struct Result
{
    double best, median;
};

Result measure (const ZscaParameters& p, double fs, double seconds, int repeats, bool metering = true)
{
    std::vector<double> v;
    for (int i = 0; i < repeats; ++i)
        v.push_back (measureOnce (p, fs, seconds, 512, metering));
    std::sort (v.begin(), v.end());
    return { v.front(), v[v.size() / 2] };
}
} // namespace

int main (int argc, char** argv)
{
    double seconds = 4.0;
    int repeats = 5;
    bool median = false, onlyRate48 = false;
    for (int i = 1; i < argc; ++i)
    {
        if (! std::strcmp (argv[i], "--seconds") && i + 1 < argc)
            seconds = std::atof (argv[++i]);
        else if (! std::strcmp (argv[i], "--repeats") && i + 1 < argc)
            repeats = std::max (1, std::atoi (argv[++i]));
        else if (! std::strcmp (argv[i], "--median"))
            median = true;
        else if (! std::strcmp (argv[i], "--rates") && i + 1 < argc)
            onlyRate48 = std::string (argv[++i]) == "48k";
        else if (! std::strcmp (argv[i], "--components"))
        {
            components();
            return 0;
        }
    }
    std::printf ("zygate_perf (DSP %s): real-time load in %% of one core, stereo, 512-sample blocks, best of %d x %.0f s%s\n",
                 DspInfo::versionString(), repeats, seconds, median ? " (median in brackets)" : "");
    struct Config
    {
        const char* name;
        ZscaParameters p;
        bool metering = true; // false: the plugin with its editor closed (no display metering)
    };
    const auto podcast = modeDefaults (ZscaMode::Podcast);
    auto off = podcast;
    off.gate.enabled = off.expander.enabled = off.limiter.enabled = false;
    auto gate = off;
    gate.gate.enabled = true;
    auto gateExp = gate;
    gateExp.expander.enabled = true;
    auto limSp = off;
    limSp.limiter.enabled = true;
    limSp.limiter.truePeak = false;
    auto limTp4 = limSp;
    limTp4.limiter.truePeak = true;
    auto limTp8 = limTp4;
    limTp8.limiter.oversampling = Oversampling::X8;
    auto compact = podcast;
    compact.latencyMode = LatencyMode::Compact;
    auto x4clip = podcast;
    x4clip.limiter.softClip = 0.5;
    x4clip.limiter.oversampling = Oversampling::X4;
    auto heavy = podcast;
    heavy.limiter.oversampling = Oversampling::X8;
    heavy.limiter.softClip = 0.5;
    heavy.limiter.lookaheadMs = 5.0;
    const Config configs[] = { { "all modules off", off },
                               { "gate only", gate },
                               { "gate + expander", gateExp },
                               { "limiter, sample peak", limSp },
                               { "limiter, true peak 4x", limTp4 },
                               { "limiter, true peak 8x", limTp8 },
                               { "Podcast defaults (TP 4x)", podcast },
                               { "Podcast, editor closed", podcast, false },
                               { "Podcast, Compact latency", compact },
                               { "Podcast + soft clip 4x", x4clip },
                               { "heaviest (8x, soft clip, 5 ms)", heavy } };
    std::vector<double> rates = { 44100.0, 48000.0, 96000.0, 192000.0 };
    if (onlyRate48)
        rates = { 48000.0 };
    std::printf ("%-34s", "configuration");
    for (double fs : rates)
        std::printf (median ? " %19.1f kHz" : " %9.1f kHz", fs / 1000.0);
    std::printf ("\n");
    for (const auto& c : configs)
    {
        std::printf ("%-34s", c.name);
        for (double fs : rates)
        {
            const auto r = measure (c.p, fs, seconds, repeats, c.metering);
            if (median)
                std::printf (" %9.2f%% (%6.2f%%)", r.best, r.median);
            else
                std::printf (" %12.2f%%", r.best);
        }
        std::printf ("\n");
        std::fflush (stdout);
    }
    return 0;
}
