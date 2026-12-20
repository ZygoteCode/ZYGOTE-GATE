#pragma once

#include "DSP/ZSCA/ZscaParameters.h"

#include <array>

namespace zygote::dsp
{
/** ZYGOTE Signal Control Architecture - top-level processor (M2 foundation: pass-through with
    smoothed input/output gain and click-free bypass; the engines are added in later milestones).

    Real-time contract: no allocation, no locks, no I/O in process(); output independent of the
    host's block partitioning. */
class ZscaProcessor
{
public:
    static constexpr int kMaxChannels = 2;

    void prepare (double sampleRate, int maxBlockSize, int numChannels) noexcept;
    void reset() noexcept;
    void setParameters (const ZscaParameters& parameters) noexcept;
    [[nodiscard]] const ZscaParameters& getParameters() const noexcept { return target; }

    /** In-place processing of 1 or 2 channels. sidechain may be null (internal detection). */
    void process (float* const* channels, int numChannels, const float* const* sidechain, int numSidechainChannels,
                  int numSamples) noexcept;

    [[nodiscard]] int getLatencySamples() const noexcept { return 0; }

private:
    double fs = 48000.0;
    ZscaParameters target;
    double gIn = 1.0, gOut = 1.0, gInTarget = 1.0, gOutTarget = 1.0, aGain = 0.0;
    double bypassMix = 0.0, bypassStep = 0.0;
};

} // namespace zygote::dsp
