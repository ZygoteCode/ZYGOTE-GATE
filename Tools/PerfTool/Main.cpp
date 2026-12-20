// zygate_perf - CPU cost of the ZSCA engine: processes N seconds of synthetic program material in
// host-sized blocks and reports the real-time load (processing time / audio time) per
// configuration and sample rate. Results are machine-dependent; reports state the machine.

#include "DSP/Core/DspInfo.h"
#include "DSP/ZSCA/ZscaProcessor.h"
#include "DSP/ZSCA/ZscaStrategy.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

using namespace zygote::dsp;

namespace
{
double measure (const ZscaParameters& p, double fs, double seconds, int block)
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
} // namespace

int main()
{
    std::printf ("zygate_perf (DSP %s): real-time load in %% of one core, stereo, 512-sample blocks\n", DspInfo::versionString());
    struct Config
    {
        const char* name;
        ZscaParameters p;
    };
    auto all = modeDefaults (ZscaMode::Podcast);
    auto heavy = all;
    heavy.limiter.oversampling = Oversampling::X8;
    heavy.limiter.softClip = 0.5;
    heavy.limiter.lookaheadMs = 5.0;
    auto x4clip = all;
    x4clip.limiter.softClip = 0.5;
    auto off = all;
    off.gate.enabled = off.expander.enabled = off.limiter.enabled = false;
    const Config configs[] = { { "all modules off", off }, { "Podcast defaults (TP 4x)", all },
                               { "Podcast + soft clip 4x", x4clip }, { "heaviest (8x, soft clip, 5 ms)", heavy } };
    std::printf ("%-34s %10s %10s %10s %10s\n", "configuration", "44.1 kHz", "48 kHz", "96 kHz", "192 kHz");
    for (const auto& c : configs)
    {
        std::printf ("%-34s", c.name);
        for (double fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
            std::printf (" %9.2f%%", measure (c.p, fs, 10.0, 512));
        std::printf ("\n");
    }
    return 0;
}
