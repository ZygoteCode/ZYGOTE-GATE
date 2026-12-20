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
double measureOnce (const ZscaParameters& p, double fs, double seconds, int block)
{
    ZscaProcessor proc;
    proc.setParameters (p);
    proc.prepare (fs, block, 2);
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

struct Result
{
    double best, median;
};

Result measure (const ZscaParameters& p, double fs, double seconds, int repeats)
{
    std::vector<double> v;
    for (int i = 0; i < repeats; ++i)
        v.push_back (measureOnce (p, fs, seconds, 512));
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
    }
    std::printf ("zygate_perf (DSP %s): real-time load in %% of one core, stereo, 512-sample blocks, best of %d x %.0f s%s\n",
                 DspInfo::versionString(), repeats, seconds, median ? " (median in brackets)" : "");
    struct Config
    {
        const char* name;
        ZscaParameters p;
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
            const auto r = measure (c.p, fs, seconds, repeats);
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
