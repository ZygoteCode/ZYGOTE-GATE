#include "DSP/Core/DspInfo.h"
#include "DSP/ZSCA/ZscaProcessor.h"
#include "Support/AllocationCounter.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

TEST_CASE ("DSP library links and reports its version", "[smoke]")
{
    CHECK (std::string (zygote::dsp::DspInfo::versionString()) == "0.1.0");
}

TEST_CASE ("Bypassed processor passes audio unchanged and never allocates", "[smoke]")
{
    zygote::dsp::ZscaProcessor p;
    zygote::dsp::ZscaParameters params;
    params.bypass = true;
    p.setParameters (params);
    p.prepare (48000.0, 256, 2);

    std::vector<float> l (256), r (256);
    for (int i = 0; i < 256; ++i)
    {
        l[(size_t) i] = 0.3f * (float) std::sin (0.05 * i);
        r[(size_t) i] = -0.2f * (float) std::sin (0.031 * i);
    }
    const auto l0 = l, r0 = r;
    float* ch[] = { l.data(), r.data() };
    zygote::test::ScopedAllocationCounter counter;
    p.process (ch, 2, nullptr, 0, 256);
    CHECK (counter.allocations() == 0);
    CHECK (l == l0);
    CHECK (r == r0);
}
