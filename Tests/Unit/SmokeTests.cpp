#include "DSP/Core/DspInfo.h"
#include "DSP/ZSCA/ZscaProcessor.h"
#include "Support/AllocationCounter.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

TEST_CASE ("DSP library links and reports its version", "[smoke]")
{
    CHECK (std::string (zygote::dsp::DspInfo::versionString()) == "0.2.0");
}

TEST_CASE ("Bypassed processor outputs the input delayed by the reported latency, without allocating", "[smoke]")
{
    zygote::dsp::ZscaProcessor p;
    zygote::dsp::ZscaParameters params;
    params.bypass = true;
    p.setParameters (params);
    p.prepare (48000.0, 512, 2);
    const int latency = p.getLatencySamples();
    REQUIRE (latency > 0);

    const int n = 4096;
    std::vector<float> l ((size_t) n), r ((size_t) n);
    for (int i = 0; i < n; ++i)
    {
        l[(size_t) i] = 0.3f * (float) std::sin (0.05 * i);
        r[(size_t) i] = -0.2f * (float) std::sin (0.031 * i);
    }
    const auto l0 = l, r0 = r;
    float* ch[] = { l.data(), r.data() };
    zygote::test::ScopedAllocationCounter counter;
    for (int off = 0; off < n; off += 512)
    {
        float* blk[] = { ch[0] + off, ch[1] + off };
        p.process (blk, 2, nullptr, 0, 512);
    }
    CHECK (counter.allocations() == 0);
    for (int i = latency; i < n; ++i)
    {
        REQUIRE (l[(size_t) i] == l0[(size_t) (i - latency)]);
        REQUIRE (r[(size_t) i] == r0[(size_t) (i - latency)]);
    }
}
