#pragma once

namespace zygote::dsp
{
/** Version of the ZYGOTE GATE DSP engine. Bumped whenever processing results change, so that
    offline measurement reports and regression baselines can be traced to the exact engine revision. */
struct DspInfo
{
    static constexpr int major = 0;
    static constexpr int minor = 1;
    static constexpr int patch = 0;

    static const char* versionString() noexcept;
};
} // namespace zygote::dsp
